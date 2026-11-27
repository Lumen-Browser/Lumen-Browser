//! Kestrel Browser main executable.
#![forbid(unsafe_code)]

use anyhow::Context;
use chromium_glue::{
    queue_ui, run_with_engine, ActionSink, ChromiumEngine, ChromiumLogLevel, LaunchConfig,
};
use clap::Parser;
use kestrel_core::{BrowserStore, Command, Event, LoadState, ProfileId, ProfileKind, TabId};
use kestrel_omnibox::{classify_input, resolve_to_url, DEFAULT_SEARCH_TEMPLATE};
use kestrel_storage::{
    clear_browsing_data, now_us, open_db, BookmarksRepo, ClearDataOptions, HistoryRepo,
};
use kestrel_ui::ShellAction;
use rusqlite::Connection;
use serde_json::{json, Value};
use std::path::PathBuf;
use std::sync::{Arc, Mutex};
use tracing_subscriber::{fmt, prelude::*, EnvFilter};
use url::Url;
use uuid::Uuid;

#[derive(Parser, Debug)]
#[command(name = "kestrel", about = "Kestrel Web Browser")]
struct Cli {
    /// Initial URL(s) to open as tabs
    #[arg(default_value = "kestrel://newtab")]
    urls: Vec<String>,

    /// Directory for profile cache/cookies (defaults to OS data dir)
    #[arg(long)]
    cache_dir: Option<PathBuf>,

    /// Path to write structured Rust logs
    #[arg(long)]
    log_file: Option<PathBuf>,

    /// Path to write Chromium internal logs
    #[arg(long, alias = "cef-log-file")]
    chromium_log_file: Option<PathBuf>,

    /// Log level filter (e.g. info, debug, trace, warn, error)
    #[arg(long, default_value = "info")]
    log_level: String,

    /// Launch in Incognito mode (in-memory RequestContext, no disk persistence)
    #[arg(long)]
    incognito: bool,
}

struct AppContext {
    store: BrowserStore<ChromiumEngine>,
    profiles: Vec<(ProfileId, String, ProfileKind)>,
    cache_dir: Option<PathBuf>,
    db: Option<Arc<Mutex<Connection>>>,
}

impl AppContext {
    fn sync_chrome_profiles(&self) {
        let list: Vec<(ProfileId, String)> = self
            .profiles
            .iter()
            .filter(|(_, _, kind)| *kind == ProfileKind::Persistent)
            .map(|(id, name, _)| (*id, name.clone()))
            .collect();
        self.store.engine().sync_profiles(list);
    }

    fn profiles_json(&self) -> Value {
        let arr: Vec<Value> = self
            .profiles
            .iter()
            .map(|(id, name, kind)| {
                json!({
                    "id": id.0.to_string(),
                    "name": name,
                    "kind": format!("{kind:?}")
                })
            })
            .collect();
        Value::Array(arr)
    }

    fn create_persistent_profile(&mut self, name: String) -> ProfileId {
        let pid = self.store.add_profile(&name, ProfileKind::Persistent);
        let dir = self
            .cache_dir
            .as_ref()
            .map(|d| d.join("profiles").join(pid.0.to_string()));
        self.store
            .engine()
            .register_profile(pid, ProfileKind::Persistent, dir);
        self.profiles.push((pid, name, ProfileKind::Persistent));
        self.sync_chrome_profiles();
        pid
    }

    fn open_incognito_window(&mut self) {
        let incog = self.store.add_profile("Incognito", ProfileKind::Incognito);
        self.store
            .engine()
            .register_profile(incog, ProfileKind::Incognito, None);
        let url = Url::parse("kestrel://newtab").ok();
        let _ = self.store.dispatch(Command::NewWindow {
            profile: incog,
            url,
        });
        self.sync_chrome_profiles();
    }

    fn switch_profile_window(&mut self, pid: ProfileId) {
        let url = Url::parse("kestrel://newtab").ok();
        let _ = self
            .store
            .dispatch(Command::NewWindow { profile: pid, url });
        self.sync_chrome_profiles();
    }

    fn push_page_data(&self, tab_id: TabId, payload: Value) {
        self.store
            .engine()
            .send_page_data(tab_id, payload.to_string());
    }

    fn handle_page_ipc(&mut self, tab_id: TabId, method: &str, params: Value) {
        match method {
            "page.ready" => {
                let url = params
                    .get("url")
                    .and_then(|v| v.as_str())
                    .unwrap_or_default();
                if url.starts_with("kestrel://history") {
                    self.send_history(tab_id, "");
                } else if url.starts_with("kestrel://bookmarks") {
                    self.send_bookmarks(tab_id);
                } else if url.starts_with("kestrel://downloads") {
                    let downloads = self.store.engine().list_downloads();
                    self.push_page_data(tab_id, json!({ "downloads": downloads }));
                } else if url.starts_with("kestrel://settings") {
                    self.push_page_data(tab_id, json!({ "profiles": self.profiles_json() }));
                }
            }
            "history.query" => {
                let q = params
                    .get("query")
                    .and_then(|v| v.as_str())
                    .unwrap_or_default();
                self.send_history(tab_id, q);
            }
            "history.clear" => {
                if let Some(db) = &self.db {
                    if let Ok(conn) = db.lock() {
                        let _ = HistoryRepo::new(&conn).clear_all();
                    }
                }
                self.send_history(tab_id, "");
            }
            "bookmarks.add" => {
                let title = params
                    .get("title")
                    .and_then(|v| v.as_str())
                    .unwrap_or("Bookmark");
                let url = params.get("url").and_then(|v| v.as_str()).unwrap_or("");
                if !url.is_empty() {
                    if let Some(db) = &self.db {
                        if let Ok(conn) = db.lock() {
                            let _ = BookmarksRepo::new(&conn).add_url(None, title, url);
                        }
                    }
                }
                self.send_bookmarks(tab_id);
            }
            "bookmarks.delete" => {
                if let Some(id) = params.get("id").and_then(|v| v.as_i64()) {
                    if let Some(db) = &self.db {
                        if let Ok(conn) = db.lock() {
                            let _ = BookmarksRepo::new(&conn).delete(id);
                        }
                    }
                }
                self.send_bookmarks(tab_id);
            }
            "settings.clear_data" => {
                let history = params
                    .get("history")
                    .and_then(|v| v.as_bool())
                    .unwrap_or(true);
                let favicons = params
                    .get("favicons")
                    .and_then(|v| v.as_bool())
                    .unwrap_or(true);
                let site_settings = params
                    .get("site_settings")
                    .and_then(|v| v.as_bool())
                    .unwrap_or(false);
                if let Some(db) = &self.db {
                    if let Ok(conn) = db.lock() {
                        let _ = clear_browsing_data(
                            &conn,
                            ClearDataOptions {
                                history,
                                favicons,
                                site_settings,
                                from_us: 0,
                            },
                        );
                    }
                }
                self.push_page_data(
                    tab_id,
                    json!({ "cleared": true, "profiles": self.profiles_json() }),
                );
            }
            "profiles.create" => {
                let name = params
                    .get("name")
                    .and_then(|v| v.as_str())
                    .unwrap_or("Profile")
                    .to_string();
                self.create_persistent_profile(name);
                self.push_page_data(tab_id, json!({ "profiles": self.profiles_json() }));
            }
            "profiles.switch" => {
                if let Some(id_str) = params.get("profile_id").and_then(|v| v.as_str()) {
                    if let Ok(uuid) = Uuid::parse_str(id_str) {
                        self.switch_profile_window(ProfileId(uuid));
                    }
                }
            }
            "profiles.incognito" => {
                self.open_incognito_window();
            }
            _ => {}
        }
    }

    fn send_history(&self, tab_id: TabId, query: &str) {
        let items = if let Some(db) = &self.db {
            db.lock()
                .ok()
                .and_then(|conn| HistoryRepo::new(&conn).query(query, now_us(), 100).ok())
                .unwrap_or_default()
        } else {
            Vec::new()
        };
        self.push_page_data(tab_id, json!({ "history": items }));
    }

    fn send_bookmarks(&self, tab_id: TabId) {
        let items = if let Some(db) = &self.db {
            db.lock()
                .ok()
                .and_then(|conn| BookmarksRepo::new(&conn).list_all().ok())
                .unwrap_or_default()
        } else {
            Vec::new()
        };
        self.push_page_data(tab_id, json!({ "bookmarks": items }));
    }
}

fn init_tracing(
    log_level: &str,
    log_file: Option<&PathBuf>,
) -> Option<tracing_appender::non_blocking::WorkerGuard> {
    let filter = EnvFilter::try_from_default_env().unwrap_or_else(|_| EnvFilter::new(log_level));
    let console_layer = fmt::layer().with_target(true);

    if let Some(path) = log_file {
        if let Some(parent) = path.parent() {
            let _ = std::fs::create_dir_all(parent);
        }
        if let Ok(file) = std::fs::OpenOptions::new()
            .create(true)
            .append(true)
            .open(path)
        {
            let (non_blocking, guard) = tracing_appender::non_blocking(file);
            let file_layer = fmt::layer().with_ansi(false).with_writer(non_blocking);
            tracing_subscriber::registry()
                .with(filter)
                .with(console_layer)
                .with(file_layer)
                .init();
            return Some(guard);
        }
    }

    tracing_subscriber::registry()
        .with(filter)
        .with(console_layer)
        .init();
    None
}

fn default_cache_dir() -> Option<PathBuf> {
    #[cfg(target_os = "macos")]
    if let Some(home) = std::env::var_os("HOME") {
        return Some(
            PathBuf::from(home)
                .join("Library")
                .join("Application Support")
                .join("Kestrel"),
        );
    }
    #[cfg(target_os = "linux")]
    if let Some(data) = std::env::var_os("XDG_DATA_HOME") {
        return Some(PathBuf::from(data).join("kestrel"));
    } else if let Some(home) = std::env::var_os("HOME") {
        return Some(
            PathBuf::from(home)
                .join(".local")
                .join("share")
                .join("kestrel"),
        );
    }
    #[cfg(target_os = "windows")]
    if let Some(local) = std::env::var_os("LOCALAPPDATA") {
        return Some(PathBuf::from(local).join("Kestrel"));
    }
    None
}

fn handle_shell_action(ctx: &mut AppContext, action: ShellAction) {
    match action {
        ShellAction::Back(win) => {
            if let Some(tab) = ctx.store.window(win).and_then(|w| w.active_tab) {
                let _ = ctx.store.dispatch(Command::Back(tab));
            }
        }
        ShellAction::Forward(win) => {
            if let Some(tab) = ctx.store.window(win).and_then(|w| w.active_tab) {
                let _ = ctx.store.dispatch(Command::Forward(tab));
            }
        }
        ShellAction::Reload(win) => {
            if let Some(tab) = ctx.store.window(win).and_then(|w| w.active_tab) {
                let _ = ctx.store.dispatch(Command::Reload { tab, hard: true });
            }
        }
        ShellAction::Home(win) => {
            if let Some(tab) = ctx.store.window(win).and_then(|w| w.active_tab) {
                if let Ok(url) = Url::parse("kestrel://newtab") {
                    let _ = ctx.store.dispatch(Command::Navigate { tab, url });
                }
            }
        }
        ShellAction::OmniboxSubmit { window, input } => {
            if let Some(tab) = ctx.store.window(window).and_then(|w| w.active_tab) {
                let classified = classify_input(&input);
                let url = resolve_to_url(&classified, DEFAULT_SEARCH_TEMPLATE);
                let _ = ctx.store.dispatch(Command::Navigate { tab, url });
            }
        }
        ShellAction::NewTab(win) => {
            let url = Url::parse("kestrel://newtab").ok();
            let _ = ctx.store.dispatch(Command::NewTab {
                window: win,
                url,
                foreground: true,
            });
        }
        ShellAction::ActivateTab(tab) => {
            let _ = ctx.store.dispatch(Command::ActivateTab(tab));
        }
        ShellAction::CloseTab(tab) => {
            let _ = ctx.store.dispatch(Command::CloseTab(tab));
        }
        ShellAction::ToggleTheme(win) => {
            ctx.store.engine().toggle_theme(win);
        }
        ShellAction::NewIncognitoWindow => {
            ctx.open_incognito_window();
        }
        ShellAction::SwitchProfile(pid) => {
            ctx.switch_profile_window(pid);
        }
        ShellAction::CreateProfile(name) => {
            let pid = ctx.create_persistent_profile(name);
            ctx.switch_profile_window(pid);
        }
        ShellAction::OpenInternalPage { window, page } => {
            if let Ok(url) = Url::parse(&format!("kestrel://{page}")) {
                let _ = ctx.store.dispatch(Command::NewTab {
                    window,
                    url: Some(url),
                    foreground: true,
                });
            }
        }
        ShellAction::OpenProfileMenu { window, x, y } => {
            let list: Vec<(ProfileId, String)> = ctx
                .profiles
                .iter()
                .filter(|(_, _, kind)| *kind == ProfileKind::Persistent)
                .map(|(id, name, _)| (*id, name.clone()))
                .collect();
            ctx.store.engine().show_profile_menu(window, x, y, list);
        }
        ShellAction::OpenSiteInfo { window, x, y } => {
            let url = ctx
                .store
                .windows()
                .get(&window)
                .and_then(|w| w.active_tab)
                .and_then(|tid| ctx.store.tab(tid))
                .map(|t| t.url.to_string())
                .unwrap_or_else(|| "kestrel://newtab".to_string());
            ctx.store.engine().show_site_info_popover(window, x, y, url);
        }
        ShellAction::MinimizeWindow(window) => {
            ctx.store.engine().minimize_window(window);
        }
        ShellAction::MaximizeWindow(window) => {
            ctx.store.engine().toggle_maximize_window(window);
        }
        ShellAction::CloseWindow(window) => {
            ctx.store.engine().close_window(window);
        }
        ShellAction::OpenDevTools(window) => {
            if let Some(tab) = ctx.store.window(window).and_then(|w| w.active_tab) {
                ctx.store.engine().open_devtools_for_tab(tab);
            }
        }
        ShellAction::NewWindow => {
            let profile = ctx
                .profiles
                .first()
                .map(|(id, _, _)| *id)
                .unwrap_or_default();
            let _ = ctx.store.dispatch(Command::NewWindow {
                profile,
                url: Url::parse("kestrel://newtab").ok(),
            });
        }
        ShellAction::ForceReload(window) => {
            if let Some(tab) = ctx.store.window(window).and_then(|w| w.active_tab) {
                let _ = ctx.store.dispatch(Command::Reload { tab, hard: true });
            }
        }
        ShellAction::ZoomIn(window) => {
            if let Some(tab_id) = ctx.store.window(window).and_then(|w| w.active_tab) {
                let cur = ctx.store.tab(tab_id).map(|t| t.zoom.0).unwrap_or(0.0);
                let _ = ctx.store.dispatch(Command::SetZoom {
                    tab: tab_id,
                    level: kestrel_core::ZoomLevel(cur + 0.5),
                });
            }
        }
        ShellAction::ZoomOut(window) => {
            if let Some(tab_id) = ctx.store.window(window).and_then(|w| w.active_tab) {
                let cur = ctx.store.tab(tab_id).map(|t| t.zoom.0).unwrap_or(0.0);
                let _ = ctx.store.dispatch(Command::SetZoom {
                    tab: tab_id,
                    level: kestrel_core::ZoomLevel(cur - 0.5),
                });
            }
        }
        ShellAction::ZoomReset(window) => {
            if let Some(tab_id) = ctx.store.window(window).and_then(|w| w.active_tab) {
                let _ = ctx.store.dispatch(Command::SetZoom {
                    tab: tab_id,
                    level: kestrel_core::ZoomLevel(0.0),
                });
            }
        }
        ShellAction::FocusOmnibox(window) => {
            let _ = window;
        }
        ShellAction::Find(window) => {
            if let Some(tab_id) = ctx.store.window(window).and_then(|w| w.active_tab) {
                let _ = ctx.store.dispatch(Command::Find {
                    tab: tab_id,
                    query: String::new(),
                    opts: kestrel_core::FindOpts::default(),
                });
            }
        }
        ShellAction::CloseCurrentTab(window) => {
            if let Some(tab_id) = ctx.store.window(window).and_then(|w| w.active_tab) {
                let _ = ctx.store.dispatch(Command::CloseTab(tab_id));
            }
        }
        ShellAction::PageIpc {
            tab_id,
            method,
            params,
        } => {
            ctx.handle_page_ipc(tab_id, &method, params);
        }
    }
}

fn main() -> anyhow::Result<()> {
    if std::env::args().any(|a| a.starts_with("--type=")) {
        std::process::exit(chromium_glue::run_subprocess());
    }
    let cli = Cli::parse();
    let _log_guard = init_tracing(&cli.log_level, cli.log_file.as_ref());

    let urls: Vec<Url> = cli
        .urls
        .iter()
        .map(|raw| resolve_to_url(&classify_input(raw), DEFAULT_SEARCH_TEMPLATE))
        .collect();
    let cache_path = if cli.incognito {
        None
    } else {
        cli.cache_dir.or_else(default_cache_dir)
    };
    let db_conn: Option<Arc<Mutex<Connection>>> = if cli.incognito {
        None
    } else if let Some(ref dir) = cache_path {
        open_db(&dir.join("kestrel.db"))
            .ok()
            .map(|c| Arc::new(Mutex::new(c)))
    } else {
        None
    };
    tracing::info!(
        ?urls,
        incognito = cli.incognito,
        ?cache_path,
        "Starting Kestrel Browser"
    );

    let ctx_slot: Arc<Mutex<Option<AppContext>>> = Arc::new(Mutex::new(None));
    let sink_slot = Arc::clone(&ctx_slot);
    let action_slot = Arc::clone(&ctx_slot);

    fn with_app_ctx<F>(slot: &Arc<Mutex<Option<AppContext>>>, f: F)
    where
        F: FnOnce(&mut AppContext) + Send + 'static,
    {
        let taken = slot.lock().ok().and_then(|mut g| g.take());
        if let Some(mut ctx) = taken {
            f(&mut ctx);
            if let Ok(mut g) = slot.lock() {
                *g = Some(ctx);
            }
        } else {
            let slot_clone = Arc::clone(slot);
            queue_ui(move || with_app_ctx(&slot_clone, f));
        }
    }

    let event_sink = Arc::new(move |event: Event| {
        let slot = Arc::clone(&sink_slot);
        queue_ui(move || {
            tracing::debug!(?event, "Chromium engine event");
            with_app_ctx(&slot, move |ctx| {
                ctx.store.apply_engine_event(&event);
                if let Event::TabUpdated(tab_id, delta) = &event {
                    if matches!(delta.loading, Some(LoadState::Idle)) {
                        if let (Some(conn_arc), Some(tab)) = (&ctx.db, ctx.store.tab(*tab_id)) {
                            if matches!(tab.url.scheme(), "http" | "https") {
                                if let Ok(conn) = conn_arc.lock() {
                                    let _ = HistoryRepo::new(&conn).record_visit(
                                        tab.url.as_str(),
                                        &tab.title,
                                        now_us(),
                                        false,
                                    );
                                }
                            }
                        }
                    }
                }
            });
        });
    });

    let action_sink: ActionSink = Arc::new(move |action: ShellAction| {
        let slot = Arc::clone(&action_slot);
        queue_ui(move || {
            tracing::debug!(?action, "Shell UI action");
            with_app_ctx(&slot, move |ctx| {
                handle_shell_action(ctx, action);
            });
        });
    });

    let engine = ChromiumEngine::new(Some(event_sink), Some(Arc::clone(&action_sink)));
    let (mut store, default_profile) = BrowserStore::new(engine);
    let mut profiles = vec![(
        default_profile,
        "Default".to_string(),
        ProfileKind::Persistent,
    )];
    let profile_dir = cache_path
        .as_ref()
        .map(|d| d.join("profiles").join(default_profile.0.to_string()));
    store
        .engine()
        .register_profile(default_profile, ProfileKind::Persistent, profile_dir);

    let active_profile = if cli.incognito {
        let incog = store.add_profile("Incognito", ProfileKind::Incognito);
        store
            .engine()
            .register_profile(incog, ProfileKind::Incognito, None);
        profiles.push((incog, "Incognito".to_string(), ProfileKind::Incognito));
        incog
    } else {
        default_profile
    };

    if let Ok(mut guard) = ctx_slot.lock() {
        *guard = Some(AppContext {
            store,
            profiles,
            cache_dir: cache_path.clone(),
            db: db_conn,
        });
    }

    let config = LaunchConfig {
        cache_path,
        chromium_log_file: cli.chromium_log_file,
        log_severity: ChromiumLogLevel::Warning,
        switches: Vec::new(),
    };

    let init_slot = Arc::clone(&ctx_slot);
    let exit_code = run_with_engine(config, action_sink, move || {
        with_app_ctx(&init_slot, move |ctx| {
            let mut iter = urls.into_iter();
            if let Some(first_url) = iter.next() {
                if let Ok(events) = ctx.store.dispatch(Command::NewWindow {
                    profile: active_profile,
                    url: Some(first_url),
                }) {
                    if let Some(Event::WindowCreated(win_id)) = events.first() {
                        for url in iter {
                            let _ = ctx.store.dispatch(Command::NewTab {
                                window: *win_id,
                                url: Some(url),
                                foreground: false,
                            });
                        }
                    }
                }
            }
            ctx.sync_chrome_profiles();
        });
    })
    .context("browser execution failed")?;

    std::process::exit(exit_code);
}

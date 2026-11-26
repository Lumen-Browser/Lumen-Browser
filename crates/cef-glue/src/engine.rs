//! CEF handler adapters, task posting, and `CefEngine` implementing `kestrel_core::BrowserEngine`.

use crate::shell::{ActionSink, WindowShell};
use crate::{CefGlueError, LaunchConfig};
use cef::{
    browser_view_create, currently_on, menu_model_create, post_task, quit_message_loop, rc::Rc,
    request_context_create_context, window_create_top_level, wrap_app,
    wrap_browser_process_handler, wrap_browser_view_delegate, wrap_client, wrap_display_handler,
    wrap_download_handler, wrap_find_handler, wrap_focus_handler, wrap_jsdialog_handler,
    wrap_keyboard_handler, wrap_life_span_handler, wrap_load_handler, wrap_menu_model_delegate,
    wrap_permission_handler, wrap_request_handler, wrap_task, wrap_window_delegate, App,
    AuthCallback, BeforeDownloadCallback, Browser, BrowserProcessHandler, BrowserSettings,
    BrowserView, BrowserViewDelegate, Callback, CefString, CefStringList, Client, CommandLine,
    DictionaryValue, DisplayHandler, DownloadHandler, DownloadItem, DownloadItemCallback,
    Errorcode, EventFlags, FindHandler, FocusHandler, Frame, ImplApp, ImplBeforeDownloadCallback,
    ImplBrowser, ImplBrowserHost, ImplBrowserProcessHandler, ImplBrowserViewDelegate, ImplCallback,
    ImplClient, ImplCommandLine, ImplDisplayHandler, ImplDownloadHandler, ImplDownloadItem,
    ImplFindHandler, ImplFocusHandler, ImplFrame, ImplJsdialogCallback, ImplJsdialogHandler,
    ImplKeyboardHandler, ImplLifeSpanHandler, ImplLoadHandler, ImplMediaAccessCallback,
    ImplMenuModel, ImplMenuModelDelegate, ImplPanel, ImplPanelDelegate, ImplPermissionHandler,
    ImplPermissionPromptCallback, ImplRequestHandler, ImplSchemeRegistrar, ImplTask, ImplView,
    ImplViewDelegate, ImplWindow, ImplWindowDelegate, JsdialogCallback, JsdialogHandler,
    JsdialogType, KeyEvent, KeyboardHandler, LifeSpanHandler, LoadHandler, MediaAccessCallback,
    MenuAnchorPosition, MenuModel, MenuModelDelegate, PdfPrintSettings, PermissionHandler,
    PermissionPromptCallback, PermissionRequestResult, Point, PopupFeatures, Rect, RequestContext,
    RequestContextSettings, RequestHandler, RuntimeStyle, SchemeOptions, SchemeRegistrar, Settings,
    Sslinfo, Task, TerminationStatus as CefTerminationStatus, ThreadId, TransitionType, View,
    Window, WindowDelegate, WindowInfo, WindowOpenDisposition, WrapApp, WrapBrowserProcessHandler,
    WrapBrowserViewDelegate, WrapClient, WrapDisplayHandler, WrapDownloadHandler, WrapFindHandler,
    WrapFocusHandler, WrapJsdialogHandler, WrapKeyboardHandler, WrapLifeSpanHandler,
    WrapLoadHandler, WrapMenuModelDelegate, WrapPermissionHandler, WrapRequestHandler, WrapTask,
    WrapWindowDelegate,
};
use kestrel_core::{
    evaluate_popup, BrowserEngine, Event, FaviconRef, FindOpts, LoadState, PopupDecision,
    ProfileId, ProfileKind, SecurityState, TabDelta, TabId, TerminationStatus, WindowId, ZoomLevel,
};
use kestrel_downloads::{
    apply_quarantine_metadata, classify_danger, unique_download_path, DownloadManager,
    DownloadRecord, DownloadState,
};
use kestrel_security::{
    evaluate_permission, CertBypassStore, JsDialogPolicy, PermissionDecision, PermissionType,
    StoredPermission,
};
use kestrel_ui::ShellAction;
use serde::Deserialize;
use std::collections::HashMap;
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex};
use url::Url;

struct PendingPermission {
    origin: String,
    perm_key: String,
    is_incognito: bool,
    on_decide: Option<Box<dyn FnOnce(Option<bool>) + Send>>,
}

/// Callback invoked when CEF emits a [`kestrel_core::Event`].
pub type EventSink = Arc<dyn Fn(Event) + Send + Sync>;

type ReadyCallback = Arc<Mutex<Option<Box<dyn FnOnce() + Send>>>>;

wrap_task! {
    struct ClosureTask {
        func: ReadyCallback,
    }

    impl Task {
        fn execute(&self) {
            if let Ok(mut guard) = self.func.lock() {
                if let Some(f) = guard.take() {
                    f();
                }
            }
        }
    }
}

/// Runs a closure on the CEF UI thread (immediately if already on UI thread, otherwise posted).
pub fn post_ui<F>(f: F) -> bool
where
    F: FnOnce() + Send + 'static,
{
    if currently_on(ThreadId::UI) == 1 {
        f();
        return true;
    }
    queue_ui(f)
}

/// Always posts a closure asynchronously to the CEF UI thread (safe against re-entrancy).
pub fn queue_ui<F>(f: F) -> bool
where
    F: FnOnce() + Send + 'static,
{
    let mut task = ClosureTask::new(Arc::new(Mutex::new(Some(Box::new(f)))));
    post_task(ThreadId::UI, Some(&mut task)) == 1
}

/// Posts a closure to run on the CEF IO thread.
pub fn post_io<F>(f: F) -> bool
where
    F: FnOnce() + Send + 'static,
{
    let mut task = ClosureTask::new(Arc::new(Mutex::new(Some(Box::new(f)))));
    post_task(ThreadId::IO, Some(&mut task)) == 1
}

struct TabEntry {
    window_id: WindowId,
    browser_view: Option<BrowserView>,
    browser: Option<Browser>,
}

struct ProfileCtxConfig {
    kind: ProfileKind,
    cache_dir: Option<PathBuf>,
    ctx: Option<RequestContext>,
}

#[derive(Default)]
struct EngineState {
    windows: HashMap<WindowId, Window>,
    window_profiles: HashMap<WindowId, ProfileId>,
    shells: HashMap<WindowId, WindowShell>,
    tabs: HashMap<TabId, TabEntry>,
    active_tabs: HashMap<WindowId, TabId>,
    browser_to_tab: HashMap<i32, TabId>,
    profiles: HashMap<ProfileId, ProfileCtxConfig>,
    downloads: Arc<Mutex<DownloadManager>>,
    permission_cache: HashMap<(String, String), StoredPermission>,
    requested_permissions: HashMap<String, Vec<String>>,
    pending_permissions: HashMap<u64, PendingPermission>,
    next_perm_req_id: u64,
    block_popups: bool,
    event_sink: Option<EventSink>,
    action_sink: Option<ActionSink>,
}

impl EngineState {
    fn emit(&self, event: Event) {
        if let Some(sink) = &self.event_sink {
            sink(event);
        }
    }

    fn tab_for_browser(&self, browser: Option<&mut Browser>) -> Option<TabId> {
        let b = browser?;
        let id = b.identifier();
        self.browser_to_tab.get(&id).copied()
    }
}

/// CEF-backed implementation of [`kestrel_core::BrowserEngine`].
#[derive(Clone)]
pub struct CefEngine {
    state: Arc<Mutex<EngineState>>,
}

impl CefEngine {
    /// Creates a new [`CefEngine`] with optional event and shell action sinks.
    pub fn new(event_sink: Option<EventSink>, action_sink: Option<ActionSink>) -> Self {
        Self {
            state: Arc::new(Mutex::new(EngineState {
                block_popups: true,
                event_sink,
                action_sink,
                ..Default::default()
            })),
        }
    }

    /// Registers a profile's storage/isolation mode for `RequestContext` creation.
    pub fn register_profile(
        &self,
        profile_id: ProfileId,
        kind: ProfileKind,
        cache_dir: Option<PathBuf>,
    ) {
        if let Ok(mut guard) = self.state.lock() {
            guard.profiles.insert(
                profile_id,
                ProfileCtxConfig {
                    kind,
                    cache_dir,
                    ctx: None,
                },
            );
        }
    }

    /// Toggles the Light/Dark shell theme on `window_id`.
    pub fn toggle_theme(&self, window_id: WindowId) {
        let state = Arc::clone(&self.state);
        post_ui(move || {
            if let Ok(mut guard) = state.lock() {
                if let Some(shell) = guard.shells.get_mut(&window_id) {
                    shell.toggle_theme();
                }
            }
        });
    }

    /// Pushes JSON data to `window.__kestrelPageData(...)` on a `kestrel://` internal page.
    pub fn send_page_data(&self, tab_id: TabId, json: String) {
        let state = Arc::clone(&self.state);
        post_ui(move || {
            let browser = state
                .lock()
                .ok()
                .and_then(|g| g.tabs.get(&tab_id).and_then(|t| t.browser.clone()));
            if let Some(b) = browser {
                if let Some(frame) = b.main_frame() {
                    let url = CefString::from(&frame.url()).to_string();
                    if url.starts_with("kestrel://") {
                        let js = format!(
                            "window.__kestrelPageData && window.__kestrelPageData({json});"
                        );
                        let code = CefString::from(js.as_str());
                        let s_url = CefString::from("kestrel://ipc/data.js");
                        frame.execute_java_script(Some(&code), Some(&s_url), 0);
                    }
                }
            }
        });
    }

    /// Returns a snapshot of tracked downloads.
    pub fn list_downloads(&self) -> Vec<DownloadRecord> {
        self.state
            .lock()
            .ok()
            .and_then(|g| {
                g.downloads
                    .lock()
                    .ok()
                    .map(|d| d.list().into_iter().cloned().collect())
            })
            .unwrap_or_default()
    }

    /// Syncs the profile list to all open window shells.
    pub fn sync_profiles(&self, profiles: Vec<(ProfileId, String)>) {
        let state = Arc::clone(&self.state);
        post_ui(move || {
            if let Ok(guard) = state.lock() {
                for (win_id, shell) in &guard.shells {
                    if let Some(&active) = guard.window_profiles.get(win_id) {
                        shell.set_profiles(active, profiles.clone());
                    }
                }
            }
        });
    }

    /// Closes the given browser window.
    pub fn close_window(&self, window_id: WindowId) {
        let state = Arc::clone(&self.state);
        post_ui(move || {
            if let Ok(guard) = state.lock() {
                if let Some(win) = guard.windows.get(&window_id) {
                    win.close();
                }
            }
        });
    }

    /// Minimizes the given browser window.
    pub fn minimize_window(&self, window_id: WindowId) {
        let state = Arc::clone(&self.state);
        post_ui(move || {
            if let Ok(guard) = state.lock() {
                if let Some(win) = guard.windows.get(&window_id) {
                    win.minimize();
                }
            }
        });
    }

    /// Toggles maximize/restore on the given browser window.
    pub fn toggle_maximize_window(&self, window_id: WindowId) {
        let state = Arc::clone(&self.state);
        post_ui(move || {
            if let Ok(guard) = state.lock() {
                if let Some(win) = guard.windows.get(&window_id) {
                    if win.is_maximized() != 0 {
                        win.restore();
                    } else {
                        win.maximize();
                    }
                }
            }
        });
    }

    /// Shows the Site Info / SSL popover anchored at `(x, y)` in `window_id`.
    pub fn show_site_info_popover(&self, window_id: WindowId, x: i32, y: i32, current_url: String) {
        let state = Arc::clone(&self.state);
        post_ui(move || {
            let (parent, dark, sink, perms_list) = if let Ok(guard) = state.lock() {
                let parent = guard.windows.get(&window_id).cloned();
                let dark = guard.shells.get(&window_id).is_some_and(|s| s.is_dark());
                let sink = guard.action_sink.clone();
                let origin = url::Url::parse(&current_url)
                    .ok()
                    .map(|u| format!("{}://{}/", u.scheme(), u.host_str().unwrap_or_default()))
                    .unwrap_or_else(|| current_url.clone());
                let mut keys: Vec<String> = guard
                    .requested_permissions
                    .get(&origin)
                    .cloned()
                    .unwrap_or_default();
                for (o, k) in guard.permission_cache.keys() {
                    if o == &origin && !keys.contains(k) {
                        keys.push(k.clone());
                    }
                }
                let parts: Vec<String> = keys
                    .into_iter()
                    .map(|perm| {
                        let v = guard
                            .permission_cache
                            .get(&(origin.clone(), perm.clone()))
                            .map(|s| {
                                if s.decision == PermissionDecision::Allow {
                                    "allow"
                                } else {
                                    "block"
                                }
                            })
                            .unwrap_or("ask");
                        format!("{perm}:{v}")
                    })
                    .collect();
                (parent, dark, sink, parts)
            } else {
                (None, false, None, Vec::new())
            };
            let Some(parent) = parent else { return };
            let origin = url::Url::parse(&current_url)
                .ok()
                .map(|u| {
                    if u.scheme() == "kestrel" {
                        format!("kestrel://{}", u.host_str().unwrap_or_default())
                    } else {
                        format!("{}://{}/", u.scheme(), u.host_str().unwrap_or_default())
                    }
                })
                .unwrap_or(current_url);
            let secure = if origin.starts_with("https://") {
                "secure"
            } else if origin.starts_with("kestrel://") {
                "internal"
            } else {
                "insecure"
            };
            let perm_count = perms_list.len() as i32;
            let perms_str = perms_list.join(",");
            let height = if perm_count == 0 {
                265
            } else {
                285 + perm_count * 36
            };
            let query = url::form_urlencoded::Serializer::new(String::new())
                .append_pair("mode", "siteinfo")
                .append_pair("win", &window_id.0.to_string())
                .append_pair("origin", &origin)
                .append_pair("secure", secure)
                .append_pair("dark", if dark { "1" } else { "0" })
                .append_pair("perms", &perms_str)
                .finish();
            let popover_url = format!("kestrel://popover?{query}");
            open_popover_window(
                state,
                parent,
                sink,
                x,
                y + 14,
                330,
                height,
                popover_url,
                None,
            );
        });
    }

    /// Shows a native CEF popup menu for profile switching and internal pages.
    pub fn show_profile_menu(
        &self,
        window_id: WindowId,
        x: i32,
        y: i32,
        profiles: Vec<(ProfileId, String)>,
    ) {
        let state = Arc::clone(&self.state);
        post_ui(move || {
            let (win, sink, active_pid) = if let Ok(guard) = state.lock() {
                (
                    guard.windows.get(&window_id).cloned(),
                    guard.action_sink.clone(),
                    guard.window_profiles.get(&window_id).copied(),
                )
            } else {
                (None, None, None)
            };
            let (Some(win), Some(sink)) = (win, sink) else {
                return;
            };
            let mut actions: Vec<ShellAction> = Vec::new();
            let actions_arc = Arc::new(Mutex::new(Vec::new()));
            let mut del = ProfileMenuDelegate::new(Arc::clone(&actions_arc), sink);
            let Some(menu) = menu_model_create(Some(&mut del)) else {
                return;
            };

            let mut cmd_id = 100i32;
            for (pid, name) in &profiles {
                let label_str = if Some(*pid) == active_pid {
                    format!("{name} ✓")
                } else {
                    name.clone()
                };
                let label = CefString::from(label_str.as_str());
                menu.add_item(cmd_id, Some(&label));
                actions.push(ShellAction::SwitchProfile(*pid));
                cmd_id += 1;
            }
            menu.add_separator();

            let new_prof = CefString::from("+ New Profile");
            menu.add_item(cmd_id, Some(&new_prof));
            actions.push(ShellAction::CreateProfile(format!(
                "Profile {}",
                profiles.len() + 1
            )));
            cmd_id += 1;

            let incog = CefString::from("New Incognito Window");
            menu.add_item(cmd_id, Some(&incog));
            actions.push(ShellAction::NewIncognitoWindow);
            cmd_id += 1;

            menu.add_separator();
            for (label, page) in [
                ("History", "history"),
                ("Bookmarks", "bookmarks"),
                ("Downloads", "downloads"),
                ("Settings", "settings"),
            ] {
                let l = CefString::from(label);
                menu.add_item(cmd_id, Some(&l));
                actions.push(ShellAction::OpenInternalPage {
                    window: window_id,
                    page: page.to_string(),
                });
                cmd_id += 1;
            }

            if let Ok(mut guard) = actions_arc.lock() {
                *guard = actions;
            }
            let bounds = win.client_area_bounds_in_screen();
            let pt = Point {
                x: bounds.x + x,
                y: bounds.y + y,
            };
            win.show_menu(
                Some(&mut menu.clone()),
                Some(&pt),
                MenuAnchorPosition::TOPRIGHT,
            );
        });
    }

    fn make_client(&self, tab_id: TabId) -> Client {
        let state = Arc::clone(&self.state);
        let downloads = state
            .lock()
            .map(|g| Arc::clone(&g.downloads))
            .unwrap_or_else(|_| Arc::new(Mutex::new(DownloadManager::new())));
        let download_dir = default_downloads_dir();
        KestrelClient::new(ClientHandlers {
            life_span: KestrelLifeSpanHandler::new(tab_id, Arc::clone(&state)),
            load: KestrelLoadHandler::new(Arc::clone(&state)),
            display: KestrelDisplayHandler::new(Arc::clone(&state)),
            request: KestrelRequestHandler::new(Arc::clone(&state)),
            find: KestrelFindHandler::new(Arc::clone(&state)),
            focus: KestrelFocusHandler::new(Arc::clone(&state)),
            keyboard: KestrelKeyboardHandler::new(Arc::clone(&state)),
            jsdialog: KestrelJsdialogHandler::new(Arc::new(Mutex::new(JsDialogPolicy::default()))),
            download: KestrelDownloadHandler::new(download_dir, downloads),
            permission: KestrelPermissionHandler::new(Arc::clone(&state)),
        })
    }

    fn with_browser<F>(&self, tab: TabId, f: F) -> Result<(), CefGlueError>
    where
        F: FnOnce(&Browser) + Send + 'static,
    {
        let state = Arc::clone(&self.state);
        post_ui(move || {
            let browser = state
                .lock()
                .ok()
                .and_then(|g| g.tabs.get(&tab).and_then(|t| t.browser.clone()));
            if let Some(b) = browser {
                f(&b);
            }
        });
        Ok(())
    }
}

impl BrowserEngine for CefEngine {
    type Error = CefGlueError;

    fn create_window(&self, window_id: WindowId, profile: ProfileId) -> Result<(), Self::Error> {
        if let Ok(mut guard) = self.state.lock() {
            guard.window_profiles.insert(window_id, profile);
        }
        let state = Arc::clone(&self.state);
        post_ui(move || {
            let mut delegate = KestrelWindowDelegate::new(window_id, state);
            let _win = window_create_top_level(Some(&mut delegate));
        });
        Ok(())
    }

    fn close_window(&self, window_id: WindowId) -> Result<(), Self::Error> {
        let state = Arc::clone(&self.state);
        post_ui(move || {
            let win = state
                .lock()
                .ok()
                .and_then(|mut g| g.windows.remove(&window_id));
            if let Some(w) = win {
                w.close();
            }
        });
        Ok(())
    }

    fn create_tab(
        &self,
        tab_id: TabId,
        profile_id: ProfileId,
        window_id: WindowId,
        url: &Url,
    ) -> Result<(), Self::Error> {
        let engine = self.clone();
        let url_str = url.as_str().to_string();
        post_ui(move || {
            let action_sink_for_ctx = engine.state.lock().ok().and_then(|g| g.action_sink.clone());

            let mut req_ctx = if let Ok(mut guard) = engine.state.lock() {
                if let Some(cfg) = guard.profiles.get_mut(&profile_id) {
                    if cfg.ctx.is_none() {
                        let settings = match cfg.kind {
                            ProfileKind::Persistent => {
                                let mut s = RequestContextSettings {
                                    size: std::mem::size_of::<
                                        cef::sys::_cef_request_context_settings_t,
                                    >(),
                                    persist_session_cookies: 1,
                                    ..unsafe { std::mem::zeroed() }
                                };
                                if let Some(dir) = &cfg.cache_dir {
                                    s.cache_path = CefString::from(dir.to_string_lossy().as_ref());
                                }
                                s
                            }
                            ProfileKind::Incognito | ProfileKind::Guest => RequestContextSettings {
                                size: std::mem::size_of::<cef::sys::_cef_request_context_settings_t>(
                                ),
                                ..unsafe { std::mem::zeroed() }
                            },
                        };
                        let created = request_context_create_context(Some(&settings), None);
                        if let (Some(ref c), Some(sink)) = (&created, action_sink_for_ctx) {
                            crate::scheme::register_scheme_on_context(c, sink);
                        }
                        cfg.ctx = created;
                    }
                    cfg.ctx.clone()
                } else {
                    None
                }
            } else {
                None
            };

            let mut client = engine.make_client(tab_id);
            let cef_url = CefString::from(url_str.as_str());
            let browser_settings = BrowserSettings::default();
            let mut bv_delegate = KestrelBrowserViewDelegate::new();

            let browser_view = browser_view_create(
                Some(&mut client),
                Some(&cef_url),
                Some(&browser_settings),
                None,
                req_ctx.as_mut(),
                Some(&mut bv_delegate),
            );

            let content_panel = if let Ok(mut guard) = engine.state.lock() {
                let panel = guard
                    .shells
                    .get(&window_id)
                    .map(|s| s.content_panel().clone());
                if let Some(shell) = guard.shells.get_mut(&window_id) {
                    shell.add_tab_button(tab_id, &url_str);
                }
                guard.tabs.insert(
                    tab_id,
                    TabEntry {
                        window_id,
                        browser_view: browser_view.clone(),
                        browser: None,
                    },
                );
                panel
            } else {
                None
            };

            if let (Some(panel), Some(bv)) = (content_panel, browser_view.as_ref()) {
                let mut view = View::from(bv);
                panel.add_child_view(Some(&mut view));
                panel.layout();
            }
        });
        Ok(())
    }

    fn close_tab(&self, tab_id: TabId) -> Result<(), Self::Error> {
        let state = Arc::clone(&self.state);
        post_ui(move || {
            let (entry, content_panel) = if let Ok(mut guard) = state.lock() {
                let entry = guard.tabs.remove(&tab_id);
                let panel = entry.as_ref().and_then(|e| {
                    if let Some(shell) = guard.shells.get_mut(&e.window_id) {
                        shell.remove_tab_button(tab_id);
                        Some(shell.content_panel().clone())
                    } else {
                        None
                    }
                });
                (entry, panel)
            } else {
                (None, None)
            };
            if let Some(entry) = entry {
                if let (Some(panel), Some(bv)) = (content_panel, entry.browser_view.as_ref()) {
                    let mut view = View::from(bv);
                    panel.remove_child_view(Some(&mut view));
                    panel.layout();
                }
                if let Some(b) = entry.browser {
                    if let Some(host) = b.host() {
                        host.close_browser(0);
                    }
                }
            }
        });
        Ok(())
    }

    fn activate_tab(&self, window_id: WindowId, tab_id: TabId) -> Result<(), Self::Error> {
        let state = Arc::clone(&self.state);
        post_ui(move || {
            let (views, active_browser, content_panel) = if let Ok(mut guard) = state.lock() {
                guard.active_tabs.insert(window_id, tab_id);
                let views: Vec<(TabId, BrowserView)> = guard
                    .tabs
                    .iter()
                    .filter(|(_, entry)| entry.window_id == window_id)
                    .filter_map(|(&id, entry)| entry.browser_view.clone().map(|bv| (id, bv)))
                    .collect();
                let active_browser = guard.tabs.get(&tab_id).and_then(|e| e.browser.clone());
                let panel = guard
                    .shells
                    .get(&window_id)
                    .map(|s| s.content_panel().clone());
                (views, active_browser, panel)
            } else {
                (Vec::new(), None, None)
            };
            for (id, bv) in &views {
                let view = View::from(bv);
                view.set_visible(i32::from(*id == tab_id));
            }
            if let Some(panel) = content_panel {
                panel.layout();
            }
            if let Some((_, bv)) = views.iter().find(|(id, _)| *id == tab_id) {
                bv.request_focus();
            }
            let (url, back, fwd) = if let Some(b) = active_browser {
                (
                    b.main_frame()
                        .map(|f| CefString::from(&f.url()).to_string())
                        .unwrap_or_default(),
                    b.can_go_back() == 1,
                    b.can_go_forward() == 1,
                )
            } else {
                (String::new(), false, false)
            };
            if let Ok(guard) = state.lock() {
                if let Some(shell) = guard.shells.get(&window_id) {
                    shell.set_active_tab_ui(tab_id, &url, back, fwd);
                }
            }
        });
        Ok(())
    }

    fn navigate(&self, tab: TabId, url: &Url) -> Result<(), Self::Error> {
        let url_str = url.as_str().to_string();
        self.with_browser(tab, move |b| {
            if let Some(frame) = b.main_frame() {
                let s = CefString::from(url_str.as_str());
                frame.load_url(Some(&s));
            }
        })
    }

    fn go_back(&self, tab: TabId) -> Result<(), Self::Error> {
        self.with_browser(tab, |b| {
            if b.can_go_back() == 1 {
                b.go_back();
            }
        })
    }

    fn go_forward(&self, tab: TabId) -> Result<(), Self::Error> {
        self.with_browser(tab, |b| {
            if b.can_go_forward() == 1 {
                b.go_forward();
            }
        })
    }

    fn reload(&self, tab: TabId, hard: bool) -> Result<(), Self::Error> {
        self.with_browser(tab, move |b| {
            if let Some(frame) = b.main_frame() {
                let url = CefString::from(&frame.url());
                tracing::info!(tab = tab.0, hard, url = %url, "Reloading tab");
                let js = CefString::from("location.reload();");
                frame.execute_java_script(Some(&js), Some(&url), 0);
            } else if hard {
                b.reload_ignore_cache();
            } else {
                b.reload();
            }
        })
    }

    fn stop_load(&self, tab: TabId) -> Result<(), Self::Error> {
        self.with_browser(tab, |b| b.stop_load())
    }

    fn find(&self, tab: TabId, query: &str, opts: FindOpts) -> Result<(), Self::Error> {
        let query_str = query.to_string();
        self.with_browser(tab, move |b| {
            if let Some(host) = b.host() {
                let s = CefString::from(query_str.as_str());
                host.find(
                    Some(&s),
                    i32::from(opts.forward),
                    i32::from(opts.match_case),
                    i32::from(opts.find_next),
                );
            }
        })
    }

    fn stop_finding(&self, tab: TabId, clear_selection: bool) -> Result<(), Self::Error> {
        self.with_browser(tab, move |b| {
            if let Some(host) = b.host() {
                host.stop_finding(i32::from(clear_selection));
            }
        })
    }

    fn set_zoom(&self, tab: TabId, level: ZoomLevel) -> Result<(), Self::Error> {
        self.with_browser(tab, move |b| {
            if let Some(host) = b.host() {
                host.set_zoom_level(level.0);
            }
        })
    }

    fn set_audio_muted(&self, tab: TabId, muted: bool) -> Result<(), Self::Error> {
        self.with_browser(tab, move |b| {
            if let Some(host) = b.host() {
                host.set_audio_muted(i32::from(muted));
            }
        })
    }

    fn print_to_pdf(&self, tab: TabId, path: &Path) -> Result<(), Self::Error> {
        let path_str = path.to_string_lossy().into_owned();
        self.with_browser(tab, move |b| {
            if let Some(host) = b.host() {
                let s = CefString::from(path_str.as_str());
                let settings = PdfPrintSettings::default();
                host.print_to_pdf(Some(&s), Some(&settings), None);
            }
        })
    }
}

wrap_life_span_handler! {
    struct KestrelLifeSpanHandler {
        tab_id: TabId,
        state: Arc<Mutex<EngineState>>,
    }

    impl LifeSpanHandler {
        fn on_before_popup(
            &self,
            browser: Option<&mut Browser>,
            _frame: Option<&mut Frame>,
            _popup_id: i32,
            target_url: Option<&CefString>,
            _target_frame_name: Option<&CefString>,
            _target_disposition: WindowOpenDisposition,
            user_gesture: i32,
            _popup_features: Option<&PopupFeatures>,
            _window_info: Option<&mut WindowInfo>,
            _client: Option<&mut Option<Client>>,
            _settings: Option<&mut BrowserSettings>,
            _extra_info: Option<&mut Option<DictionaryValue>>,
            _no_javascript_access: Option<&mut i32>,
        ) -> i32 {
            let url_str = target_url.map(|u| u.to_string()).unwrap_or_default();
            if let Ok(guard) = self.state.lock() {
                if evaluate_popup(user_gesture != 0, guard.block_popups) == PopupDecision::Block {
                    if let Some(source_tab) = guard.tab_for_browser(browser) {
                        guard.emit(Event::PopupBlocked {
                            source_tab,
                            target_url: url_str,
                        });
                    }
                    return 1; // cancel popup
                }
            }
            0
        }

        fn on_after_created(&self, browser: Option<&mut Browser>) {
            let Some(b) = browser else { return };
            let cef_id = b.identifier();
            if let Ok(mut guard) = self.state.lock() {
                guard.browser_to_tab.insert(cef_id, self.tab_id);
                if let Some(entry) = guard.tabs.get_mut(&self.tab_id) {
                    entry.browser = Some(b.clone());
                }
                tracing::debug!(tab = self.tab_id.0, cef_id, "CEF browser attached to tab");
            }
        }

        fn on_before_close(&self, browser: Option<&mut Browser>) {
            let Some(b) = browser else { return };
            let cef_id = b.identifier();
            if let Ok(mut guard) = self.state.lock() {
                if let Some(tab_id) = guard.browser_to_tab.remove(&cef_id) {
                    guard.tabs.remove(&tab_id);
                    guard.emit(Event::TabClosed(tab_id));
                }
            }
        }
    }
}

wrap_load_handler! {
    struct KestrelLoadHandler {
        state: Arc<Mutex<EngineState>>,
    }

    impl LoadHandler {
        fn on_loading_state_change(
            &self,
            browser: Option<&mut Browser>,
            is_loading: i32,
            can_go_back: i32,
            can_go_forward: i32,
        ) {
            if let Ok(guard) = self.state.lock() {
                if let Some(tab) = guard.tab_for_browser(browser) {
                    if let Some(entry) = guard.tabs.get(&tab) {
                        if guard.active_tabs.get(&entry.window_id) == Some(&tab) {
                            if let Some(shell) = guard.shells.get(&entry.window_id) {
                                let url = entry
                                    .browser
                                    .as_ref()
                                    .and_then(|b| b.main_frame())
                                    .map(|f| CefString::from(&f.url()).to_string())
                                    .unwrap_or_default();
                                shell.set_active_tab_ui(
                                    tab,
                                    &url,
                                    can_go_back != 0,
                                    can_go_forward != 0,
                                );
                            }
                        }
                    }
                    guard.emit(Event::TabUpdated(
                        tab,
                        TabDelta {
                            loading: Some(if is_loading != 0 {
                                LoadState::Loading { progress: 0.1 }
                            } else {
                                LoadState::Idle
                            }),
                            can_go_back: Some(can_go_back != 0),
                            can_go_forward: Some(can_go_forward != 0),
                            ..Default::default()
                        },
                    ));
                }
            }
        }

        fn on_load_start(
            &self,
            _browser: Option<&mut Browser>,
            _frame: Option<&mut Frame>,
            _transition_type: TransitionType,
        ) {
        }

        fn on_load_end(
            &self,
            browser: Option<&mut Browser>,
            frame: Option<&mut Frame>,
            _http_status_code: i32,
        ) {
            let Some(f) = frame else { return };
            if f.is_main() == 0 {
                return;
            }
            let url = CefString::from(&f.url()).to_string();
            if url.starts_with("kestrel://") && !url.starts_with("kestrel://chrome") {
                if let Ok(guard) = self.state.lock() {
                    if let (Some(tab_id), Some(sink)) =
                        (guard.tab_for_browser(browser), &guard.action_sink)
                    {
                        sink(ShellAction::PageIpc {
                            tab_id,
                            method: "page.ready".to_string(),
                            params: serde_json::json!({ "url": url }),
                        });
                    }
                }
            }
        }

        fn on_load_error(
            &self,
            browser: Option<&mut Browser>,
            frame: Option<&mut Frame>,
            error_code: Errorcode,
            error_text: Option<&CefString>,
            _failed_url: Option<&CefString>,
        ) {
            let is_main = frame.is_some_and(|f| f.is_main() != 0);
            if !is_main {
                return;
            }
            if let Ok(guard) = self.state.lock() {
                if let Some(tab) = guard.tab_for_browser(browser) {
                    guard.emit(Event::TabUpdated(
                        tab,
                        TabDelta {
                            loading: Some(LoadState::Failed {
                                error_code: *error_code.as_ref() as i32,
                                error_text: error_text.map(|s| s.to_string()).unwrap_or_default(),
                            }),
                            ..Default::default()
                        },
                    ));
                }
            }
        }
    }
}

#[derive(Deserialize)]
struct PageIpcMsg {
    method: String,
    #[serde(default)]
    params: serde_json::Value,
}

wrap_display_handler! {
    struct KestrelDisplayHandler {
        state: Arc<Mutex<EngineState>>,
    }

    impl DisplayHandler {
        fn on_console_message(
            &self,
            browser: Option<&mut Browser>,
            _level: cef::LogSeverity,
            message: Option<&CefString>,
            source: Option<&CefString>,
            _line: i32,
        ) -> i32 {
            let src = source.map(|s| s.to_string()).unwrap_or_default();
            if !src.starts_with("kestrel://") {
                return 0;
            }
            let Some(b) = browser else { return 0 };
            let main_url = b
                .main_frame()
                .map(|f| CefString::from(&f.url()).to_string())
                .unwrap_or_default();
            if !main_url.starts_with("kestrel://") {
                return 0;
            }
            if let Some(msg) = message.map(|m| m.to_string()) {
                if let Some(json) = msg.strip_prefix("__KESTREL_IPC__:") {
                    if let Ok(parsed) = serde_json::from_str::<PageIpcMsg>(json) {
                        if let Ok(guard) = self.state.lock() {
                            if let (Some(tab_id), Some(sink)) =
                                (guard.tab_for_browser(Some(b)), &guard.action_sink)
                            {
                                sink(ShellAction::PageIpc {
                                    tab_id,
                                    method: parsed.method,
                                    params: parsed.params,
                                });
                            }
                        }
                    }
                    return 1;
                }
            }
            0
        }
        fn on_address_change(
            &self,
            browser: Option<&mut Browser>,
            frame: Option<&mut Frame>,
            url: Option<&CefString>,
        ) {
            let is_main = frame.is_some_and(|f| f.is_main() != 0);
            if !is_main {
                return;
            }
            let Some(url_str) = url.map(|u| u.to_string()) else {
                return;
            };
            let Ok(parsed) = Url::parse(&url_str) else {
                return;
            };
            let security = match parsed.scheme() {
                "https" => SecurityState::Secure,
                "kestrel" => SecurityState::Internal,
                _ => SecurityState::Insecure,
            };
            if let Ok(guard) = self.state.lock() {
                if let Some(tab) = guard.tab_for_browser(browser) {
                    if let Some(entry) = guard.tabs.get(&tab) {
                        if guard.active_tabs.get(&entry.window_id) == Some(&tab) {
                            if let Some(shell) = guard.shells.get(&entry.window_id) {
                                let back = entry
                                    .browser
                                    .as_ref()
                                    .is_some_and(|b| b.can_go_back() == 1);
                                let fwd = entry
                                    .browser
                                    .as_ref()
                                    .is_some_and(|b| b.can_go_forward() == 1);
                                shell.set_active_tab_ui(tab, &url_str, back, fwd);
                            }
                        }
                    }
                    guard.emit(Event::TabUpdated(
                        tab,
                        TabDelta {
                            url: Some(parsed),
                            security: Some(security),
                            ..Default::default()
                        },
                    ));
                }
            }
        }

        fn on_title_change(&self, browser: Option<&mut Browser>, title: Option<&CefString>) {
            let title_str = title.map(|t| t.to_string()).unwrap_or_default();
            let win = if let Ok(guard) = self.state.lock() {
                if let Some(tab) = guard.tab_for_browser(browser) {
                    if let Some(entry) = guard.tabs.get(&tab) {
                        if let Some(shell) = guard.shells.get(&entry.window_id) {
                            shell.update_tab_title(tab, &title_str);
                        }
                    }
                    let win = guard
                        .tabs
                        .get(&tab)
                        .and_then(|entry| guard.windows.get(&entry.window_id).cloned());
                    guard.emit(Event::TabUpdated(
                        tab,
                        TabDelta {
                            title: Some(title_str.clone()),
                            ..Default::default()
                        },
                    ));
                    win
                } else {
                    None
                }
            } else {
                None
            };
            if let Some(win) = win {
                let win_title = CefString::from(format!("{title_str} — Kestrel").as_str());
                win.set_title(Some(&win_title));
            }
        }

        fn on_favicon_urlchange(
            &self,
            browser: Option<&mut Browser>,
            icon_urls: Option<&mut CefStringList>,
        ) {
            let first = icon_urls.and_then(|list| list.clone().into_iter().next());
            if let Ok(guard) = self.state.lock() {
                if let Some(tab) = guard.tab_for_browser(browser) {
                    guard.emit(Event::TabUpdated(
                        tab,
                        TabDelta {
                            favicon: Some(first.map(|url| FaviconRef { url })),
                            ..Default::default()
                        },
                    ));
                }
            }
        }

        fn on_fullscreen_mode_change(&self, browser: Option<&mut Browser>, fullscreen: i32) {
            if let Ok(guard) = self.state.lock() {
                if let Some(tab) = guard.tab_for_browser(browser) {
                    guard.emit(Event::FullscreenChanged {
                        tab,
                        fullscreen: fullscreen != 0,
                    });
                }
            }
        }

        fn on_loading_progress_change(&self, browser: Option<&mut Browser>, progress: f64) {
            if let Ok(guard) = self.state.lock() {
                if let Some(tab) = guard.tab_for_browser(browser) {
                    guard.emit(Event::TabUpdated(
                        tab,
                        TabDelta {
                            loading: Some(if progress < 1.0 {
                                LoadState::Loading { progress }
                            } else {
                                LoadState::Idle
                            }),
                            ..Default::default()
                        },
                    ));
                }
            }
        }
    }
}

wrap_request_handler! {
    struct KestrelRequestHandler {
        state: Arc<Mutex<EngineState>>,
    }

    impl RequestHandler {
        fn on_render_process_terminated(
            &self,
            browser: Option<&mut Browser>,
            status: CefTerminationStatus,
            _error_code: i32,
            _error_string: Option<&CefString>,
        ) {
            let mapped = if status == CefTerminationStatus::ABNORMAL_TERMINATION {
                TerminationStatus::Abnormal
            } else if status == CefTerminationStatus::PROCESS_WAS_KILLED {
                TerminationStatus::WasKilled
            } else if status == CefTerminationStatus::PROCESS_OOM {
                TerminationStatus::OutOfMemory
            } else {
                TerminationStatus::Other
            };
            if let Ok(guard) = self.state.lock() {
                if let Some(tab) = guard.tab_for_browser(browser) {
                    tracing::error!(tab = tab.0, ?mapped, "Renderer process terminated");
                    guard.emit(Event::RendererCrashed { tab, status: mapped });
                }
            }
        }

        fn on_certificate_error(
            &self,
            _browser: Option<&mut Browser>,
            cert_error: Errorcode,
            request_url: Option<&CefString>,
            _ssl_info: Option<&mut Sslinfo>,
            callback: Option<&mut Callback>,
        ) -> i32 {
            let url_str = request_url.map(|u| u.to_string()).unwrap_or_default();
            let host = url::Url::parse(&url_str)
                .ok()
                .and_then(|u| u.host_str().map(str::to_string))
                .unwrap_or_default();
            // Never auto-bypass certificate errors (AGENTS.md §9.4).
            let decision = CertBypassStore::default().evaluate(&host, "", false, 0);
            tracing::warn!(
                host = %host,
                ?cert_error,
                ?decision,
                "Certificate error blocked (no auto-bypass)"
            );
            if let Some(cb) = callback {
                cb.cancel();
            }
            0
        }

        fn auth_credentials(
            &self,
            _browser: Option<&mut Browser>,
            origin_url: Option<&CefString>,
            is_proxy: i32,
            host: Option<&CefString>,
            port: i32,
            realm: Option<&CefString>,
            scheme: Option<&CefString>,
            _callback: Option<&mut AuthCallback>,
        ) -> i32 {
            let origin = origin_url.map(|s| s.to_string()).unwrap_or_default();
            let host_str = host.map(|s| s.to_string()).unwrap_or_default();
            let realm_str = realm.map(|s| s.to_string()).unwrap_or_default();
            let scheme_str = scheme.map(|s| s.to_string()).unwrap_or_default();
            tracing::info!(
                origin = %origin,
                host = %host_str,
                port,
                is_proxy = (is_proxy != 0),
                realm = %realm_str,
                scheme = %scheme_str,
                "HTTP auth challenge received; cancelling without silent credentials"
            );
            0
        }
    }
}

wrap_find_handler! {
    struct KestrelFindHandler {
        state: Arc<Mutex<EngineState>>,
    }

    impl FindHandler {
        fn on_find_result(
            &self,
            browser: Option<&mut Browser>,
            _identifier: i32,
            count: i32,
            _selection_rect: Option<&Rect>,
            active_match_ordinal: i32,
            final_update: i32,
        ) {
            if let Ok(guard) = self.state.lock() {
                if let Some(tab) = guard.tab_for_browser(browser) {
                    guard.emit(Event::FindResult {
                        tab,
                        count,
                        active_ordinal: active_match_ordinal,
                        final_update: final_update != 0,
                    });
                }
            }
        }
    }
}

wrap_focus_handler! {
    struct KestrelFocusHandler {
        state: Arc<Mutex<EngineState>>,
    }

    impl FocusHandler {
        fn on_got_focus(&self, browser: Option<&mut Browser>) {
            if let Ok(guard) = self.state.lock() {
                if let Some(tab) = guard.tab_for_browser(browser) {
                    if let Some(entry) = guard.tabs.get(&tab) {
                        guard.emit(Event::TabActivated {
                            window: entry.window_id,
                            tab,
                        });
                    }
                }
            }
        }
    }
}

wrap_keyboard_handler! {
    struct KestrelKeyboardHandler {
        state: Arc<Mutex<EngineState>>,
    }

    impl KeyboardHandler {
        fn on_pre_key_event(
            &self,
            browser: Option<&mut Browser>,
            event: Option<&KeyEvent>,
            _os_event: *mut u8,
            _is_keyboard_shortcut: Option<&mut i32>,
        ) -> i32 {
            let Some(ev) = event else { return 0 };
            let Some(b) = browser else { return 0 };
            // 1 << 7 is EVENTFLAG_COMMAND_DOWN on macOS; 1 << 2 is EVENTFLAG_CONTROL_DOWN.
            let cmd_or_ctrl = (ev.modifiers & ((1 << 7) | (1 << 2))) != 0;
            if !cmd_or_ctrl {
                return 0;
            }
            match ev.unmodified_character as u8 as char {
                '[' => {
                    if b.can_go_back() == 1 {
                        b.go_back();
                        return 1;
                    }
                }
                ']' => {
                    if b.can_go_forward() == 1 {
                        b.go_forward();
                        return 1;
                    }
                }
                'r' => {
                    b.reload();
                    return 1;
                }
                _ => {}
            }
            0
        }
    }
}

wrap_jsdialog_handler! {
    struct KestrelJsdialogHandler {
        policy: Arc<Mutex<JsDialogPolicy>>,
    }

    impl JsdialogHandler {
        fn on_jsdialog(
            &self,
            _browser: Option<&mut Browser>,
            origin_url: Option<&CefString>,
            _dialog_type: JsdialogType,
            _message_text: Option<&CefString>,
            _default_prompt_text: Option<&CefString>,
            callback: Option<&mut JsdialogCallback>,
            suppress_message: Option<&mut i32>,
        ) -> i32 {
            let origin = origin_url.map(|s| s.to_string()).unwrap_or_default();
            let suppressed = self
                .policy
                .lock()
                .map(|mut p| p.should_suppress(&origin))
                .unwrap_or(true);
            if suppressed {
                tracing::warn!(origin = %origin, "Suppressing repetitive JS dialog");
            }
            if let Some(suppress) = suppress_message {
                *suppress = i32::from(suppressed);
            }
            if let Some(cb) = callback {
                cb.cont(0, None);
            }
            1
        }

        fn on_before_unload_dialog(
            &self,
            _browser: Option<&mut Browser>,
            _message_text: Option<&CefString>,
            _is_reload: i32,
            callback: Option<&mut JsdialogCallback>,
        ) -> i32 {
            if let Some(cb) = callback {
                cb.cont(1, None);
            }
            1
        }
    }
}

fn default_downloads_dir() -> PathBuf {
    if let Some(home) = std::env::var_os("HOME") {
        let dl = PathBuf::from(home).join("Downloads");
        if dl.exists() {
            return dl;
        }
    }
    std::env::temp_dir()
}

wrap_download_handler! {
    struct KestrelDownloadHandler {
        download_dir: PathBuf,
        downloads: Arc<Mutex<DownloadManager>>,
    }

    impl DownloadHandler {
        fn can_download(
            &self,
            _browser: Option<&mut Browser>,
            _url: Option<&CefString>,
            _request_method: Option<&CefString>,
        ) -> i32 {
            1
        }

        fn on_before_download(
            &self,
            _browser: Option<&mut Browser>,
            _download_item: Option<&mut DownloadItem>,
            suggested_name: Option<&CefString>,
            callback: Option<&mut BeforeDownloadCallback>,
        ) -> i32 {
            let name = suggested_name
                .map(|s| s.to_string())
                .unwrap_or_else(|| "download".to_string());
            let target = unique_download_path(&self.download_dir, &name);
            tracing::info!(?target, "Starting download");
            if let Some(cb) = callback {
                let path_str = CefString::from(target.to_string_lossy().as_ref());
                cb.cont(Some(&path_str), 0);
            }
            1
        }

        fn on_download_updated(
            &self,
            _browser: Option<&mut Browser>,
            download_item: Option<&mut DownloadItem>,
            _callback: Option<&mut DownloadItemCallback>,
        ) {
            let Some(item) = download_item else { return };
            if item.is_valid() == 0 {
                return;
            }
            let full_path = PathBuf::from(CefString::from(&item.full_path()).to_string());
            let url = CefString::from(&item.url()).to_string();
            let mime = CefString::from(&item.mime_type()).to_string();
            let state = if item.is_complete() == 1 {
                DownloadState::Completed
            } else if item.is_canceled() == 1 {
                DownloadState::Canceled
            } else if item.is_interrupted() == 1 {
                DownloadState::Interrupted
            } else if item.is_paused() == 1 {
                DownloadState::Paused
            } else {
                DownloadState::InProgress
            };

            if state == DownloadState::Completed {
                apply_quarantine_metadata(&full_path, &url);
                tracing::info!(?full_path, "Download completed");
            }

            let file_name = full_path
                .file_name()
                .and_then(|n| n.to_str())
                .unwrap_or_default();
            let danger = classify_danger(file_name, &mime);

            let record = DownloadRecord {
                id: item.id(),
                url,
                target_path: full_path,
                mime_type: mime,
                state,
                received_bytes: item.received_bytes(),
                total_bytes: item.total_bytes(),
                speed_bps: item.current_speed(),
                danger,
            };
            if let Ok(mut guard) = self.downloads.lock() {
                guard.upsert(record);
            }
        }
    }
}

wrap_permission_handler! {
    struct KestrelPermissionHandler {
        state: Arc<Mutex<EngineState>>,
    }

    impl PermissionHandler {
        fn on_request_media_access_permission(
            &self,
            browser: Option<&mut Browser>,
            _frame: Option<&mut Frame>,
            requesting_origin: Option<&CefString>,
            requested_permissions: u32,
            callback: Option<&mut MediaAccessCallback>,
        ) -> i32 {
            let origin = requesting_origin.map(|s| s.to_string()).unwrap_or_default();
            let perms = PermissionType::from_media_mask(requested_permissions);
            let primary = perms
                .first()
                .copied()
                .unwrap_or(PermissionType::Unknown(requested_permissions));
            let perm_key = primary.as_str().to_string();
            let labels: Vec<&'static str> = perms.iter().map(|p| p.label()).collect();
            let label = if labels.is_empty() {
                "Camera / Microphone".to_string()
            } else {
                labels.join(" & ")
            };

            let (window_id, is_incognito, stored) = self
                .state
                .lock()
                .ok()
                .and_then(|mut g| {
                    let list = g.requested_permissions.entry(origin.clone()).or_default();
                    if !list.contains(&perm_key) {
                        list.push(perm_key.clone());
                    }
                    let tab = g.tab_for_browser(browser)?;
                    let entry = g.tabs.get(&tab)?;
                    let pid = g.window_profiles.get(&entry.window_id)?;
                    let cfg = g.profiles.get(pid)?;
                    let stored = g.permission_cache.get(&(origin.clone(), perm_key.clone())).cloned();
                    Some((entry.window_id, cfg.kind == ProfileKind::Incognito, stored))
                })
                .unwrap_or((WindowId(1), false, None));

            let decision = evaluate_permission(&origin, primary, is_incognito, stored.as_ref(), 0);
            tracing::info!(
                origin = %origin,
                requested_permissions,
                ?perms,
                is_incognito,
                ?decision,
                "Media access permission request"
            );
            let Some(cb) = callback.cloned() else {
                return 1;
            };
            match decision {
                PermissionDecision::Allow => cb.cont(requested_permissions),
                PermissionDecision::Block => cb.cancel(),
                PermissionDecision::Ask => {
                    show_permission_prompt_menu(
                        Arc::clone(&self.state),
                        window_id,
                        origin,
                        label,
                        perm_key,
                        is_incognito,
                        Box::new(move |choice| match choice {
                            Some(true) => cb.cont(requested_permissions),
                            Some(false) | None => cb.cancel(),
                        }),
                    );
                }
            }
            1
        }

        fn on_show_permission_prompt(
            &self,
            browser: Option<&mut Browser>,
            prompt_id: u64,
            requesting_origin: Option<&CefString>,
            requested_permissions: u32,
            callback: Option<&mut PermissionPromptCallback>,
        ) -> i32 {
            let origin = requesting_origin.map(|s| s.to_string()).unwrap_or_default();
            let perms = PermissionType::from_cef_mask(requested_permissions);
            let primary = perms
                .first()
                .copied()
                .unwrap_or(PermissionType::Unknown(requested_permissions));
            let perm_key = primary.as_str().to_string();
            let labels: Vec<&'static str> = perms.iter().map(|p| p.label()).collect();
            let label = if labels.is_empty() {
                "Site permission".to_string()
            } else {
                labels.join(" & ")
            };

            let (window_id, is_incognito, stored) = self
                .state
                .lock()
                .ok()
                .and_then(|mut g| {
                    let list = g.requested_permissions.entry(origin.clone()).or_default();
                    if !list.contains(&perm_key) {
                        list.push(perm_key.clone());
                    }
                    let tab = g.tab_for_browser(browser)?;
                    let entry = g.tabs.get(&tab)?;
                    let pid = g.window_profiles.get(&entry.window_id)?;
                    let cfg = g.profiles.get(pid)?;
                    let stored = g.permission_cache.get(&(origin.clone(), perm_key.clone())).cloned();
                    Some((entry.window_id, cfg.kind == ProfileKind::Incognito, stored))
                })
                .unwrap_or((WindowId(1), false, None));

            let decision = evaluate_permission(&origin, primary, is_incognito, stored.as_ref(), 0);
            tracing::info!(
                prompt_id,
                origin = %origin,
                ?perms,
                is_incognito,
                ?decision,
                "Permission prompt evaluated"
            );
            let Some(cb) = callback.cloned() else {
                return 1;
            };
            match decision {
                PermissionDecision::Allow => cb.cont(PermissionRequestResult::ACCEPT),
                PermissionDecision::Block => cb.cont(PermissionRequestResult::DENY),
                PermissionDecision::Ask => {
                    show_permission_prompt_menu(
                        Arc::clone(&self.state),
                        window_id,
                        origin,
                        label,
                        perm_key,
                        is_incognito,
                        Box::new(move |choice| match choice {
                            Some(true) => cb.cont(PermissionRequestResult::ACCEPT),
                            Some(false) => cb.cont(PermissionRequestResult::DENY),
                            None => cb.cont(PermissionRequestResult::DISMISS),
                        }),
                    );
                }
            }
            1
        }
    }
}

fn show_permission_prompt_menu(
    state: Arc<Mutex<EngineState>>,
    window_id: WindowId,
    origin: String,
    label: String,
    perm_key: String,
    is_incognito: bool,
    on_decide: Box<dyn FnOnce(Option<bool>) + Send>,
) {
    post_ui(move || {
        let (parent, dark, sink, req_id) = if let Ok(mut guard) = state.lock() {
            guard.next_perm_req_id += 1;
            let req_id = guard.next_perm_req_id;
            guard.pending_permissions.insert(
                req_id,
                PendingPermission {
                    origin: origin.clone(),
                    perm_key,
                    is_incognito,
                    on_decide: Some(on_decide),
                },
            );
            let parent = guard.windows.get(&window_id).cloned();
            let dark = guard.shells.get(&window_id).is_some_and(|s| s.is_dark());
            let sink = guard.action_sink.clone();
            (parent, dark, sink, req_id)
        } else {
            on_decide(None);
            return;
        };

        let Some(parent) = parent else {
            if let Ok(mut guard) = state.lock() {
                if let Some(mut p) = guard.pending_permissions.remove(&req_id) {
                    if let Some(cb) = p.on_decide.take() {
                        cb(None);
                    }
                }
            }
            return;
        };

        let query = url::form_urlencoded::Serializer::new(String::new())
            .append_pair("mode", "permission")
            .append_pair("win", &window_id.0.to_string())
            .append_pair("req", &req_id.to_string())
            .append_pair("origin", &origin)
            .append_pair("label", &label)
            .append_pair("dark", if dark { "1" } else { "0" })
            .finish();
        let popover_url = format!("kestrel://popover?{query}");
        open_popover_window(
            state,
            parent,
            sink,
            130,
            100,
            350,
            132,
            popover_url,
            Some(req_id),
        );
    });
}

#[allow(clippy::too_many_arguments)]
fn open_popover_window(
    state: Arc<Mutex<EngineState>>,
    parent: Window,
    action_sink: Option<ActionSink>,
    rel_x: i32,
    rel_y: i32,
    width: i32,
    height: i32,
    popover_url: String,
    perm_req_id: Option<u64>,
) {
    let parent_bounds = parent.bounds_in_screen();
    let bounds = Rect {
        x: parent_bounds.x + rel_x,
        y: parent_bounds.y + rel_y,
        width,
        height,
    };
    let win_slot: Arc<Mutex<Option<Window>>> = Arc::new(Mutex::new(None));
    let mut del = PopoverWindowDelegate::new(
        parent,
        bounds,
        popover_url,
        state,
        action_sink,
        perm_req_id,
        win_slot,
    );
    let _ = window_create_top_level(Some(&mut del));
}

#[derive(Clone)]
struct ClientHandlers {
    life_span: LifeSpanHandler,
    load: LoadHandler,
    display: DisplayHandler,
    request: RequestHandler,
    find: FindHandler,
    focus: FocusHandler,
    keyboard: KeyboardHandler,
    jsdialog: JsdialogHandler,
    download: DownloadHandler,
    permission: PermissionHandler,
}

wrap_client! {
    struct KestrelClient {
        handlers: ClientHandlers,
    }

    impl Client {
        fn life_span_handler(&self) -> Option<LifeSpanHandler> {
            Some(self.handlers.life_span.clone())
        }

        fn load_handler(&self) -> Option<LoadHandler> {
            Some(self.handlers.load.clone())
        }

        fn display_handler(&self) -> Option<DisplayHandler> {
            Some(self.handlers.display.clone())
        }

        fn request_handler(&self) -> Option<RequestHandler> {
            Some(self.handlers.request.clone())
        }

        fn find_handler(&self) -> Option<FindHandler> {
            Some(self.handlers.find.clone())
        }

        fn focus_handler(&self) -> Option<FocusHandler> {
            Some(self.handlers.focus.clone())
        }

        fn keyboard_handler(&self) -> Option<KeyboardHandler> {
            Some(self.handlers.keyboard.clone())
        }

        fn jsdialog_handler(&self) -> Option<JsdialogHandler> {
            Some(self.handlers.jsdialog.clone())
        }

        fn download_handler(&self) -> Option<DownloadHandler> {
            Some(self.handlers.download.clone())
        }

        fn permission_handler(&self) -> Option<PermissionHandler> {
            Some(self.handlers.permission.clone())
        }
    }
}

wrap_browser_view_delegate! {
    struct KestrelBrowserViewDelegate {}

    impl ViewDelegate {}

    impl BrowserViewDelegate {
        fn browser_runtime_style(&self) -> RuntimeStyle {
            RuntimeStyle::ALLOY
        }
    }
}

wrap_window_delegate! {
    struct KestrelWindowDelegate {
        window_id: WindowId,
        state: Arc<Mutex<EngineState>>,
    }

    impl ViewDelegate {}

    impl PanelDelegate {}

    impl WindowDelegate {
        fn on_window_created(&self, window: Option<&mut Window>) {
            let Some(window) = window else { return };
            let title = CefString::from("Kestrel Browser");
            window.set_title(Some(&title));

            let action_sink = self
                .state
                .lock()
                .ok()
                .and_then(|g| g.action_sink.clone())
                .unwrap_or_else(|| Arc::new(|_| {}));

            let shell = WindowShell::build(self.window_id, window, action_sink);
            let content_panel = shell.as_ref().map(|s| s.content_panel().clone());

            let views: Vec<(TabId, BrowserView)> = if let Ok(mut guard) = self.state.lock() {
                let is_incognito = guard
                    .window_profiles
                    .get(&self.window_id)
                    .and_then(|pid| guard.profiles.get(pid))
                    .is_some_and(|cfg| cfg.kind == ProfileKind::Incognito);
                if let Some(s) = shell {
                    s.set_incognito(is_incognito);
                    guard.shells.insert(self.window_id, s);
                }
                let views = guard
                    .tabs
                    .iter()
                    .filter(|(_, entry)| entry.window_id == self.window_id)
                    .filter_map(|(&id, entry)| entry.browser_view.clone().map(|bv| (id, bv)))
                    .collect();
                guard.windows.insert(self.window_id, window.clone());
                views
            } else {
                Vec::new()
            };
            if let Some(panel) = content_panel {
                for (_, bv) in &views {
                    let mut view = View::from(bv);
                    panel.add_child_view(Some(&mut view));
                }
            }
            window.show();
            tracing::info!(window = self.window_id.0, "Window created and shown");
        }

        fn on_window_destroyed(&self, _window: Option<&mut Window>) {
            let should_quit = if let Ok(mut guard) = self.state.lock() {
                guard.windows.remove(&self.window_id);
                guard.shells.remove(&self.window_id);
                guard.active_tabs.remove(&self.window_id);
                guard.windows.is_empty()
            } else {
                true
            };
            if should_quit {
                tracing::info!("Last window destroyed; quitting CEF message loop");
                quit_message_loop();
            }
        }

        fn initial_bounds(&self, _window: Option<&mut Window>) -> Rect {
            Rect {
                x: 100,
                y: 100,
                width: 1280,
                height: 800,
            }
        }

        fn can_resize(&self, _window: Option<&mut Window>) -> i32 {
            1
        }

        fn can_maximize(&self, _window: Option<&mut Window>) -> i32 {
            1
        }

        fn can_minimize(&self, _window: Option<&mut Window>) -> i32 {
            1
        }

        fn can_close(&self, _window: Option<&mut Window>) -> i32 {
            1
        }

        fn is_frameless(&self, _window: Option<&mut Window>) -> i32 {
            1
        }

        fn with_standard_window_buttons(&self, _window: Option<&mut Window>) -> i32 {
            1
        }

        fn titlebar_height(
            &self,
            _window: Option<&mut Window>,
            titlebar_height: Option<&mut f32>,
        ) -> i32 {
            if let Some(h) = titlebar_height {
                *h = 42.0;
                1
            } else {
                0
            }
        }
    }
}

#[derive(Debug, Deserialize)]
#[serde(tag = "type", rename_all = "snake_case")]
enum PopoverIpcAction {
    PermissionDecide {
        req_id: u64,
        allow: bool,
    },
    TogglePermission {
        origin: String,
        permission: String,
        allow: bool,
    },
    ResetPermissions {
        origin: String,
    },
    OpenSettings {
        window_id: u64,
    },
}

wrap_display_handler! {
    struct PopoverDisplayHandler {
        state: Arc<Mutex<EngineState>>,
        action_sink: Option<ActionSink>,
        win_slot: Arc<Mutex<Option<Window>>>,
    }

    impl DisplayHandler {
        fn on_console_message(
            &self,
            _browser: Option<&mut Browser>,
            _level: cef::LogSeverity,
            message: Option<&CefString>,
            source: Option<&CefString>,
            _line: i32,
        ) -> i32 {
            let src = source.map(|s| s.to_string()).unwrap_or_default();
            if !src.starts_with("kestrel://popover") {
                return 0;
            }
            let Some(msg) = message.map(|m| m.to_string()) else {
                return 0;
            };
            let Some(json) = msg.strip_prefix("__KESTREL_IPC__:") else {
                return 0;
            };
            if let Ok(action) = serde_json::from_str::<PopoverIpcAction>(json) {
                match action {
                    PopoverIpcAction::PermissionDecide { req_id, allow } => {
                        if let Ok(mut guard) = self.state.lock() {
                            if let Some(mut pending) = guard.pending_permissions.remove(&req_id) {
                                if !pending.is_incognito {
                                    guard.permission_cache.insert(
                                        (pending.origin, pending.perm_key),
                                        StoredPermission {
                                            decision: if allow {
                                                PermissionDecision::Allow
                                            } else {
                                                PermissionDecision::Block
                                            },
                                            expires_us: None,
                                        },
                                    );
                                }
                                if let Some(cb) = pending.on_decide.take() {
                                    cb(Some(allow));
                                }
                            }
                        }
                        if let Ok(guard) = self.win_slot.lock() {
                            if let Some(win) = guard.as_ref() {
                                win.close();
                            }
                        }
                    }
                    PopoverIpcAction::TogglePermission {
                        origin,
                        permission,
                        allow,
                    } => {
                        if let Ok(mut guard) = self.state.lock() {
                            guard.permission_cache.insert(
                                (origin, permission),
                                StoredPermission {
                                    decision: if allow {
                                        PermissionDecision::Allow
                                    } else {
                                        PermissionDecision::Block
                                    },
                                    expires_us: None,
                                },
                            );
                        }
                    }
                    PopoverIpcAction::ResetPermissions { origin } => {
                        if let Ok(mut guard) = self.state.lock() {
                            guard.permission_cache.retain(|(o, _), _| o != &origin);
                        }
                        if let Ok(guard) = self.win_slot.lock() {
                            if let Some(win) = guard.as_ref() {
                                win.close();
                            }
                        }
                    }
                    PopoverIpcAction::OpenSettings { window_id } => {
                        if let Some(sink) = &self.action_sink {
                            sink(ShellAction::OpenInternalPage {
                                window: WindowId(window_id),
                                page: "settings".to_string(),
                            });
                        }
                        if let Ok(guard) = self.win_slot.lock() {
                            if let Some(win) = guard.as_ref() {
                                win.close();
                            }
                        }
                    }
                }
                return 1;
            }
            0
        }
    }
}

wrap_client! {
    struct PopoverClient {
        display: DisplayHandler,
    }

    impl Client {
        fn display_handler(&self) -> Option<DisplayHandler> {
            Some(self.display.clone())
        }
    }
}

wrap_window_delegate! {
    struct PopoverWindowDelegate {
        parent: Window,
        bounds: Rect,
        url: String,
        state: Arc<Mutex<EngineState>>,
        action_sink: Option<ActionSink>,
        perm_req_id: Option<u64>,
        win_slot: Arc<Mutex<Option<Window>>>,
    }

    impl ViewDelegate {}

    impl PanelDelegate {}

    impl WindowDelegate {
        fn on_window_created(&self, window: Option<&mut Window>) {
            let Some(window) = window else { return };
            if let Ok(mut guard) = self.win_slot.lock() {
                *guard = Some(window.clone());
            }
            let mut client = PopoverClient::new(PopoverDisplayHandler::new(
                Arc::clone(&self.state),
                self.action_sink.clone(),
                Arc::clone(&self.win_slot),
            ));
            let cef_url = CefString::from(self.url.as_str());
            let settings = BrowserSettings::default();
            let mut bv_del = KestrelBrowserViewDelegate::new();
            if let Some(bv) = browser_view_create(
                Some(&mut client),
                Some(&cef_url),
                Some(&settings),
                None,
                None,
                Some(&mut bv_del),
            ) {
                let mut view = View::from(&bv);
                window.add_child_view(Some(&mut view));
            }
            window.show();
            window.activate();
        }

        fn on_window_activation_changed(&self, window: Option<&mut Window>, active: i32) {
            if active == 0 {
                if let Some(win) = window {
                    win.close();
                }
            }
        }

        fn on_window_destroyed(&self, _window: Option<&mut Window>) {
            if let Some(req_id) = self.perm_req_id {
                if let Ok(mut guard) = self.state.lock() {
                    if let Some(mut pending) = guard.pending_permissions.remove(&req_id) {
                        if let Some(cb) = pending.on_decide.take() {
                            cb(None);
                        }
                    }
                }
            }
        }

        fn parent_window(
            &self,
            _window: Option<&mut Window>,
            is_menu: Option<&mut i32>,
            can_activate_menu: Option<&mut i32>,
        ) -> Option<Window> {
            if let Some(m) = is_menu {
                *m = 1;
            }
            if let Some(a) = can_activate_menu {
                *a = 1;
            }
            Some(self.parent.clone())
        }

        fn initial_bounds(&self, _window: Option<&mut Window>) -> Rect {
            self.bounds.clone()
        }

        fn is_frameless(&self, _window: Option<&mut Window>) -> i32 {
            1
        }

        fn can_resize(&self, _window: Option<&mut Window>) -> i32 {
            0
        }

        fn can_maximize(&self, _window: Option<&mut Window>) -> i32 {
            0
        }

        fn can_minimize(&self, _window: Option<&mut Window>) -> i32 {
            0
        }
    }
}

wrap_menu_model_delegate! {
    struct ProfileMenuDelegate {
        actions: Arc<Mutex<Vec<ShellAction>>>,
        sink: ActionSink,
    }

    impl MenuModelDelegate {
        fn execute_command(
            &self,
            _menu_model: Option<&mut MenuModel>,
            command_id: i32,
            _event_flags: EventFlags,
        ) {
            let idx = (command_id - 100) as usize;
            if let Ok(guard) = self.actions.lock() {
                if let Some(action) = guard.get(idx).cloned() {
                    (self.sink)(action);
                }
            }
        }
    }
}

wrap_browser_process_handler! {
    struct KestrelBrowserProcessHandler {
        on_ready: ReadyCallback,
        action_sink: ActionSink,
    }

    impl BrowserProcessHandler {
        fn on_context_initialized(&self) {
            tracing::info!("CEF context initialized");
            crate::scheme::register_internal_scheme_handler(Arc::clone(&self.action_sink));
            if let Ok(mut guard) = self.on_ready.lock() {
                if let Some(cb) = guard.take() {
                    cb();
                }
            }
        }
    }
}

wrap_app! {
    struct KestrelApp {
        switches: Vec<(String, Option<String>)>,
        on_ready: ReadyCallback,
        action_sink: ActionSink,
    }

    impl App {
        fn on_register_custom_schemes(&self, registrar: Option<&mut SchemeRegistrar>) {
            if let Some(reg) = registrar {
                let name = CefString::from("kestrel");
                let opts = (*SchemeOptions::STANDARD.as_ref() as i32)
                    | (*SchemeOptions::SECURE.as_ref() as i32)
                    | (*SchemeOptions::FETCH_ENABLED.as_ref() as i32);
                reg.add_custom_scheme(Some(&name), opts);
            }
        }
        fn on_before_command_line_processing(
            &self,
            process_type: Option<&CefString>,
            command_line: Option<&mut CommandLine>,
        ) {
            let Some(cmd) = command_line else { return };
            let ptype = process_type
                .map(|s| s.to_string())
                .unwrap_or_else(|| "browser".to_string());
            tracing::debug!(process_type = %ptype, "Configuring CEF command line");
            for (name, val) in &self.switches {
                let sw = CefString::from(name.as_str());
                match val {
                    Some(v) => {
                        let val_str = CefString::from(v.as_str());
                        cmd.append_switch_with_value(Some(&sw), Some(&val_str));
                    }
                    None => {
                        cmd.append_switch(Some(&sw));
                    }
                }
            }
        }

        fn browser_process_handler(&self) -> Option<BrowserProcessHandler> {
            Some(KestrelBrowserProcessHandler::new(
                Arc::clone(&self.on_ready),
                Arc::clone(&self.action_sink),
            ))
        }
    }
}

/// Runs the CEF browser process, invoking `on_ready` on the UI thread once CEF is initialized.
pub fn run_with_engine<F>(
    config: LaunchConfig,
    action_sink: ActionSink,
    on_ready: F,
) -> Result<i32, CefGlueError>
where
    F: FnOnce() + Send + 'static,
{
    let args = cef::args::Args::new();

    #[cfg(target_os = "macos")]
    let _loader = {
        let exe = std::env::current_exe().map_err(|_| CefGlueError::FrameworkLoadFailed)?;
        let loader = cef::library_loader::LibraryLoader::new(&exe, false);
        if !loader.load() {
            return Err(CefGlueError::FrameworkLoadFailed);
        }
        crate::mac::init_ns_application();
        loader
    };

    let _ = cef::api_hash(cef::sys::CEF_API_VERSION_LAST, 0);

    let mut app = KestrelApp::new(
        config.switches,
        Arc::new(Mutex::new(Some(Box::new(on_ready)))),
        action_sink,
    );

    #[cfg(not(target_os = "macos"))]
    {
        let exit_code = cef::execute_process(
            Some(args.as_main_args()),
            Some(&mut app),
            std::ptr::null_mut(),
        );
        if exit_code >= 0 {
            return Ok(exit_code);
        }
    }

    let mut settings = Settings {
        no_sandbox: 0,
        log_severity: config.log_severity.into(),
        ..Default::default()
    };
    if let Some(cache_path) = &config.cache_path {
        settings.root_cache_path = CefString::from(cache_path.to_string_lossy().as_ref());
    }
    if let Some(log_file) = &config.cef_log_file {
        settings.log_file = CefString::from(log_file.to_string_lossy().as_ref());
    }

    let initialized = cef::initialize(
        Some(args.as_main_args()),
        Some(&settings),
        Some(&mut app),
        std::ptr::null_mut(),
    );
    if initialized != 1 {
        return Err(CefGlueError::InitFailed(cef::get_exit_code()));
    }

    tracing::info!("Entering CEF message loop");
    cef::run_message_loop();

    tracing::info!("Shutting down CEF");
    cef::shutdown();
    Ok(0)
}

/// Entry point for macOS CEF subprocess helpers (`kestrel-helper`).
#[cfg(target_os = "macos")]
pub fn run_helper_process() -> i32 {
    let args = cef::args::Args::new();
    let main_args = args.as_main_args();

    let mut sandbox = cef::sandbox::Sandbox::new();
    sandbox.initialize(main_args);

    let exe = match std::env::current_exe() {
        Ok(p) => p,
        Err(_) => return 1,
    };
    let loader = cef::library_loader::LibraryLoader::new(&exe, true);
    if !loader.load() {
        return 1;
    }

    let _ = cef::api_hash(cef::sys::CEF_API_VERSION_LAST, 0);

    let mut app = KestrelApp::new(Vec::new(), Arc::new(Mutex::new(None)), Arc::new(|_| {}));
    cef::execute_process(Some(main_args), Some(&mut app), std::ptr::null_mut())
}

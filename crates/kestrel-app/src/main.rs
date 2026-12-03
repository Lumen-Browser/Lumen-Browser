//! Kestrel Browser main executable.
#![forbid(unsafe_code)]

use anyhow::Context;
use chromium_glue::{
    queue_ui, run_with_engine, ActionSink, ChromiumEngine, ChromiumLogLevel, LaunchConfig,
};
use clap::Parser;
use kestrel_core::{BrowserStore, Command, Event, LoadState, ProfileId, ProfileKind, TabId};
use kestrel_omnibox::{classify_input, resolve_to_url, DEFAULT_SEARCH_TEMPLATE};
use kestrel_passwords::PasswordVault;
use kestrel_privacy::{BlockerLevel, PrivacyConfig};
use kestrel_storage::{
    clear_browsing_data, now_us, open_db, BookmarksRepo, ClearDataOptions, HistoryRepo, LoginsRepo,
    PrefsRepo, SitePermissionsRepo,
};
use kestrel_sync::{
    KeyringCredentialStore, SqliteSyncDataSource, SyncCredentialStore, SyncEngine, SyncEntityKind,
    SyncStatus, SyncWorkerConfig,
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
    vault: Option<PasswordVault>,
    search_template: String,
    sync_rt: tokio::runtime::Runtime,
    sync_engine: Option<Arc<SyncEngine>>,
    sync_source: Option<Arc<SqliteSyncDataSource>>,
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

    fn logins_json(&self) -> Value {
        let Some(db) = &self.db else {
            return json!([]);
        };
        let Ok(conn) = db.lock() else {
            return json!([]);
        };
        let Ok(rows) = LoginsRepo::new(&conn).list_all() else {
            return json!([]);
        };
        let arr: Vec<Value> = rows
            .into_iter()
            .map(|r| {
                json!({
                    "id": r.id,
                    "origin": r.origin,
                    "username": r.username,
                    "times_used": r.times_used,
                })
            })
            .collect();
        Value::Array(arr)
    }

    fn login_blocklist_json(&self) -> Value {
        let Some(db) = &self.db else {
            return json!([]);
        };
        let Ok(conn) = db.lock() else {
            return json!([]);
        };
        let mut out = Vec::new();
        if let Ok(mut stmt) = conn.prepare("SELECT origin FROM login_blocklist ORDER BY origin ASC")
        {
            if let Ok(rows) = stmt.query_map([], |r| r.get::<_, String>(0)) {
                for orig in rows.flatten() {
                    out.push(Value::String(orig));
                }
            }
        }
        Value::Array(out)
    }

    fn permissions_json(&self) -> Value {
        let Some(db) = &self.db else {
            return json!([]);
        };
        let Ok(conn) = db.lock() else {
            return json!([]);
        };
        let Ok(rows) = SitePermissionsRepo::new(&conn).list_all() else {
            return json!([]);
        };
        let arr: Vec<Value> = rows
            .into_iter()
            .map(|(origin, permission, decision, _)| {
                json!({
                    "origin": origin,
                    "permission": permission,
                    "decision": decision,
                })
            })
            .collect();
        Value::Array(arr)
    }

    fn prefs_json(&self) -> Value {
        let mut map = serde_json::Map::new();
        let priv_cfg = self.store.engine().privacy_config();
        let blocker_str = match priv_cfg.blocker_level {
            BlockerLevel::Off => "off",
            BlockerLevel::Light => "light",
            BlockerLevel::Strong => "strong",
            BlockerLevel::Aggressive => "aggressive",
        };
        map.insert("privacy.blocker_level".to_string(), json!(blocker_str));
        map.insert("privacy.https_only".to_string(), json!(priv_cfg.https_only));
        map.insert(
            "privacy.strip_tracking_params".to_string(),
            json!(priv_cfg.strip_tracking_params),
        );
        map.insert("privacy.send_gpc".to_string(), json!(priv_cfg.send_gpc));
        map.insert("search.template".to_string(), json!(self.search_template));

        if let Some(db) = &self.db {
            if let Ok(conn) = db.lock() {
                let repo = PrefsRepo::new(&conn);
                for key in [
                    "ui.dark_mode",
                    "passwords.offer_save",
                    "passwords.autofill",
                    "privacy.block_popups",
                    "appearance.show_home_button",
                    "appearance.default_zoom",
                    "search.engine",
                    "startup.mode",
                    "startup.url",
                    "downloads.ask_location",
                ] {
                    if let Ok(Some(v)) = repo.get(key) {
                        map.insert(key.to_string(), v);
                    }
                }
            }
        }
        Value::Object(map)
    }

    fn sync_json(&self) -> Value {
        let Some(engine) = &self.sync_engine else {
            return json!({ "connected": false, "status": "disconnected" });
        };
        let (status_str, last_sync_us, last_error) = match engine.status() {
            SyncStatus::Disconnected => ("disconnected", None, None),
            SyncStatus::Idle { last_sync_us } => ("idle", last_sync_us, None),
            SyncStatus::Syncing => ("syncing", None, None),
            SyncStatus::Offline { last_error, .. } => ("offline", None, Some(last_error)),
        };
        let creds = KeyringCredentialStore::new()
            .load_credentials()
            .ok()
            .flatten();
        let connected = creds.is_some();
        let (server_url, username, device_id) = match creds {
            Some(c) => (
                c.server_url.clone(),
                c.username.clone(),
                c.device_id.to_string(),
            ),
            None => (String::new(), String::new(), String::new()),
        };
        let toggles = if let Some(src) = &self.sync_source {
            json!({
                "history": src.is_kind_enabled(SyncEntityKind::History).unwrap_or(true),
                "bookmark": src.is_kind_enabled(SyncEntityKind::Bookmark).unwrap_or(true),
                "password": src.is_kind_enabled(SyncEntityKind::Password).unwrap_or(true),
                "space": src.is_kind_enabled(SyncEntityKind::Space).unwrap_or(true),
                "theme": src.is_kind_enabled(SyncEntityKind::Theme).unwrap_or(true),
                "pref": src.is_kind_enabled(SyncEntityKind::Pref).unwrap_or(true),
                "extension": src.is_kind_enabled(SyncEntityKind::Extension).unwrap_or(true),
            })
        } else {
            json!({})
        };

        json!({
            "connected": connected,
            "status": status_str,
            "server_url": server_url,
            "username": username,
            "device_id": device_id,
            "last_sync_us": last_sync_us,
            "last_error": last_error,
            "toggles": toggles,
        })
    }

    fn notify_sync_change(&self, kind: SyncEntityKind, natural_key: &str) {
        if let (Some(src), Some(engine)) = (&self.sync_source, &self.sync_engine) {
            let _ = src.record_change(kind, natural_key, now_us());
            engine.notify_local_change();
        }
    }

    fn settings_payload(&self) -> Value {
        json!({
            "profiles": self.profiles_json(),
            "logins": self.logins_json(),
            "login_blocklist": self.login_blocklist_json(),
            "permissions": self.permissions_json(),
            "prefs": self.prefs_json(),
            "sync": self.sync_json(),
        })
    }

    fn apply_pref(&mut self, key: &str, value: &Value) {
        if let Some(db) = &self.db {
            if let Ok(conn) = db.lock() {
                let _ = PrefsRepo::new(&conn).set(key, value);
            }
        }
        self.notify_sync_change(SyncEntityKind::Pref, key);
        match key {
            "ui.dark_mode" => {
                if let Some(b) = value.as_bool() {
                    self.store.engine().set_global_dark(b);
                }
            }
            "privacy.blocker_level" => {
                if let Some(s) = value.as_str() {
                    let mut cfg = self.store.engine().privacy_config();
                    cfg.blocker_level = match s {
                        "off" => BlockerLevel::Off,
                        "light" => BlockerLevel::Light,
                        "aggressive" => BlockerLevel::Aggressive,
                        _ => BlockerLevel::Strong,
                    };
                    self.store.engine().set_privacy_config(cfg);
                }
            }
            "privacy.https_only" => {
                if let Some(b) = value.as_bool() {
                    let mut cfg = self.store.engine().privacy_config();
                    cfg.https_only = b;
                    self.store.engine().set_privacy_config(cfg);
                }
            }
            "privacy.strip_tracking_params" => {
                if let Some(b) = value.as_bool() {
                    let mut cfg = self.store.engine().privacy_config();
                    cfg.strip_tracking_params = b;
                    self.store.engine().set_privacy_config(cfg);
                }
            }
            "privacy.send_gpc" => {
                if let Some(b) = value.as_bool() {
                    let mut cfg = self.store.engine().privacy_config();
                    cfg.send_gpc = b;
                    self.store.engine().set_privacy_config(cfg);
                }
            }
            "passwords.offer_save" | "passwords.autofill" => {
                let prefs = self.prefs_json();
                let offer = prefs
                    .get("passwords.offer_save")
                    .and_then(|v| v.as_bool())
                    .unwrap_or(true);
                let autofill = prefs
                    .get("passwords.autofill")
                    .and_then(|v| v.as_bool())
                    .unwrap_or(true);
                self.store.engine().set_password_prefs(offer, autofill);
            }
            "search.engine" => {
                if let Some(engine) = value.as_str() {
                    let tpl = search_template_for_engine(engine).to_string();
                    self.search_template = tpl.clone();
                    if let Some(db) = &self.db {
                        if let Ok(conn) = db.lock() {
                            let _ = PrefsRepo::new(&conn).set("search.template", &json!(tpl));
                        }
                    }
                }
            }
            _ => {}
        }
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
                    self.push_page_data(tab_id, self.settings_payload());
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
                let passwords = params
                    .get("passwords")
                    .and_then(|v| v.as_bool())
                    .unwrap_or(false);
                let range = params
                    .get("range")
                    .and_then(|v| v.as_str())
                    .unwrap_or("all");
                let now = now_us();
                let from_us = match range {
                    "hour" => now.saturating_sub(3_600_000_000),
                    "day" => now.saturating_sub(86_400_000_000),
                    "week" => now.saturating_sub(7 * 86_400_000_000),
                    _ => 0,
                };
                if let Some(db) = &self.db {
                    if let Ok(conn) = db.lock() {
                        let _ = clear_browsing_data(
                            &conn,
                            ClearDataOptions {
                                history,
                                favicons,
                                site_settings,
                                from_us,
                            },
                        );
                        if site_settings {
                            let _ = conn.execute("DELETE FROM site_permissions", []);
                        }
                        if passwords {
                            let _ = conn.execute("DELETE FROM logins", []);
                            let _ = conn.execute("DELETE FROM login_blocklist", []);
                            self.store.engine().load_logins(Vec::new(), Vec::new());
                        }
                    }
                }
                let mut payload = self.settings_payload();
                if let Some(obj) = payload.as_object_mut() {
                    obj.insert("cleared".to_string(), json!(true));
                }
                self.push_page_data(tab_id, payload);
            }
            "settings.set" => {
                if let Some(key) = params.get("key").and_then(|v| v.as_str()) {
                    let val = params.get("value").cloned().unwrap_or(Value::Null);
                    self.apply_pref(key, &val);
                }
                self.push_page_data(tab_id, self.settings_payload());
            }
            "settings.reset_defaults" => {
                self.apply_pref("ui.dark_mode", &json!(false));
                self.apply_pref("privacy.blocker_level", &json!("strong"));
                self.apply_pref("privacy.https_only", &json!(true));
                self.apply_pref("privacy.strip_tracking_params", &json!(true));
                self.apply_pref("privacy.send_gpc", &json!(true));
                self.apply_pref("passwords.offer_save", &json!(true));
                self.apply_pref("passwords.autofill", &json!(true));
                self.apply_pref("search.engine", &json!("duckduckgo"));
                self.apply_pref("startup.mode", &json!("newtab"));
                self.apply_pref("appearance.default_zoom", &json!("100"));
                self.apply_pref("downloads.ask_location", &json!(false));
                let mut payload = self.settings_payload();
                if let Some(obj) = payload.as_object_mut() {
                    obj.insert("reset".to_string(), json!(true));
                }
                self.push_page_data(tab_id, payload);
            }
            "permissions.set" => {
                let origin = params.get("origin").and_then(|v| v.as_str()).unwrap_or("");
                let permission = params
                    .get("permission")
                    .and_then(|v| v.as_str())
                    .unwrap_or("");
                let decision = params
                    .get("decision")
                    .and_then(|v| v.as_str())
                    .unwrap_or("ask");
                if !origin.is_empty() && !permission.is_empty() {
                    self.store
                        .engine()
                        .set_site_permission(origin, permission, decision);
                    if let Some(db) = &self.db {
                        if let Ok(conn) = db.lock() {
                            let repo = SitePermissionsRepo::new(&conn);
                            if decision == "ask" {
                                let _ = repo.delete(origin, permission);
                            } else {
                                let _ = repo.set(origin, permission, decision, None);
                            }
                        }
                    }
                }
                self.push_page_data(tab_id, self.settings_payload());
            }
            "passwords.unblock" => {
                if let Some(origin) = params.get("origin").and_then(|v| v.as_str()) {
                    self.store.engine().remove_login_blocklist(origin);
                    if let Some(db) = &self.db {
                        if let Ok(conn) = db.lock() {
                            let _ = conn
                                .execute("DELETE FROM login_blocklist WHERE origin = ?1", [origin]);
                        }
                    }
                }
                self.push_page_data(tab_id, self.settings_payload());
            }
            "passwords.reveal" => {
                if let Some(id) = params.get("id").and_then(|v| v.as_i64()) {
                    if let (Some(db), Some(vault)) = (&self.db, &self.vault) {
                        if let Ok(conn) = db.lock() {
                            if let Ok(all) = LoginsRepo::new(&conn).list_all() {
                                if let Some(found) = all.into_iter().find(|l| l.id == id) {
                                    if let Ok(pw) = vault.decrypt(
                                        &found.origin,
                                        &found.password_enc,
                                        &found.nonce,
                                    ) {
                                        self.push_page_data(
                                            tab_id,
                                            json!({ "revealed": { "id": id, "password": pw } }),
                                        );
                                    }
                                }
                            }
                        }
                    }
                }
            }
            "profiles.create" => {
                let name = params
                    .get("name")
                    .and_then(|v| v.as_str())
                    .unwrap_or("Profile")
                    .to_string();
                self.create_persistent_profile(name);
                self.push_page_data(tab_id, self.settings_payload());
            }
            "passwords.delete" => {
                if let Some(id) = params.get("id").and_then(|v| v.as_i64()) {
                    if let Some(db) = &self.db {
                        if let Ok(conn) = db.lock() {
                            let repo = LoginsRepo::new(&conn);
                            if let Ok(all) = repo.list_all() {
                                if let Some(found) = all.into_iter().find(|l| l.id == id) {
                                    self.store
                                        .engine()
                                        .remove_login_from_cache(&found.origin, &found.username);
                                }
                            }
                            let _ = repo.delete(id);
                        }
                    }
                }
                self.push_page_data(tab_id, self.settings_payload());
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
            "sync.status" => {
                self.push_page_data(tab_id, self.settings_payload());
            }
            "sync.test_connection" => {
                if let Some(url) = params.get("server_url").and_then(|v| v.as_str()) {
                    let url = url.to_owned();
                    self.sync_rt.spawn(async move {
                        if let Ok(client) = kestrel_sync::SyncClient::new(url) {
                            let _ = client.health().await;
                        }
                    });
                }
            }
            "sync.login" => {
                if let Some(engine) = &self.sync_engine {
                    let server_url = params
                        .get("server_url")
                        .and_then(|v| v.as_str())
                        .unwrap_or("")
                        .to_owned();
                    let username = params
                        .get("username")
                        .and_then(|v| v.as_str())
                        .unwrap_or("")
                        .to_owned();
                    let password = params
                        .get("password")
                        .and_then(|v| v.as_str())
                        .unwrap_or("")
                        .to_owned();
                    let passphrase = params
                        .get("passphrase")
                        .and_then(|v| v.as_str())
                        .unwrap_or("")
                        .to_owned();
                    let device_name = params
                        .get("device_name")
                        .and_then(|v| v.as_str())
                        .unwrap_or("Lumen Desktop")
                        .to_owned();
                    let is_register = params
                        .get("register")
                        .and_then(|v| v.as_bool())
                        .unwrap_or(false);
                    let engine = Arc::clone(engine);
                    self.sync_rt.spawn(async move {
                        let res = if is_register {
                            engine
                                .register_and_connect(
                                    &server_url,
                                    &username,
                                    &password,
                                    &passphrase,
                                    &device_name,
                                )
                                .await
                        } else {
                            engine
                                .login_and_connect(
                                    &server_url,
                                    &username,
                                    &password,
                                    &passphrase,
                                    &device_name,
                                )
                                .await
                        };
                        if let Err(err) = res {
                            tracing::warn!(error = %err, "sync login/register failed");
                        }
                    });
                }
                self.push_page_data(tab_id, self.settings_payload());
            }
            "sync.trigger" => {
                if let Some(engine) = &self.sync_engine {
                    engine.trigger_sync();
                }
                self.push_page_data(tab_id, self.settings_payload());
            }
            "sync.set_toggle" => {
                if let (Some(src), Some(kind_str), Some(enabled)) = (
                    &self.sync_source,
                    params.get("kind").and_then(|v| v.as_str()),
                    params.get("enabled").and_then(|v| v.as_bool()),
                ) {
                    if let Some(kind) = SyncEntityKind::from_str_name(kind_str) {
                        let _ = src.set_kind_enabled(kind, enabled);
                    }
                }
                self.push_page_data(tab_id, self.settings_payload());
            }
            "sync.disconnect" => {
                if let Some(engine) = &self.sync_engine {
                    let _ = engine.disconnect();
                }
                self.push_page_data(tab_id, self.settings_payload());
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
                let url = resolve_to_url(&classified, &ctx.search_template);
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
            let is_dark = ctx.store.engine().toggle_theme(win);
            if let Some(ref db) = ctx.db {
                if let Ok(conn) = db.lock() {
                    let _ = PrefsRepo::new(&conn).set("ui.dark_mode", &Value::Bool(is_dark));
                }
            }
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
        ShellAction::SetSitePermission {
            origin,
            permission,
            decision,
        } => {
            if let Some(ref db) = ctx.db {
                if let Ok(conn) = db.lock() {
                    let repo = SitePermissionsRepo::new(&conn);
                    if decision == "ask" {
                        let _ = repo.delete(&origin, &permission);
                    } else {
                        let _ = repo.set(&origin, &permission, &decision, None);
                    }
                }
            }
        }
        ShellAction::SaveLogin {
            origin,
            username,
            password,
        } => {
            if let (Some(ref db), Some(ref vault)) = (&ctx.db, &ctx.vault) {
                if let Ok((ct, nonce)) = vault.encrypt(&origin, &password) {
                    if let Ok(conn) = db.lock() {
                        let _ = LoginsRepo::new(&conn).save(&origin, None, &username, &ct, &nonce);
                    }
                }
            }
        }
        ShellAction::BlocklistLogin { origin } => {
            if let Some(ref db) = ctx.db {
                if let Ok(conn) = db.lock() {
                    let _ = LoginsRepo::new(&conn).add_blocklist(&origin);
                }
            }
        }
        ShellAction::TriggerSync => {
            if let Some(ref engine) = ctx.sync_engine {
                engine.trigger_sync();
            }
        }
        ShellAction::OpenSyncSettings(window) => {
            if let Ok(url) = Url::parse("kestrel://settings") {
                let _ = ctx.store.dispatch(Command::NewTab {
                    window,
                    url: Some(url),
                    foreground: true,
                });
            }
        }
    }
}

fn search_template_for_engine(engine: &str) -> &'static str {
    match engine {
        "google" => "https://www.google.com/search?q={query}",
        "bing" => "https://www.bing.com/search?q={query}",
        "brave" => "https://search.brave.com/search?q={query}",
        "startpage" => "https://www.startpage.com/sp/search?query={query}",
        "kagi" => "https://kagi.com/search?q={query}",
        _ => DEFAULT_SEARCH_TEMPLATE,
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
        .map(|d| d.join("profiles").join("default"));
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

    let saved_dark = db_conn
        .as_ref()
        .and_then(|db| db.lock().ok())
        .and_then(|conn| PrefsRepo::new(&conn).get("ui.dark_mode").ok().flatten())
        .and_then(|v| v.as_bool())
        .unwrap_or(false);

    let mut saved_privacy = PrivacyConfig::default();
    let mut offer_save_pw = true;
    let mut autofill_pw = true;
    let mut saved_search_template = DEFAULT_SEARCH_TEMPLATE.to_string();
    let mut startup_override: Option<Url> = None;

    if let Some(ref db) = db_conn {
        if let Ok(conn) = db.lock() {
            let prefs = PrefsRepo::new(&conn);
            if let Ok(Some(v)) = prefs.get("privacy.blocker_level") {
                if let Some(s) = v.as_str() {
                    saved_privacy.blocker_level = match s {
                        "off" => BlockerLevel::Off,
                        "light" => BlockerLevel::Light,
                        "aggressive" => BlockerLevel::Aggressive,
                        _ => BlockerLevel::Strong,
                    };
                }
            }
            if let Ok(Some(v)) = prefs.get("privacy.https_only") {
                if let Some(b) = v.as_bool() {
                    saved_privacy.https_only = b;
                }
            }
            if let Ok(Some(v)) = prefs.get("privacy.strip_tracking_params") {
                if let Some(b) = v.as_bool() {
                    saved_privacy.strip_tracking_params = b;
                }
            }
            if let Ok(Some(v)) = prefs.get("privacy.send_gpc") {
                if let Some(b) = v.as_bool() {
                    saved_privacy.send_gpc = b;
                }
            }
            if let Ok(Some(v)) = prefs.get("passwords.offer_save") {
                if let Some(b) = v.as_bool() {
                    offer_save_pw = b;
                }
            }
            if let Ok(Some(v)) = prefs.get("passwords.autofill") {
                if let Some(b) = v.as_bool() {
                    autofill_pw = b;
                }
            }
            if let Ok(Some(v)) = prefs.get("search.template") {
                if let Some(s) = v.as_str() {
                    if !s.is_empty() {
                        saved_search_template = s.to_string();
                    }
                }
            }
            if cli.urls.len() == 1 && cli.urls[0] == "kestrel://newtab" {
                if let Ok(Some(mode)) = prefs.get("startup.mode") {
                    if mode.as_str() == Some("custom") {
                        if let Ok(Some(u)) = prefs.get("startup.url") {
                            if let Some(raw) = u.as_str() {
                                startup_override = Some(resolve_to_url(
                                    &classify_input(raw),
                                    &saved_search_template,
                                ));
                            }
                        }
                    }
                }
            }
        }
    }

    let urls = if let Some(u) = startup_override {
        vec![u]
    } else {
        urls
    };

    let saved_permissions = db_conn
        .as_ref()
        .and_then(|db| db.lock().ok())
        .and_then(|conn| SitePermissionsRepo::new(&conn).list_all().ok())
        .unwrap_or_default();

    let vault = if cli.incognito {
        None
    } else if let Some(ref dir) = cache_path {
        PasswordVault::open_or_create(&dir.join("vault.key")).ok()
    } else {
        None
    };

    let mut saved_logins = Vec::new();
    let mut login_blocklist = Vec::new();
    if let (Some(ref db), Some(ref v)) = (&db_conn, &vault) {
        if let Ok(conn) = db.lock() {
            let repo = LoginsRepo::new(&conn);
            if let Ok(rows) = repo.list_all() {
                for r in rows {
                    if let Ok(pw) = v.decrypt(&r.origin, &r.password_enc, &r.nonce) {
                        saved_logins.push((r.origin, r.username, pw));
                    }
                }
            }
            if let Ok(mut stmt) = conn.prepare("SELECT origin FROM login_blocklist") {
                if let Ok(rows) = stmt.query_map([], |r| r.get::<_, String>(0)) {
                    for orig in rows.flatten() {
                        login_blocklist.push(orig);
                    }
                }
            }
        }
    }

    let sync_rt = tokio::runtime::Builder::new_multi_thread()
        .worker_threads(2)
        .enable_all()
        .build()
        .context("failed to start sync tokio runtime")?;

    let (sync_source, sync_engine) = if let Some(ref conn) = db_conn {
        let src = Arc::new(SqliteSyncDataSource::new(Arc::clone(conn)));
        let eng = Arc::new(SyncEngine::new(
            Arc::new(KeyringCredentialStore::new()),
            src.clone(),
        ));
        let _worker = {
            let _guard = sync_rt.enter();
            eng.spawn_worker(SyncWorkerConfig::default())
        };
        (Some(src), Some(eng))
    } else {
        (None, None)
    };

    if let Ok(mut guard) = ctx_slot.lock() {
        *guard = Some(AppContext {
            store,
            profiles,
            cache_dir: cache_path.clone(),
            db: db_conn,
            vault,
            search_template: saved_search_template,
            sync_rt,
            sync_engine,
            sync_source,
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
            if !saved_permissions.is_empty() {
                ctx.store.engine().load_permissions(saved_permissions);
            }
            if !saved_logins.is_empty() || !login_blocklist.is_empty() {
                ctx.store
                    .engine()
                    .load_logins(saved_logins, login_blocklist);
            }
            ctx.store.engine().set_privacy_config(saved_privacy);
            ctx.store
                .engine()
                .set_password_prefs(offer_save_pw, autofill_pw);
            if saved_dark {
                ctx.store.engine().set_global_dark(true);
            }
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

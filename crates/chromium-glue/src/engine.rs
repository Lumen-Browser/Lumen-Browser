//! Direct Chromium embedder backend implementing [`kestrel_core::BrowserEngine`].

use crate::bridge::ffi;
use crate::{ChromiumGlueError, LaunchConfig};
use cxx::UniquePtr;
use kestrel_core::{
    BrowserEngine, Event, FindOpts, LoadState, ProfileId, ProfileKind, SecurityState, TabDelta,
    TabId, TerminationStatus, WindowId, ZoomLevel,
};
use kestrel_downloads::{
    classify_danger, unique_download_path, DownloadManager, DownloadRecord, DownloadState,
};
use kestrel_ext::should_enable_extensions_for_profile;
use kestrel_pages::{render_internal_page, IpcDispatcher, INTERNAL_CSP};
use kestrel_privacy::PrivacyPipeline;
use kestrel_security::{
    evaluate_permission, CertBypassStore, CertDecision, PermissionDecision, PermissionType,
    StoredPermission,
};
use kestrel_ui::ShellAction;
use serde::{Deserialize, Serialize};
use std::collections::{HashMap, VecDeque};
use std::path::{Path, PathBuf};
use std::pin::Pin;
use std::sync::atomic::{AtomicPtr, AtomicU64, Ordering};
use std::sync::{Arc, Mutex, OnceLock};
use url::Url;
use uuid::Uuid;

/// Callback invoked when Chromium emits a [`kestrel_core::Event`].
pub type EventSink = Arc<dyn Fn(Event) + Send + Sync>;

/// Callback invoked when the user interacts with shell chrome controls (`kestrel://chrome` / `kestrel://popover`).
pub type ActionSink = Arc<dyn Fn(ShellAction) + Send + Sync>;

#[derive(Debug, Deserialize)]
#[serde(tag = "type", rename_all = "snake_case")]
enum ChromeIpcAction {
    Back {
        window_id: u64,
    },
    Forward {
        window_id: u64,
    },
    Reload {
        window_id: u64,
    },
    Home {
        window_id: u64,
    },
    NewTab {
        window_id: u64,
    },
    ToggleTheme {
        window_id: u64,
    },
    ActivateTab {
        tab_id: u64,
    },
    CloseTab {
        tab_id: u64,
    },
    OmniboxSubmit {
        window_id: u64,
        input: String,
    },
    NewIncognitoWindow,
    SwitchProfile {
        profile_id: String,
    },
    CreateProfile {
        name: String,
    },
    OpenInternal {
        window_id: u64,
        page: String,
    },
    OpenProfileMenu {
        window_id: u64,
        x: i32,
        y: i32,
    },
    OpenSiteInfo {
        window_id: u64,
        x: i32,
        y: i32,
    },
    MinimizeWindow {
        window_id: u64,
    },
    MaximizeWindow {
        window_id: u64,
    },
    CloseWindow {
        window_id: u64,
    },
    OpenDevTools {
        window_id: u64,
    },
    NewWindow,
    ForceReload {
        window_id: u64,
    },
    ZoomIn {
        window_id: u64,
    },
    ZoomOut {
        window_id: u64,
    },
    ZoomReset {
        window_id: u64,
    },
    FocusOmnibox {
        window_id: u64,
    },
    Find {
        window_id: u64,
    },
    CloseCurrentTab {
        window_id: u64,
    },
    ChromeReady {
        window_id: u64,
    },
    StartDrag {
        window_id: u64,
    },
    ClosePopover {
        window_id: u64,
    },
    ResizePopover {
        window_id: u64,
        width: i32,
        height: i32,
    },
    OpenCertViewer {
        window_id: u64,
        #[serde(default)]
        dark: bool,
    },
    CloseCertViewer {
        window_id: u64,
    },
    ResizeCertViewer {
        window_id: u64,
        width: i32,
        height: i32,
    },
    ExportCertPem {
        window_id: u64,
        #[serde(default)]
        cert_index: i32,
    },
    SetBlockerLevel {
        window_id: u64,
        level: String,
    },
    ToggleJs {
        window_id: u64,
        enabled: bool,
    },
    TabstripContextMenu {
        window_id: u64,
    },
}

impl From<ChromeIpcAction> for ShellAction {
    fn from(a: ChromeIpcAction) -> Self {
        match a {
            ChromeIpcAction::Back { window_id } => Self::Back(WindowId(window_id)),
            ChromeIpcAction::Forward { window_id } => Self::Forward(WindowId(window_id)),
            ChromeIpcAction::Reload { window_id } => Self::Reload(WindowId(window_id)),
            ChromeIpcAction::Home { window_id } => Self::Home(WindowId(window_id)),
            ChromeIpcAction::NewTab { window_id } => Self::NewTab(WindowId(window_id)),
            ChromeIpcAction::ToggleTheme { window_id } => Self::ToggleTheme(WindowId(window_id)),
            ChromeIpcAction::ActivateTab { tab_id } => Self::ActivateTab(TabId(tab_id)),
            ChromeIpcAction::CloseTab { tab_id } => Self::CloseTab(TabId(tab_id)),
            ChromeIpcAction::OmniboxSubmit { window_id, input } => Self::OmniboxSubmit {
                window: WindowId(window_id),
                input,
            },
            ChromeIpcAction::NewIncognitoWindow => Self::NewIncognitoWindow,
            ChromeIpcAction::SwitchProfile { profile_id } => {
                let id = Uuid::parse_str(&profile_id)
                    .map(ProfileId)
                    .unwrap_or_default();
                Self::SwitchProfile(id)
            }
            ChromeIpcAction::CreateProfile { name } => Self::CreateProfile(name),
            ChromeIpcAction::OpenInternal { window_id, page } => Self::OpenInternalPage {
                window: WindowId(window_id),
                page,
            },
            ChromeIpcAction::OpenProfileMenu { window_id, x, y } => Self::OpenProfileMenu {
                window: WindowId(window_id),
                x,
                y,
            },
            ChromeIpcAction::OpenSiteInfo { window_id, x, y } => Self::OpenSiteInfo {
                window: WindowId(window_id),
                x,
                y,
            },
            ChromeIpcAction::MinimizeWindow { window_id } => {
                Self::MinimizeWindow(WindowId(window_id))
            }
            ChromeIpcAction::MaximizeWindow { window_id } => {
                Self::MaximizeWindow(WindowId(window_id))
            }
            ChromeIpcAction::CloseWindow { window_id } => Self::CloseWindow(WindowId(window_id)),
            ChromeIpcAction::OpenDevTools { window_id } => Self::OpenDevTools(WindowId(window_id)),
            ChromeIpcAction::NewWindow => Self::NewWindow,
            ChromeIpcAction::ForceReload { window_id } => Self::ForceReload(WindowId(window_id)),
            ChromeIpcAction::ZoomIn { window_id } => Self::ZoomIn(WindowId(window_id)),
            ChromeIpcAction::ZoomOut { window_id } => Self::ZoomOut(WindowId(window_id)),
            ChromeIpcAction::ZoomReset { window_id } => Self::ZoomReset(WindowId(window_id)),
            ChromeIpcAction::FocusOmnibox { window_id } => Self::FocusOmnibox(WindowId(window_id)),
            ChromeIpcAction::Find { window_id } => Self::Find(WindowId(window_id)),
            ChromeIpcAction::CloseCurrentTab { window_id } => {
                Self::CloseCurrentTab(WindowId(window_id))
            }
            ChromeIpcAction::ChromeReady { window_id } => Self::Reload(WindowId(window_id)),
            ChromeIpcAction::StartDrag { window_id } => Self::Reload(WindowId(window_id)),
            ChromeIpcAction::ClosePopover { window_id } => Self::Reload(WindowId(window_id)),
            ChromeIpcAction::ResizePopover { window_id, .. } => Self::Reload(WindowId(window_id)),
            ChromeIpcAction::OpenCertViewer { window_id, .. } => Self::Reload(WindowId(window_id)),
            ChromeIpcAction::CloseCertViewer { window_id } => Self::Reload(WindowId(window_id)),
            ChromeIpcAction::ResizeCertViewer { window_id, .. } => {
                Self::Reload(WindowId(window_id))
            }
            ChromeIpcAction::ExportCertPem { window_id, .. } => Self::Reload(WindowId(window_id)),
            ChromeIpcAction::SetBlockerLevel { window_id, .. } => Self::Reload(WindowId(window_id)),
            ChromeIpcAction::ToggleJs { window_id, .. } => Self::Reload(WindowId(window_id)),
            ChromeIpcAction::TabstripContextMenu { window_id } => Self::Reload(WindowId(window_id)),
        }
    }
}

#[derive(Debug, Clone, Serialize)]
struct ChromeTab {
    id: u64,
    title: String,
}

#[derive(Debug, Clone, Serialize)]
struct ChromeProfile {
    id: String,
    name: String,
}

#[derive(Debug, Clone, Serialize)]
struct ChromeStatePayload {
    dark: bool,
    incognito: bool,
    loading: bool,
    active_tab: Option<u64>,
    url: String,
    can_go_back: bool,
    can_go_forward: bool,
    tabs: Vec<ChromeTab>,
    active_profile: Option<String>,
    profiles: Vec<ChromeProfile>,
}

#[derive(Default)]
struct WindowUiState {
    dark: bool,
    incognito: bool,
    loading: bool,
    active_tab: Option<TabId>,
    url: String,
    can_go_back: bool,
    can_go_forward: bool,
    tabs: Vec<(TabId, String)>,
    active_profile: Option<String>,
    profiles: Vec<(String, String)>,
}

impl WindowUiState {
    fn to_json(&self) -> String {
        let payload = ChromeStatePayload {
            dark: self.dark,
            incognito: self.incognito,
            loading: self.loading,
            active_tab: self.active_tab.map(|t| t.0),
            url: self.url.clone(),
            can_go_back: self.can_go_back,
            can_go_forward: self.can_go_forward,
            tabs: self
                .tabs
                .iter()
                .map(|(id, title)| ChromeTab {
                    id: id.0,
                    title: title.clone(),
                })
                .collect(),
            active_profile: self.active_profile.clone(),
            profiles: self
                .profiles
                .iter()
                .map(|(id, name)| ChromeProfile {
                    id: id.clone(),
                    name: name.clone(),
                })
                .collect(),
        };
        serde_json::to_string(&payload).unwrap_or_else(|_| "{}".to_string())
    }
}

struct GlobalBridgeState {
    event_sink: Option<EventSink>,
    action_sink: Option<ActionSink>,
    ready_cb: Option<Box<dyn FnOnce() + Send>>,
    tasks: HashMap<u64, Box<dyn FnOnce() + Send>>,
    ui_queue: VecDeque<Box<dyn FnOnce() + Send>>,
    profiles: HashMap<ProfileId, (ProfileKind, Option<PathBuf>)>,
    windows: HashMap<WindowId, WindowUiState>,
    tab_to_window: HashMap<TabId, WindowId>,
    downloads: DownloadManager,
    permissions: HashMap<(String, String), StoredPermission>,
    cert_bypasses: CertBypassStore,
    privacy: PrivacyPipeline,
    blocked_count: u64,
    ipc: IpcDispatcher,
}

impl Default for GlobalBridgeState {
    fn default() -> Self {
        Self {
            event_sink: None,
            action_sink: None,
            ready_cb: None,
            tasks: HashMap::new(),
            ui_queue: VecDeque::new(),
            profiles: HashMap::new(),
            windows: HashMap::new(),
            tab_to_window: HashMap::new(),
            downloads: DownloadManager::new(),
            permissions: HashMap::new(),
            cert_bypasses: CertBypassStore::default(),
            privacy: PrivacyPipeline::default(),
            blocked_count: 0,
            ipc: IpcDispatcher::new(),
        }
    }
}

static GLOBAL_STATE: OnceLock<Mutex<GlobalBridgeState>> = OnceLock::new();
static RUNTIME_PTR: AtomicPtr<ffi::ChromiumRuntime> = AtomicPtr::new(std::ptr::null_mut());
static NEXT_TASK_ID: AtomicU64 = AtomicU64::new(1);

fn global() -> &'static Mutex<GlobalBridgeState> {
    GLOBAL_STATE.get_or_init(|| Mutex::new(GlobalBridgeState::default()))
}

fn install_runtime(rt: UniquePtr<ffi::ChromiumRuntime>) {
    let raw = rt.into_raw();
    let prev = RUNTIME_PTR.swap(raw, Ordering::SeqCst);
    if !prev.is_null() {
        // SAFETY: `prev` was produced by `UniquePtr::into_raw`.
        let _ = unsafe { UniquePtr::from_raw(prev) };
    }
}

fn clear_runtime() {
    let prev = RUNTIME_PTR.swap(std::ptr::null_mut(), Ordering::SeqCst);
    if !prev.is_null() {
        // SAFETY: `prev` was produced by `UniquePtr::into_raw`.
        let _ = unsafe { UniquePtr::from_raw(prev) };
    }
}

fn with_runtime<R>(f: impl FnOnce(Pin<&mut ffi::ChromiumRuntime>) -> R) -> Option<R> {
    let ptr = RUNTIME_PTR.load(Ordering::SeqCst);
    if ptr.is_null() {
        return None;
    }
    // SAFETY: `ChromiumRuntime` lives on the Chromium UI thread for the duration of the
    // message loop (or test harness) and is never moved; re-entrant callbacks from C++ to
    // Rust occur on the same thread without holding a `Mutex`.
    let pinned = unsafe { Pin::new_unchecked(&mut *ptr) };
    Some(f(pinned))
}

fn push_window_chrome_state(win: WindowId) {
    let payload = if let Ok(guard) = global().lock() {
        guard.windows.get(&win).map(WindowUiState::to_json)
    } else {
        None
    };
    if let Some(json) = payload {
        let _ = with_runtime(|rt| ffi::update_chrome_state(rt, win.0, &json));
    }
}

/// Posts a closure to run on the Chromium UI thread (or immediately if not yet started).
pub fn post_ui<F>(f: F) -> bool
where
    F: FnOnce() + Send + 'static,
{
    queue_ui(f)
}

/// Queues a closure asynchronously for the Chromium UI thread.
pub fn queue_ui<F>(f: F) -> bool
where
    F: FnOnce() + Send + 'static,
{
    let id = NEXT_TASK_ID.fetch_add(1, Ordering::Relaxed);
    let has_runtime = !RUNTIME_PTR.load(Ordering::SeqCst).is_null();
    if let Ok(mut guard) = global().lock() {
        if has_runtime {
            guard.tasks.insert(id, Box::new(f));
        } else {
            guard.ui_queue.push_back(Box::new(f));
        }
    } else {
        return false;
    }
    if has_runtime {
        let _ = with_runtime(|rt| ffi::post_ui_task(rt, id));
    } else {
        // Drain pending closures immediately if running headless/unit mode without active loop.
        let mut pending = Vec::new();
        if let Ok(mut guard) = global().lock() {
            while let Some(task) = guard.ui_queue.pop_front() {
                pending.push(task);
            }
        }
        for task in pending {
            task();
        }
    }
    true
}

/// Posts a closure to the Chromium IO thread (dispatched via task queue).
pub fn post_io<F>(f: F) -> bool
where
    F: FnOnce() + Send + 'static,
{
    queue_ui(f)
}

pub(crate) fn handle_cxx_runtime_ready() {
    let cb = global().lock().ok().and_then(|mut g| g.ready_cb.take());
    if let Some(f) = cb {
        f();
    }
}

pub(crate) fn handle_cxx_ui_task(task_id: u64) {
    let task = global()
        .lock()
        .ok()
        .and_then(|mut g| g.tasks.remove(&task_id));
    if let Some(f) = task {
        f();
    }
}

pub(crate) fn handle_cxx_title_updated(tab_id: u64, title: &str) {
    let tid = TabId(tab_id);
    let sink = if let Ok(mut guard) = global().lock() {
        if let Some(&wid) = guard.tab_to_window.get(&tid) {
            if let Some(w) = guard.windows.get_mut(&wid) {
                if let Some((_, t)) = w.tabs.iter_mut().find(|(id, _)| *id == tid) {
                    *t = title.to_string();
                }
            }
        }
        guard.event_sink.clone()
    } else {
        None
    };
    if let Some(s) = sink {
        s(Event::TabUpdated(
            tid,
            TabDelta {
                title: Some(title.to_string()),
                ..Default::default()
            },
        ));
    }
}

pub(crate) fn handle_cxx_url_committed(
    tab_id: u64,
    raw_url: &str,
    can_go_back: bool,
    can_go_forward: bool,
) {
    let Ok(url) = Url::parse(raw_url) else {
        return;
    };
    let security = match url.scheme() {
        "https" => SecurityState::Secure,
        "kestrel" => SecurityState::Internal,
        _ => SecurityState::Insecure,
    };
    let tid = TabId(tab_id);
    let (sink, win_to_push) = if let Ok(mut guard) = global().lock() {
        let win = guard.tab_to_window.get(&tid).copied();
        if let Some(wid) = win {
            if let Some(w) = guard.windows.get_mut(&wid) {
                if w.active_tab == Some(tid) {
                    w.url = url.to_string();
                    w.can_go_back = can_go_back;
                    w.can_go_forward = can_go_forward;
                }
            }
        }
        (guard.event_sink.clone(), win)
    } else {
        (None, None)
    };
    if let Some(wid) = win_to_push {
        push_window_chrome_state(wid);
    }
    if let Some(s) = sink {
        s(Event::TabUpdated(
            tid,
            TabDelta {
                url: Some(url),
                can_go_back: Some(can_go_back),
                can_go_forward: Some(can_go_forward),
                security: Some(security),
                ..Default::default()
            },
        ));
    }
}

pub(crate) fn handle_cxx_loading_changed(
    tab_id: u64,
    is_loading: bool,
    progress: f64,
    error_code: i32,
    error_text: &str,
) {
    let loading = if error_code != 0 {
        LoadState::Failed {
            error_code,
            error_text: error_text.to_string(),
        }
    } else if is_loading {
        LoadState::Loading { progress }
    } else {
        LoadState::Idle
    };
    let tid = TabId(tab_id);
    let (sink, win_to_push) = if let Ok(mut guard) = global().lock() {
        let wid = guard.tab_to_window.get(&tid).copied();
        let mut pushed = None;
        if let Some(w_id) = wid {
            if let Some(w) = guard.windows.get_mut(&w_id) {
                if w.active_tab == Some(tid) && w.loading != is_loading {
                    w.loading = is_loading;
                    pushed = Some(w_id);
                }
            }
        }
        (guard.event_sink.clone(), pushed)
    } else {
        (None, None)
    };
    if let Some(wid) = win_to_push {
        push_window_chrome_state(wid);
    }
    if let Some(sink) = sink {
        sink(Event::TabUpdated(
            tid,
            TabDelta {
                loading: Some(loading),
                ..Default::default()
            },
        ));
    }
}

pub(crate) fn handle_cxx_render_process_gone(tab_id: u64, status_code: i32) {
    let status = match status_code {
        1 => TerminationStatus::Abnormal,
        2 => TerminationStatus::WasKilled,
        3 => TerminationStatus::OutOfMemory,
        _ => TerminationStatus::Other,
    };
    let sink = global().lock().ok().and_then(|g| g.event_sink.clone());
    if let Some(sink) = sink {
        sink(Event::RendererCrashed {
            tab: TabId(tab_id),
            status,
        });
    }
}

pub(crate) fn handle_cxx_download_started(
    download_id: u32,
    url: &str,
    suggested_filename: &str,
    mime_type: &str,
    total_bytes: i64,
) {
    let dir = std::env::temp_dir().join("kestrel-downloads");
    let target_path = unique_download_path(&dir, suggested_filename);
    let danger = classify_danger(suggested_filename, mime_type);
    if let Ok(mut guard) = global().lock() {
        guard.downloads.upsert(DownloadRecord {
            id: download_id,
            url: url.to_string(),
            target_path,
            mime_type: mime_type.to_string(),
            state: DownloadState::InProgress,
            received_bytes: 0,
            total_bytes,
            speed_bps: 0,
            danger,
        });
    }
}

pub(crate) fn handle_cxx_fullscreen_changed(tab_id: u64, fullscreen: bool) {
    let sink = global().lock().ok().and_then(|g| g.event_sink.clone());
    if let Some(sink) = sink {
        sink(Event::FullscreenChanged {
            tab: TabId(tab_id),
            fullscreen,
        });
    }
}

pub(crate) fn handle_cxx_popup_blocked(source_tab_id: u64, target_url: &str) {
    let sink = global().lock().ok().and_then(|g| g.event_sink.clone());
    if let Some(sink) = sink {
        sink(Event::PopupBlocked {
            source_tab: TabId(source_tab_id),
            target_url: target_url.to_string(),
        });
    }
}

pub(crate) fn handle_cxx_internal_resource(raw_url: &str) -> ffi::InternalResourceResult {
    let Ok(parsed) = Url::parse(raw_url) else {
        return ffi::InternalResourceResult {
            handled: false,
            status: 404,
            mime_type: "text/plain".to_string(),
            csp: INTERNAL_CSP.to_string(),
            body: Vec::new(),
        };
    };
    if parsed.scheme() != "kestrel" {
        return ffi::InternalResourceResult {
            handled: false,
            status: 403,
            mime_type: "text/plain".to_string(),
            csp: INTERNAL_CSP.to_string(),
            body: Vec::new(),
        };
    }
    let host = parsed.host_str().unwrap_or("newtab");
    let page = render_internal_page(host);
    ffi::InternalResourceResult {
        handled: true,
        status: page.status,
        mime_type: page.mime_type.to_string(),
        csp: page.csp.to_string(),
        body: page.body,
    }
}

pub(crate) fn handle_cxx_shell_ipc(window_id: u64, tab_id: u64, origin: &str, payload_json: &str) {
    let Ok(origin_url) = Url::parse(origin) else {
        return;
    };
    if origin_url.scheme() != "kestrel" {
        tracing::warn!(%origin, "Denied IPC from non-kestrel origin");
        return;
    }

    if origin.starts_with("kestrel://chrome") || origin.starts_with("kestrel://popover") {
        if let Ok(action) = serde_json::from_str::<ChromeIpcAction>(payload_json) {
            if let ChromeIpcAction::ChromeReady { window_id } = action {
                push_window_chrome_state(WindowId(window_id));
                return;
            }
            if let ChromeIpcAction::StartDrag { window_id } = action {
                let _ = with_runtime(|rt| ffi::start_window_drag(rt, window_id));
                return;
            }
            if let ChromeIpcAction::TabstripContextMenu { window_id } = action {
                let _ = with_runtime(|rt| ffi::show_tabstrip_context_menu(rt, window_id));
                return;
            }
            if let ChromeIpcAction::ClosePopover { window_id } = action {
                let _ = with_runtime(|rt| ffi::close_popover(rt, window_id));
                return;
            }
            if let ChromeIpcAction::ResizePopover {
                window_id,
                width,
                height,
            } = action
            {
                let _ = with_runtime(|rt| ffi::resize_popover(rt, window_id, width, height));
                return;
            }
            if let ChromeIpcAction::OpenCertViewer { window_id, dark } = action {
                let is_dark = if dark {
                    true
                } else {
                    global()
                        .lock()
                        .ok()
                        .and_then(|g| g.windows.get(&WindowId(window_id)).map(|u| u.dark))
                        .unwrap_or(false)
                };
                let _ = with_runtime(|rt| ffi::show_certificate_viewer(rt, window_id, is_dark));
                return;
            }
            if let ChromeIpcAction::CloseCertViewer { window_id } = action {
                let _ = with_runtime(|rt| ffi::close_certificate_viewer(rt, window_id));
                return;
            }
            if let ChromeIpcAction::ResizeCertViewer {
                window_id,
                width,
                height,
            } = action
            {
                let _ =
                    with_runtime(|rt| ffi::resize_certificate_viewer(rt, window_id, width, height));
                return;
            }
            if let ChromeIpcAction::ExportCertPem {
                window_id,
                cert_index,
            } = action
            {
                let _ = with_runtime(|rt| ffi::export_cert_pem(rt, window_id, cert_index));
                return;
            }
            if let ChromeIpcAction::ToggleJs { window_id, enabled } = action {
                tracing::debug!(window_id, enabled, "Toggle JS requested");
                return;
            }
            if let ChromeIpcAction::SetBlockerLevel { window_id, level } = action {
                let lvl = match level.as_str() {
                    "off" => kestrel_privacy::BlockerLevel::Off,
                    "light" => kestrel_privacy::BlockerLevel::Light,
                    "aggressive" => kestrel_privacy::BlockerLevel::Aggressive,
                    _ => kestrel_privacy::BlockerLevel::Strong,
                };
                if let Ok(mut guard) = global().lock() {
                    let mut cfg = guard.privacy.config().clone();
                    cfg.blocker_level = lvl;
                    guard.privacy.set_config(cfg);
                }
                if let Some(s) = global().lock().ok().and_then(|g| g.action_sink.clone()) {
                    s(ShellAction::Reload(WindowId(window_id)));
                }
                return;
            }
            let sink = global().lock().ok().and_then(|g| g.action_sink.clone());
            if let Some(s) = sink {
                s(action.into());
            }
            return;
        }
    }

    // Standard internal page IPC (`kestrel://settings`, `kestrel://history`, etc.)
    if let Ok(val) = serde_json::from_str::<serde_json::Value>(payload_json) {
        if let Some(method) = val.get("method").and_then(|m| m.as_str()) {
            let params = val
                .get("params")
                .cloned()
                .unwrap_or_else(|| serde_json::json!({}));
            let sink = if let Ok(mut guard) = global().lock() {
                let _ = guard.ipc.handle_raw(&origin_url, payload_json);
                guard.action_sink.clone()
            } else {
                None
            };
            if let Some(sink) = sink {
                sink(ShellAction::PageIpc {
                    tab_id: TabId(tab_id),
                    method: method.to_string(),
                    params,
                });
            }
            let _ = window_id;
        }
    }
}

pub(crate) fn handle_cxx_eval_permission(
    _tab_id: u64,
    origin: &str,
    permission_key: &str,
    is_incognito: bool,
) -> i32 {
    let perm = match permission_key {
        "camera" => PermissionType::Camera,
        "microphone" => PermissionType::Microphone,
        "geolocation" => PermissionType::Geolocation,
        "notifications" => PermissionType::Notifications,
        "clipboard" => PermissionType::Clipboard,
        "midi" => PermissionType::Midi,
        _ => PermissionType::Unknown(0),
    };
    let decision = if let Ok(guard) = global().lock() {
        let stored = guard
            .permissions
            .get(&(origin.to_string(), permission_key.to_string()));
        evaluate_permission(origin, perm, is_incognito, stored, 0)
    } else {
        PermissionDecision::Ask
    };
    match decision {
        PermissionDecision::Allow => 0,
        PermissionDecision::Block => 1,
        PermissionDecision::Ask => 2,
    }
}

pub(crate) fn handle_cxx_eval_cert(
    _tab_id: u64,
    host: &str,
    cert_fingerprint_sha256: &str,
    is_hsts: bool,
) -> i32 {
    let decision = if let Ok(guard) = global().lock() {
        guard
            .cert_bypasses
            .evaluate(host, cert_fingerprint_sha256, is_hsts, 0)
    } else {
        CertDecision::BlockNonBypassable
    };
    match decision {
        CertDecision::BypassedByUser => 0,
        CertDecision::BlockBypassable => 1,
        CertDecision::BlockNonBypassable => 2,
    }
}

pub(crate) fn handle_cxx_eval_url(
    url: &str,
    first_party_url: &str,
    resource_type: &str,
    _is_incognito: bool,
) -> ffi::UrlFilterResult {
    let decision = if let Ok(mut guard) = global().lock() {
        let d = guard
            .privacy
            .evaluate_request(url, first_party_url, resource_type);
        if d.block {
            guard.blocked_count = guard.blocked_count.saturating_add(1);
        }
        d
    } else {
        return ffi::UrlFilterResult {
            block: false,
            has_redirect: false,
            redirect_url: String::new(),
            add_gpc_header: true,
        };
    };
    ffi::UrlFilterResult {
        block: decision.block,
        has_redirect: decision.redirect_url.is_some(),
        redirect_url: decision.redirect_url.unwrap_or_default(),
        add_gpc_header: decision.add_gpc_header,
    }
}

/// Signals the Chromium UI message loop to exit cleanly.
pub fn quit_message_loop() {
    let _ = with_runtime(ffi::quit_message_loop);
}

/// Runs a Chromium child subprocess (`--type=renderer`, `--type=gpu-process`, etc.).
pub fn run_subprocess() -> i32 {
    let raw_args: Vec<String> = std::env::args().collect();
    let arg_refs: Vec<&str> = raw_args.iter().map(String::as_str).collect();
    let mut rt = ffi::init_chromium(&arg_refs, "", "", 3, true, true, true);
    if let Some(pin) = rt.as_mut() {
        ffi::run_message_loop(pin)
    } else {
        1
    }
}

/// Initializes the Chromium embedder runtime and runs its UI message loop.
pub fn run_with_engine<F>(
    config: LaunchConfig,
    action_sink: ActionSink,
    on_ready: F,
) -> Result<i32, ChromiumGlueError>
where
    F: FnOnce() + Send + 'static,
{
    let raw_args: Vec<String> = std::env::args().collect();
    let arg_refs: Vec<&str> = raw_args.iter().map(String::as_str).collect();
    let cache_str = config
        .cache_path
        .as_ref()
        .map(|p| p.to_string_lossy().into_owned())
        .unwrap_or_default();
    let log_str = config
        .chromium_log_file
        .as_ref()
        .map(|p| p.to_string_lossy().into_owned())
        .unwrap_or_default();

    let rt = ffi::init_chromium(
        &arg_refs,
        &cache_str,
        &log_str,
        config.log_severity as i32,
        true, // AGENTS.md §9.1: sandbox always enabled
        true, // AGENTS.md §9.1: site isolation always enabled
        true,
    );
    if rt.is_null() {
        return Err(ChromiumGlueError::InitFailed(-1));
    }

    install_runtime(rt);
    let pending_profiles: Vec<(ProfileId, ProfileKind, Option<PathBuf>)>;
    {
        let mut guard = global()
            .lock()
            .map_err(|_| ChromiumGlueError::InitFailed(-2))?;
        guard.action_sink = Some(action_sink);
        pending_profiles = guard
            .profiles
            .iter()
            .map(|(id, (kind, dir))| (*id, *kind, dir.clone()))
            .collect();
        guard.ready_cb = Some(Box::new(move || {
            for (pid, kind, dir) in pending_profiles {
                let storage = dir
                    .as_ref()
                    .map(|p| p.to_string_lossy().into_owned())
                    .unwrap_or_default();
                let pid_str = pid.0.to_string();
                let _ = with_runtime(|rt| {
                    ffi::register_profile(rt, &pid_str, kind != ProfileKind::Persistent, &storage)
                });
            }
            on_ready();
        }));
    }

    let exit_code = with_runtime(ffi::run_message_loop).unwrap_or(0);
    clear_runtime();
    Ok(exit_code)
}

/// Direct Chromium-backed implementation of [`kestrel_core::BrowserEngine`].
#[derive(Clone, Default)]
pub struct ChromiumEngine;

impl ChromiumEngine {
    /// Creates a new [`ChromiumEngine`] wired to the global `cxx::bridge` runtime.
    pub fn new(event_sink: Option<EventSink>, action_sink: Option<ActionSink>) -> Self {
        if let Ok(mut guard) = global().lock() {
            guard.event_sink = event_sink;
            guard.action_sink = action_sink;
        }
        Self
    }

    /// Registers a profile's storage/isolation mode (`BrowserContext` / off-the-record).
    pub fn register_profile(
        &self,
        profile_id: ProfileId,
        kind: ProfileKind,
        cache_dir: Option<PathBuf>,
    ) {
        let _ext_enabled = should_enable_extensions_for_profile(kind);
        let storage = cache_dir
            .as_ref()
            .map(|p| p.to_string_lossy().into_owned())
            .unwrap_or_default();
        if let Ok(mut guard) = global().lock() {
            guard.profiles.insert(profile_id, (kind, cache_dir));
        }
        let pid_str = profile_id.0.to_string();
        let _ = with_runtime(|rt| {
            ffi::register_profile(rt, &pid_str, kind != ProfileKind::Persistent, &storage)
        });
    }

    /// Toggles the Light/Dark shell theme on `window_id`.
    pub fn toggle_theme(&self, window_id: WindowId) {
        if let Ok(mut guard) = global().lock() {
            if let Some(w) = guard.windows.get_mut(&window_id) {
                w.dark = !w.dark;
            }
        }
        push_window_chrome_state(window_id);
    }

    /// Pushes JSON data to `window.__kestrelPageData(...)` on a `kestrel://` internal page.
    pub fn send_page_data(&self, tab_id: TabId, json: String) {
        let script = format!("window.__kestrelPageData && window.__kestrelPageData({json});");
        let _ = with_runtime(|rt| ffi::execute_js_internal(rt, tab_id.0, &script));
    }

    /// Returns a snapshot of tracked downloads.
    pub fn list_downloads(&self) -> Vec<DownloadRecord> {
        global()
            .lock()
            .ok()
            .map(|g| g.downloads.list().into_iter().cloned().collect())
            .unwrap_or_default()
    }

    /// Syncs the profile list to all open window shells.
    pub fn sync_profiles(&self, profiles: Vec<(ProfileId, String)>) {
        let pairs: Vec<(String, String)> = profiles
            .into_iter()
            .map(|(id, name)| (id.0.to_string(), name))
            .collect();
        let win_ids: Vec<WindowId> = if let Ok(mut guard) = global().lock() {
            for w in guard.windows.values_mut() {
                w.profiles = pairs.clone();
            }
            guard.windows.keys().copied().collect()
        } else {
            Vec::new()
        };
        for wid in win_ids {
            push_window_chrome_state(wid);
        }
    }

    /// Opens native docked Chrome DevTools for `tab`.
    pub fn open_devtools_for_tab(&self, tab: TabId) {
        let _ = with_runtime(|rt| ffi::open_devtools(rt, tab.0));
    }

    /// Closes the given browser window.
    pub fn close_window(&self, window_id: WindowId) {
        let _ = <Self as BrowserEngine>::close_window(self, window_id);
    }

    /// Minimizes the given browser window.
    pub fn minimize_window(&self, window_id: WindowId) {
        let _ = with_runtime(|rt| ffi::minimize_window(rt, window_id.0));
    }

    /// Toggles maximize/restore on the given browser window.
    pub fn toggle_maximize_window(&self, window_id: WindowId) {
        let _ = with_runtime(|rt| ffi::toggle_maximize_window(rt, window_id.0));
    }

    /// Requests the Site Info / SSL popover anchored at `(x, y)` in `window_id`.
    pub fn show_site_info_popover(&self, window_id: WindowId, x: i32, y: i32, current_url: String) {
        let (level_str, blocked, dark) = if let Ok(guard) = global().lock() {
            let lvl = match guard.privacy.config().blocker_level {
                kestrel_privacy::BlockerLevel::Off => "off",
                kestrel_privacy::BlockerLevel::Light => "light",
                kestrel_privacy::BlockerLevel::Strong => "strong",
                kestrel_privacy::BlockerLevel::Aggressive => "aggressive",
            };
            let is_dark = guard
                .windows
                .get(&window_id)
                .is_some_and(|w| w.dark || w.incognito);
            (lvl, guard.blocked_count, is_dark)
        } else {
            ("strong", 0, false)
        };
        let _ = with_runtime(|rt| {
            ffi::show_site_info(
                rt,
                window_id.0,
                x,
                y,
                &current_url,
                level_str,
                blocked,
                dark,
            )
        });
    }

    /// Requests the profile & app menu anchored at `(x, y)` in `window_id`.
    pub fn show_profile_menu(
        &self,
        window_id: WindowId,
        x: i32,
        y: i32,
        profiles: Vec<(ProfileId, String)>,
    ) {
        let json_list: Vec<serde_json::Value> = profiles
            .iter()
            .map(|(id, name)| serde_json::json!({ "id": id.0.to_string(), "name": name }))
            .collect();
        let payload = serde_json::to_string(&json_list).unwrap_or_else(|_| "[]".to_string());
        self.sync_profiles(profiles);
        let _ = with_runtime(|rt| ffi::show_profile_menu(rt, window_id.0, x, y, &payload));
    }
}

impl BrowserEngine for ChromiumEngine {
    type Error = ChromiumGlueError;

    fn create_window(&self, window: WindowId, profile: ProfileId) -> Result<(), Self::Error> {
        let pid_str = profile.0.to_string();
        if let Ok(mut guard) = global().lock() {
            let is_incog = guard
                .profiles
                .get(&profile)
                .is_some_and(|(k, _)| *k != ProfileKind::Persistent);
            guard.windows.insert(
                window,
                WindowUiState {
                    incognito: is_incog,
                    active_profile: Some(pid_str.clone()),
                    ..Default::default()
                },
            );
        }
        let _ = with_runtime(|rt| ffi::create_window(rt, window.0, &pid_str));
        push_window_chrome_state(window);
        Ok(())
    }

    fn close_window(&self, window: WindowId) -> Result<(), Self::Error> {
        if let Ok(mut guard) = global().lock() {
            guard.windows.remove(&window);
        }
        let _ = with_runtime(|rt| ffi::close_window(rt, window.0));
        Ok(())
    }

    fn create_tab(
        &self,
        tab: TabId,
        profile: ProfileId,
        window: WindowId,
        url: &Url,
    ) -> Result<(), Self::Error> {
        let pid_str = profile.0.to_string();
        if let Ok(mut guard) = global().lock() {
            guard.tab_to_window.insert(tab, window);
            if let Some(w) = guard.windows.get_mut(&window) {
                w.tabs.push((tab, url.as_str().to_string()));
                w.active_tab = Some(tab);
                w.url = url.to_string();
            }
        }
        let _ = with_runtime(|rt| ffi::create_tab(rt, tab.0, &pid_str, window.0, url.as_str()));
        push_window_chrome_state(window);
        Ok(())
    }

    fn close_tab(&self, tab: TabId) -> Result<(), Self::Error> {
        let win = if let Ok(mut guard) = global().lock() {
            let w_id = guard.tab_to_window.remove(&tab);
            if let Some(wid) = w_id {
                if let Some(w) = guard.windows.get_mut(&wid) {
                    w.tabs.retain(|(id, _)| *id != tab);
                }
            }
            w_id
        } else {
            None
        };
        let _ = with_runtime(|rt| ffi::close_tab(rt, tab.0));
        if let Some(wid) = win {
            push_window_chrome_state(wid);
        }
        Ok(())
    }

    fn activate_tab(&self, window: WindowId, tab: TabId) -> Result<(), Self::Error> {
        if let Ok(mut guard) = global().lock() {
            if let Some(w) = guard.windows.get_mut(&window) {
                w.active_tab = Some(tab);
            }
        }
        let _ = with_runtime(|rt| ffi::activate_tab(rt, window.0, tab.0));
        push_window_chrome_state(window);
        Ok(())
    }

    fn navigate(&self, tab: TabId, url: &Url) -> Result<(), Self::Error> {
        let _ = with_runtime(|rt| ffi::navigate(rt, tab.0, url.as_str()));
        Ok(())
    }

    fn go_back(&self, tab: TabId) -> Result<(), Self::Error> {
        let _ = with_runtime(|rt| ffi::go_back(rt, tab.0));
        Ok(())
    }

    fn go_forward(&self, tab: TabId) -> Result<(), Self::Error> {
        let _ = with_runtime(|rt| ffi::go_forward(rt, tab.0));
        Ok(())
    }

    fn reload(&self, tab: TabId, hard: bool) -> Result<(), Self::Error> {
        let _ = with_runtime(|rt| ffi::reload(rt, tab.0, hard));
        Ok(())
    }

    fn stop_load(&self, tab: TabId) -> Result<(), Self::Error> {
        let _ = with_runtime(|rt| ffi::stop_load(rt, tab.0));
        Ok(())
    }

    fn find(&self, tab: TabId, query: &str, opts: FindOpts) -> Result<(), Self::Error> {
        let _ = with_runtime(|rt| {
            ffi::find_in_page(
                rt,
                tab.0,
                query,
                opts.forward,
                opts.match_case,
                opts.find_next,
            )
        });
        Ok(())
    }

    fn stop_finding(&self, tab: TabId, clear_selection: bool) -> Result<(), Self::Error> {
        let _ = with_runtime(|rt| ffi::stop_finding(rt, tab.0, clear_selection));
        Ok(())
    }

    fn set_zoom(&self, tab: TabId, level: ZoomLevel) -> Result<(), Self::Error> {
        let _ = with_runtime(|rt| ffi::set_zoom(rt, tab.0, level.0));
        Ok(())
    }

    fn set_audio_muted(&self, tab: TabId, muted: bool) -> Result<(), Self::Error> {
        let _ = with_runtime(|rt| ffi::set_audio_muted(rt, tab.0, muted));
        Ok(())
    }

    fn print_to_pdf(&self, tab: TabId, path: &Path) -> Result<(), Self::Error> {
        let p = path.to_string_lossy();
        let _ = with_runtime(|rt| ffi::print_to_pdf(rt, tab.0, &p));
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use kestrel_core::{BrowserStore, Command};

    #[test]
    fn cxx_bridge_end_to_end_navigation_privacy_and_isolation() {
        let rt = ffi::init_chromium(&[], "", "", 2, true, true, true);
        assert!(!rt.is_null());

        let events = Arc::new(Mutex::new(Vec::<Event>::new()));
        let events_clone = Arc::clone(&events);
        let engine = ChromiumEngine::new(
            Some(Arc::new(move |ev| {
                if let Ok(mut g) = events_clone.lock() {
                    g.push(ev);
                }
            })),
            None,
        );
        install_runtime(rt);

        let (mut store, profile) = BrowserStore::new(engine);
        store
            .engine()
            .register_profile(profile, ProfileKind::Persistent, None);

        let url = Url::parse("http://example.com/?utm_source=test&keep=1").unwrap();
        let evs = store
            .dispatch(Command::NewWindow {
                profile,
                url: Some(url),
            })
            .unwrap();
        assert!(!evs.is_empty());

        // Privacy pipeline should upgrade http -> https and strip utm_source
        let recorded = events.lock().unwrap().clone();
        let committed_https = recorded.iter().any(|ev| {
            matches!(
                ev,
                Event::TabUpdated(_, TabDelta { url: Some(u), .. })
                    if u.as_str() == "https://example.com/?keep=1"
            )
        });
        assert!(
            committed_https,
            "expected HTTPS upgrade + utm strip in {recorded:?}"
        );

        // Adblock should block doubleclick.net
        let filter_res = handle_cxx_eval_url(
            "https://stats.doubleclick.net/beacon",
            "https://example.com/",
            "script",
            false,
        );
        assert!(filter_res.block);
        assert!(filter_res.add_gpc_header);

        // Internal scheme handler should reject non-kestrel origins
        assert!(!handle_cxx_internal_resource("https://evil.example/settings").handled);
        assert!(handle_cxx_internal_resource("kestrel://newtab").handled);

        // Clean up global runtime handle for subsequent tests
        clear_runtime();
    }
}

//! Web-based chrome shell (`kestrel://chrome`) hosted in a top-level CEF Views `Window`.

use cef::{
    browser_view_create, panel_create, rc::Rc, wrap_browser_view_delegate, wrap_client,
    wrap_display_handler, wrap_drag_handler, wrap_life_span_handler, wrap_load_handler,
    AxisAlignment, BoxLayoutSettings, Browser, BrowserSettings, BrowserView, BrowserViewDelegate,
    CefString, Client, DisplayHandler, DragHandler, DraggableRegion, Frame, ImplBoxLayout,
    ImplBrowser, ImplBrowserViewDelegate, ImplClient, ImplDisplayHandler, ImplDragHandler,
    ImplFrame, ImplLifeSpanHandler, ImplLoadHandler, ImplPanel, ImplViewDelegate, ImplWindow,
    LifeSpanHandler, LoadHandler, LogSeverity, Panel, RuntimeStyle, Size, View, Window,
    WrapBrowserViewDelegate, WrapClient, WrapDisplayHandler, WrapDragHandler, WrapLifeSpanHandler,
    WrapLoadHandler,
};
use kestrel_core::{ProfileId, TabId, WindowId};
use kestrel_ui::ShellAction;
use serde::{Deserialize, Serialize};
use std::sync::{Arc, Mutex};
use uuid::Uuid;

#[derive(Debug, Deserialize)]
#[serde(tag = "type", rename_all = "snake_case")]
enum ChromeIpcAction {
    Back { window_id: u64 },
    Forward { window_id: u64 },
    Reload { window_id: u64 },
    Home { window_id: u64 },
    NewTab { window_id: u64 },
    ToggleTheme { window_id: u64 },
    ActivateTab { tab_id: u64 },
    CloseTab { tab_id: u64 },
    OmniboxSubmit { window_id: u64, input: String },
    NewIncognitoWindow,
    SwitchProfile { profile_id: String },
    CreateProfile { name: String },
    OpenInternal { window_id: u64, page: String },
    OpenProfileMenu { window_id: u64, x: i32, y: i32 },
    OpenSiteInfo { window_id: u64, x: i32, y: i32 },
    MinimizeWindow { window_id: u64 },
    MaximizeWindow { window_id: u64 },
    CloseWindow { window_id: u64 },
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
        }
    }
}

/// Callback invoked when the user interacts with shell chrome controls.
pub type ActionSink = Arc<dyn Fn(ShellAction) + Send + Sync>;

const CHROME_HEIGHT: i32 = 92;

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
    active_tab: Option<u64>,
    url: String,
    can_go_back: bool,
    can_go_forward: bool,
    tabs: Vec<ChromeTab>,
    active_profile: Option<String>,
    profiles: Vec<ChromeProfile>,
}

#[derive(Default)]
struct ChromeInner {
    browser: Option<Browser>,
    loaded: bool,
    dark: bool,
    incognito: bool,
    active_tab: Option<TabId>,
    url: String,
    can_go_back: bool,
    can_go_forward: bool,
    tabs: Vec<(TabId, String)>,
    active_profile: Option<String>,
    profiles: Vec<(String, String)>,
}

impl ChromeInner {
    fn push_js(&self) {
        if !self.loaded {
            return;
        }
        let Some(ref browser) = self.browser else {
            return;
        };
        let Some(frame) = browser.main_frame() else {
            return;
        };
        let payload = ChromeStatePayload {
            dark: self.dark,
            incognito: self.incognito,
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
        if let Ok(json) = serde_json::to_string(&payload) {
            let js = format!("window.__kestrelUpdateState && window.__kestrelUpdateState({json});");
            let code = CefString::from(js.as_str());
            let script_url = CefString::from("kestrel://chrome/update.js");
            frame.execute_java_script(Some(&code), Some(&script_url), 0);
        }
    }
}

wrap_life_span_handler! {
    struct ChromeLifeSpanHandler {
        inner: Arc<Mutex<ChromeInner>>,
    }

    impl LifeSpanHandler {
        fn on_after_created(&self, browser: Option<&mut Browser>) {
            if let Some(b) = browser {
                if let Ok(mut guard) = self.inner.lock() {
                    guard.browser = Some(b.clone());
                }
            }
        }
    }
}

wrap_load_handler! {
    struct ChromeLoadHandler {
        inner: Arc<Mutex<ChromeInner>>,
    }

    impl LoadHandler {
        fn on_load_end(
            &self,
            _browser: Option<&mut Browser>,
            frame: Option<&mut Frame>,
            _http_status_code: i32,
        ) {
            if frame.is_some_and(|f| f.is_main() != 0) {
                if let Ok(mut guard) = self.inner.lock() {
                    guard.loaded = true;
                    guard.push_js();
                }
            }
        }
    }
}

wrap_display_handler! {
    struct ChromeDisplayHandler {
        action_sink: ActionSink,
    }

    impl DisplayHandler {
        fn on_console_message(
            &self,
            _browser: Option<&mut Browser>,
            _level: LogSeverity,
            message: Option<&CefString>,
            source: Option<&CefString>,
            _line: i32,
        ) -> i32 {
            let src = source.map(|s| s.to_string()).unwrap_or_default();
            if !src.starts_with("kestrel://chrome") {
                return 0;
            }
            if let Some(msg) = message.map(|m| m.to_string()) {
                if let Some(json) = msg.strip_prefix("__KESTREL_IPC__:") {
                    match serde_json::from_str::<ChromeIpcAction>(json) {
                        Ok(action) => {
                            tracing::debug!(?action, "Chrome UI action");
                            (self.action_sink)(action.into());
                        }
                        Err(e) => tracing::warn!(error = %e, "Invalid chrome IPC JSON"),
                    }
                    return 1;
                }
            }
            0
        }
    }
}

wrap_drag_handler! {
    struct ChromeDragHandler {
        window: Window,
    }

    impl DragHandler {
        fn on_draggable_regions_changed(
            &self,
            _browser: Option<&mut Browser>,
            _frame: Option<&mut Frame>,
            regions: Option<&[DraggableRegion]>,
        ) {
            self.window.set_draggable_regions(regions);
        }
    }
}

wrap_client! {
    struct ChromeClient {
        life_span: LifeSpanHandler,
        load: LoadHandler,
        display: DisplayHandler,
        drag: DragHandler,
    }

    impl Client {
        fn life_span_handler(&self) -> Option<LifeSpanHandler> {
            Some(self.life_span.clone())
        }

        fn load_handler(&self) -> Option<LoadHandler> {
            Some(self.load.clone())
        }

        fn display_handler(&self) -> Option<DisplayHandler> {
            Some(self.display.clone())
        }

        fn drag_handler(&self) -> Option<DragHandler> {
            Some(self.drag.clone())
        }
    }
}

wrap_browser_view_delegate! {
    struct ChromeBrowserViewDelegate {}

    impl ViewDelegate {
        fn preferred_size(&self, _view: Option<&mut View>) -> Size {
            Size {
                width: 1280,
                height: CHROME_HEIGHT,
            }
        }
    }

    impl BrowserViewDelegate {
        fn browser_runtime_style(&self) -> RuntimeStyle {
            RuntimeStyle::ALLOY
        }
    }
}

/// CEF Views chrome host for a single browser window.
pub struct WindowShell {
    inner: Arc<Mutex<ChromeInner>>,
    _chrome_view: BrowserView,
    content_panel: Panel,
}

impl WindowShell {
    /// Builds the chrome `BrowserView` (`kestrel://chrome`) + content `Panel` inside `window`.
    pub fn build(window_id: WindowId, window: &Window, action_sink: ActionSink) -> Option<Self> {
        let root_settings = BoxLayoutSettings {
            size: std::mem::size_of::<cef::sys::_cef_box_layout_settings_t>(),
            horizontal: 0,
            cross_axis_alignment: AxisAlignment::STRETCH,
            ..unsafe { std::mem::zeroed() }
        };
        let root_layout = window.set_to_box_layout(Some(&root_settings))?;

        let inner = Arc::new(Mutex::new(ChromeInner::default()));
        let mut client = ChromeClient::new(
            ChromeLifeSpanHandler::new(Arc::clone(&inner)),
            ChromeLoadHandler::new(Arc::clone(&inner)),
            ChromeDisplayHandler::new(action_sink),
            ChromeDragHandler::new(window.clone()),
        );
        let os_name = if cfg!(target_os = "macos") {
            "macos"
        } else if cfg!(target_os = "windows") {
            "windows"
        } else {
            "linux"
        };
        let chrome_url =
            CefString::from(format!("kestrel://chrome?win={}&os={os_name}", window_id.0).as_str());
        let settings = BrowserSettings::default();
        let mut bv_del = ChromeBrowserViewDelegate::new();
        let chrome_view = browser_view_create(
            Some(&mut client),
            Some(&chrome_url),
            Some(&settings),
            None,
            None,
            Some(&mut bv_del),
        )?;

        let mut chrome_v = View::from(&chrome_view);
        window.add_child_view(Some(&mut chrome_v));

        let content_panel = panel_create(None)?;
        let _ = content_panel.set_to_fill_layout();
        let mut content_v = View::from(&content_panel);
        window.add_child_view(Some(&mut content_v));
        root_layout.set_flex_for_view(Some(&mut content_v), 1);

        Some(Self {
            inner,
            _chrome_view: chrome_view,
            content_panel,
        })
    }

    /// Returns the content panel that hosts web `BrowserView`s.
    pub fn content_panel(&self) -> &Panel {
        &self.content_panel
    }

    /// Adds a tab entry to the chrome tab strip.
    pub fn add_tab_button(&mut self, tab_id: TabId, title: &str) {
        if let Ok(mut guard) = self.inner.lock() {
            if !guard.tabs.iter().any(|(id, _)| *id == tab_id) {
                guard.tabs.push((tab_id, title.to_string()));
                guard.push_js();
            }
        }
    }

    /// Updates a tab's title in the chrome tab strip.
    pub fn update_tab_title(&self, tab_id: TabId, title: &str) {
        if let Ok(mut guard) = self.inner.lock() {
            if let Some((_, t)) = guard.tabs.iter_mut().find(|(id, _)| *id == tab_id) {
                *t = title.to_string();
                guard.push_js();
            }
        }
    }

    /// Removes a tab from the chrome tab strip.
    pub fn remove_tab_button(&mut self, tab_id: TabId) {
        if let Ok(mut guard) = self.inner.lock() {
            guard.tabs.retain(|(id, _)| *id != tab_id);
            guard.push_js();
        }
    }

    /// Updates the active tab, omnibox URL, and back/forward buttons.
    pub fn set_active_tab_ui(
        &self,
        active_tab: TabId,
        url: &str,
        can_go_back: bool,
        can_go_forward: bool,
    ) {
        if let Ok(mut guard) = self.inner.lock() {
            guard.active_tab = Some(active_tab);
            guard.url = url.to_string();
            guard.can_go_back = can_go_back;
            guard.can_go_forward = can_go_forward;
            guard.push_js();
        }
    }

    /// Toggles Light/Dark chrome theme.
    pub fn toggle_theme(&mut self) {
        if let Ok(mut guard) = self.inner.lock() {
            guard.dark = !guard.dark;
            guard.push_js();
        }
    }

    /// Sets whether this window is an Incognito window.
    pub fn set_incognito(&self, incognito: bool) {
        if let Ok(mut guard) = self.inner.lock() {
            guard.incognito = incognito;
            guard.push_js();
        }
    }

    /// Returns whether dark appearance (explicit or incognito) is active.
    pub fn is_dark(&self) -> bool {
        self.inner
            .lock()
            .map(|g| g.dark || g.incognito)
            .unwrap_or(false)
    }

    /// Updates the available profiles list and active profile in the chrome dropdown.
    pub fn set_profiles(&self, active: ProfileId, profiles: Vec<(ProfileId, String)>) {
        if let Ok(mut guard) = self.inner.lock() {
            guard.active_profile = Some(active.0.to_string());
            guard.profiles = profiles
                .into_iter()
                .map(|(id, name)| (id.0.to_string(), name))
                .collect();
            guard.push_js();
        }
    }
}

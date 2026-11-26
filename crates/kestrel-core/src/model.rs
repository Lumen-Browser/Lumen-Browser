//! Domain model types for profiles, windows, tabs, and navigation state.

use serde::{Deserialize, Serialize};
use url::Url;
use uuid::Uuid;

/// Unique identifier for a browser profile.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Serialize, Deserialize)]
pub struct ProfileId(pub Uuid);

impl ProfileId {
    /// Generates a new random profile identifier.
    pub fn new() -> Self {
        Self(Uuid::new_v4())
    }
}

impl Default for ProfileId {
    fn default() -> Self {
        Self::new()
    }
}

/// Unique identifier for a browser window.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Serialize, Deserialize)]
pub struct WindowId(pub u64);

/// Unique identifier for a browser tab.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Serialize, Deserialize)]
pub struct TabId(pub u64);

/// Unique identifier for a tab group.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Serialize, Deserialize)]
pub struct TabGroupId(pub u64);

/// Reference to a cached or remote favicon.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct FaviconRef {
    /// URL of the favicon resource.
    pub url: String,
}

/// Profile storage mode.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum ProfileKind {
    /// Normal on-disk profile.
    Persistent,
    /// In-memory private browsing profile.
    Incognito,
    /// Ephemeral guest profile.
    Guest,
}

/// A browser profile owning windows and storage isolation.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct Profile {
    /// Profile identifier.
    pub id: ProfileId,
    /// Display name.
    pub name: String,
    /// Storage mode.
    pub kind: ProfileKind,
}

/// Renderer termination reason when a tab crashes.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum TerminationStatus {
    /// Abnormal exit.
    Abnormal,
    /// Process was killed.
    WasKilled,
    /// Out of memory.
    OutOfMemory,
    /// Other/unknown termination.
    Other,
}

/// Loading lifecycle state of a tab.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub enum LoadState {
    /// No active navigation.
    Idle,
    /// Navigation in progress (`0.0..=1.0`).
    Loading {
        /// Estimated progress fraction.
        progress: f64,
    },
    /// Navigation failed with an error.
    Failed {
        /// Chromium/CEF error code.
        error_code: i32,
        /// Human-readable error text.
        error_text: String,
    },
    /// Renderer process terminated unexpectedly.
    Crashed {
        /// Termination status.
        status: TerminationStatus,
    },
}

/// Security indicator state for the active document.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum SecurityState {
    /// Valid HTTPS.
    Secure,
    /// Plain HTTP or mixed/insecure context.
    Insecure,
    /// TLS certificate error.
    CertError,
    /// Flagged by Safe Browsing.
    Dangerous,
    /// Built-in `kestrel://` internal page.
    Internal,
}

/// CEF-compatible zoom level (`0.0` = 100%).
#[derive(Debug, Clone, Copy, PartialEq, Serialize, Deserialize)]
pub struct ZoomLevel(pub f64);

impl Default for ZoomLevel {
    fn default() -> Self {
        Self(0.0)
    }
}

impl ZoomLevel {
    /// Step size per zoom-in/out action.
    pub const STEP: f64 = 0.5;
    /// Minimum zoom level.
    pub const MIN: f64 = -3.0;
    /// Maximum zoom level.
    pub const MAX: f64 = 5.0;

    /// Returns a zoomed-in level clamped to `MAX`.
    pub fn zoom_in(self) -> Self {
        Self((self.0 + Self::STEP).min(Self::MAX))
    }

    /// Returns a zoomed-out level clamped to `MIN`.
    pub fn zoom_out(self) -> Self {
        Self((self.0 - Self::STEP).max(Self::MIN))
    }
}

/// Options for find-in-page queries.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct FindOpts {
    /// Search forward (`true`) or backward (`false`).
    pub forward: bool,
    /// Case-sensitive match.
    pub match_case: bool,
    /// Advance to next match (`true`) or start a new search (`false`).
    pub find_next: bool,
}

impl Default for FindOpts {
    fn default() -> Self {
        Self {
            forward: true,
            match_case: false,
            find_next: false,
        }
    }
}

/// A named, colored, collapsible group of tabs.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct TabGroup {
    /// Group identifier.
    pub id: TabGroupId,
    /// Group title.
    pub title: String,
    /// Color token or hex string.
    pub color: String,
    /// Whether the group is collapsed in the tab strip.
    pub collapsed: bool,
}

/// Full reactive state of a single browser tab.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct TabState {
    /// Tab identifier.
    pub id: TabId,
    /// Owning window.
    pub window_id: WindowId,
    /// Current URL.
    pub url: Url,
    /// Page title.
    pub title: String,
    /// Optional favicon reference.
    pub favicon: Option<FaviconRef>,
    /// Loading state.
    pub loading: LoadState,
    /// Whether Back navigation is available.
    pub can_go_back: bool,
    /// Whether Forward navigation is available.
    pub can_go_forward: bool,
    /// Whether audio is currently playing.
    pub audible: bool,
    /// Whether tab audio is muted.
    pub muted: bool,
    /// Whether tab is pinned.
    pub pinned: bool,
    /// Optional tab group membership.
    pub group: Option<TabGroupId>,
    /// Security indicator state.
    pub security: SecurityState,
    /// Whether the underlying engine view is discarded/sleeping.
    pub discarded: bool,
    /// Current zoom level.
    pub zoom: ZoomLevel,
    /// Whether HTML fullscreen is active.
    pub fullscreen: bool,
}

impl TabState {
    /// Creates a new tab state initialized at `url`.
    pub fn new(id: TabId, window_id: WindowId, url: Url) -> Self {
        let security = match url.scheme() {
            "https" => SecurityState::Secure,
            "kestrel" => SecurityState::Internal,
            _ => SecurityState::Insecure,
        };
        Self {
            id,
            window_id,
            title: url.as_str().to_string(),
            url,
            favicon: None,
            loading: LoadState::Idle,
            can_go_back: false,
            can_go_forward: false,
            audible: false,
            muted: false,
            pinned: false,
            group: None,
            security,
            discarded: false,
            zoom: ZoomLevel::default(),
            fullscreen: false,
        }
    }
}

/// State of a top-level browser window.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct WindowState {
    /// Window identifier.
    pub id: WindowId,
    /// Owning profile.
    pub profile_id: ProfileId,
    /// Ordered list of tabs in this window.
    pub tabs: Vec<TabId>,
    /// Currently active tab in this window.
    pub active_tab: Option<TabId>,
    /// Whether the window is in fullscreen mode.
    pub fullscreen: bool,
}

/// Record of a recently closed tab for "Reopen closed tab".
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct ClosedTabRecord {
    /// Last URL of the closed tab.
    pub url: Url,
    /// Last title of the closed tab.
    pub title: String,
    /// Window it belonged to.
    pub window_id: WindowId,
    /// Original index in the tab strip.
    pub index: usize,
}

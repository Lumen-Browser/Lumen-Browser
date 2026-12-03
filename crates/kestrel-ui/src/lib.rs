//! Shell UI abstractions, themes, and action intents for Kestrel Browser.
#![forbid(unsafe_code)]
#![warn(missing_docs)]

use kestrel_core::{ProfileId, TabId, WindowId};
use serde::{Deserialize, Serialize};

/// Supported shell UI color themes.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
pub enum ThemeMode {
    /// Light appearance.
    Light,
    /// Dark appearance.
    #[default]
    Dark,
    /// Follow OS preference.
    System,
}

impl ThemeMode {
    /// Cycles between Light and Dark theme modes.
    pub fn toggle(self) -> Self {
        match self {
            Self::Light => Self::Dark,
            Self::Dark | Self::System => Self::Light,
        }
    }
}

/// ARGB color palette for the CEF Views shell chrome.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct ThemePalette {
    /// Window / tab strip background (ARGB).
    pub chrome_bg: u32,
    /// Toolbar background (ARGB).
    pub toolbar_bg: u32,
    /// Text and icon foreground (ARGB).
    pub text_fg: u32,
    /// Omnibox background (ARGB).
    pub omnibox_bg: u32,
    /// Active tab background (ARGB).
    pub active_tab_bg: u32,
}

impl ThemePalette {
    /// Returns the palette for the given [`ThemeMode`].
    pub fn for_mode(mode: ThemeMode) -> Self {
        match mode {
            ThemeMode::Light => Self {
                chrome_bg: 0xFF_E6E8EC,
                toolbar_bg: 0xFF_F6F7F9,
                text_fg: 0xFF_1A1D24,
                omnibox_bg: 0xFF_FFFFFF,
                active_tab_bg: 0xFF_FFFFFF,
            },
            ThemeMode::Dark | ThemeMode::System => Self {
                chrome_bg: 0xFF_12141A,
                toolbar_bg: 0xFF_1B1E26,
                text_fg: 0xFF_E6E8EC,
                omnibox_bg: 0xFF_0F1115,
                active_tab_bg: 0xFF_262B36,
            },
        }
    }
}

/// Visual sync status indicator shown in the browser toolbar/profile menu.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
pub enum SyncBadgeState {
    /// Not linked to a self-hosted sync server.
    #[default]
    Disconnected,
    /// Linked and up to date.
    Synced,
    /// Actively pushing or pulling changes.
    Syncing,
    /// Server unreachable or error; retrying in background.
    Offline,
}

impl SyncBadgeState {
    /// Returns a human-readable tooltip label for the toolbar badge.
    #[must_use]
    pub const fn label(self) -> &'static str {
        match self {
            Self::Disconnected => "Sync not configured",
            Self::Synced => "Synced",
            Self::Syncing => "Syncing...",
            Self::Offline => "Sync offline (retrying)",
        }
    }
}

/// High-level user interactions emitted by the shell chrome UI.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum ShellAction {
    /// Navigate back in the active tab.
    Back(WindowId),
    /// Navigate forward in the active tab.
    Forward(WindowId),
    /// Reload the active tab.
    Reload(WindowId),
    /// Navigate the active tab to `kestrel://newtab`.
    Home(WindowId),
    /// Submit omnibox input text in `window`.
    OmniboxSubmit {
        /// Target window.
        window: WindowId,
        /// Raw omnibox text.
        input: String,
    },
    /// Open a new tab in `window`.
    NewTab(WindowId),
    /// Activate a specific tab.
    ActivateTab(TabId),
    /// Close a specific tab.
    CloseTab(TabId),
    /// Toggle Light/Dark theme.
    ToggleTheme(WindowId),
    /// Open a new Incognito window.
    NewIncognitoWindow,
    /// Switch active window to another profile (opens a window in that profile).
    SwitchProfile(ProfileId),
    /// Create a new persistent profile with `name`.
    CreateProfile(String),
    /// Open an internal `kestrel://<page>` tab in `window`.
    OpenInternalPage {
        /// Target window.
        window: WindowId,
        /// Internal page host (e.g. `settings`, `history`, `bookmarks`, `downloads`).
        page: String,
    },
    /// Show the native profile & app menu anchored at `(x, y)` in `window`.
    OpenProfileMenu {
        /// Target window.
        window: WindowId,
        /// X offset in client coordinates.
        x: i32,
        /// Y offset in client coordinates.
        y: i32,
    },
    /// Show the Site Info / SSL popover anchored at `(x, y)` in `window`.
    OpenSiteInfo {
        /// Target window.
        window: WindowId,
        /// X offset in client coordinates.
        x: i32,
        /// Y offset in client coordinates.
        y: i32,
    },
    /// Minimize the given browser window.
    MinimizeWindow(WindowId),
    /// Toggle maximize/restore on the given browser window.
    MaximizeWindow(WindowId),
    /// Close the given browser window.
    CloseWindow(WindowId),
    /// Open Chrome DevTools for the active tab in `window`.
    OpenDevTools(WindowId),
    /// Open a new normal browser window.
    NewWindow,
    /// Hard-reload the active tab in `window` (bypassing cache).
    ForceReload(WindowId),
    /// Zoom in the active tab in `window`.
    ZoomIn(WindowId),
    /// Zoom out the active tab in `window`.
    ZoomOut(WindowId),
    /// Reset zoom to 100% in the active tab in `window`.
    ZoomReset(WindowId),
    /// Focus the omnibox / address bar in `window`.
    FocusOmnibox(WindowId),
    /// Trigger find-in-page in `window`.
    Find(WindowId),
    /// Close the active tab in `window`.
    CloseCurrentTab(WindowId),
    /// Privileged IPC message from an internal `kestrel://` page.
    PageIpc {
        /// Source tab.
        tab_id: TabId,
        /// Method name.
        method: String,
        /// JSON parameters.
        params: serde_json::Value,
    },
    /// Persist a per-origin site permission decision (`allow`, `block`, or `ask`).
    SetSitePermission {
        /// Canonical origin string.
        origin: String,
        /// Permission key (`camera`, `microphone`, `geolocation`, `notifications`, `clipboard`, `midi`).
        permission: String,
        /// Decision (`allow`, `block`, or `ask`).
        decision: String,
    },
    /// Save an encrypted login for `origin`.
    SaveLogin {
        /// Canonical origin string.
        origin: String,
        /// Username or email.
        username: String,
        /// Plaintext password to encrypt and store.
        password: String,
    },
    /// Add `origin` to the never-save password blocklist.
    BlocklistLogin {
        /// Canonical origin string.
        origin: String,
    },
    /// Trigger an immediate background cloud sync cycle.
    TriggerSync,
    /// Open `kestrel://settings` focused on the Cloud Sync section.
    OpenSyncSettings(WindowId),
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn theme_toggle_switches_between_light_and_dark() {
        assert_eq!(ThemeMode::Dark.toggle(), ThemeMode::Light);
        assert_eq!(ThemeMode::Light.toggle(), ThemeMode::Dark);
    }
}

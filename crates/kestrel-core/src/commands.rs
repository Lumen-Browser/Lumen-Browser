//! Commands (intents) and Events (engine/store facts) for Kestrel Browser.

use crate::model::{
    FaviconRef, FindOpts, LoadState, ProfileId, SecurityState, TabGroupId, TabId,
    TerminationStatus, WindowId, ZoomLevel,
};
use serde::{Deserialize, Serialize};
use url::Url;

/// User or UI intents dispatched to [`crate::store::BrowserStore`].
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub enum Command {
    /// Open a new browser window for `profile` with an optional initial URL.
    NewWindow {
        /// Target profile.
        profile: ProfileId,
        /// Optional initial URL.
        url: Option<Url>,
    },
    /// Close a browser window and all of its tabs.
    CloseWindow(WindowId),
    /// Open a new tab in `window`.
    NewTab {
        /// Target window.
        window: WindowId,
        /// Optional URL (defaults to `about:blank` / new-tab).
        url: Option<Url>,
        /// Whether to activate the new tab immediately.
        foreground: bool,
    },
    /// Close an existing tab.
    CloseTab(TabId),
    /// Activate (focus) a tab within its window.
    ActivateTab(TabId),
    /// Reorder a tab within its current window.
    ReorderTab {
        /// Tab to move.
        tab: TabId,
        /// Target index.
        to_index: usize,
    },
    /// Move a tab to another window at `index`.
    MoveTab {
        /// Tab to move.
        tab: TabId,
        /// Destination window.
        to_window: WindowId,
        /// Target index in destination window.
        index: usize,
    },
    /// Duplicate an existing tab.
    DuplicateTab(TabId),
    /// Pin or unpin a tab.
    PinTab {
        /// Target tab.
        tab: TabId,
        /// New pinned state.
        pinned: bool,
    },
    /// Mute or unmute a tab.
    MuteTab {
        /// Target tab.
        tab: TabId,
        /// New muted state.
        muted: bool,
    },
    /// Assign or clear a tab's group.
    GroupTab {
        /// Target tab.
        tab: TabId,
        /// Group ID, or `None` to ungroup.
        group: Option<TabGroupId>,
    },
    /// Reopen the most recently closed tab.
    ReopenClosedTab,
    /// Navigate a tab to a URL.
    Navigate {
        /// Target tab.
        tab: TabId,
        /// Destination URL.
        url: Url,
    },
    /// Navigate back in history.
    Back(TabId),
    /// Navigate forward in history.
    Forward(TabId),
    /// Reload the tab (`hard` bypasses cache).
    Reload {
        /// Target tab.
        tab: TabId,
        /// Bypass cache when `true`.
        hard: bool,
    },
    /// Stop loading the tab.
    Stop(TabId),
    /// Find text in page.
    Find {
        /// Target tab.
        tab: TabId,
        /// Search query.
        query: String,
        /// Search options.
        opts: FindOpts,
    },
    /// Stop finding in page.
    StopFinding {
        /// Target tab.
        tab: TabId,
        /// Clear selection highlight.
        clear_selection: bool,
    },
    /// Set zoom level for a tab.
    SetZoom {
        /// Target tab.
        tab: TabId,
        /// Desired zoom level.
        level: ZoomLevel,
    },
    /// Discard (sleep) a background tab to save memory.
    DiscardTab(TabId),
    /// Restore a discarded tab.
    RestoreTab(TabId),
}

/// Partial update to a [`crate::model::TabState`].
#[derive(Debug, Clone, Default, PartialEq, Serialize, Deserialize)]
pub struct TabDelta {
    /// Updated URL.
    pub url: Option<Url>,
    /// Updated title.
    pub title: Option<String>,
    /// Updated favicon (`Some(None)` clears it).
    pub favicon: Option<Option<FaviconRef>>,
    /// Updated load state.
    pub loading: Option<LoadState>,
    /// Updated back capability.
    pub can_go_back: Option<bool>,
    /// Updated forward capability.
    pub can_go_forward: Option<bool>,
    /// Updated audible state.
    pub audible: Option<bool>,
    /// Updated muted state.
    pub muted: Option<bool>,
    /// Updated pinned state.
    pub pinned: Option<bool>,
    /// Updated group membership.
    pub group: Option<Option<TabGroupId>>,
    /// Updated security state.
    pub security: Option<SecurityState>,
    /// Updated zoom level.
    pub zoom: Option<ZoomLevel>,
    /// Updated fullscreen state.
    pub fullscreen: Option<bool>,
}

/// Facts emitted by the engine glue or [`crate::store::BrowserStore`].
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub enum Event {
    /// A window was created.
    WindowCreated(WindowId),
    /// A window was closed.
    WindowClosed(WindowId),
    /// A tab was created.
    TabCreated(TabId),
    /// A tab's state changed.
    TabUpdated(TabId, TabDelta),
    /// A tab was closed.
    TabClosed(TabId),
    /// The active tab in a window changed.
    TabActivated {
        /// Window ID.
        window: WindowId,
        /// Newly active tab.
        tab: TabId,
    },
    /// A tab was moved within or across windows.
    TabMoved {
        /// Moved tab.
        tab: TabId,
        /// Destination window.
        window: WindowId,
        /// New index.
        index: usize,
    },
    /// Find-in-page match update.
    FindResult {
        /// Target tab.
        tab: TabId,
        /// Total matches found.
        count: i32,
        /// Active 1-based match ordinal.
        active_ordinal: i32,
        /// Whether this is the final update for the query.
        final_update: bool,
    },
    /// A popup was blocked by policy.
    PopupBlocked {
        /// Source tab.
        source_tab: TabId,
        /// Blocked popup URL.
        target_url: String,
    },
    /// A tab's renderer process crashed.
    RendererCrashed {
        /// Affected tab.
        tab: TabId,
        /// Termination status.
        status: TerminationStatus,
    },
    /// HTML fullscreen state changed.
    FullscreenChanged {
        /// Affected tab.
        tab: TabId,
        /// Whether fullscreen is active.
        fullscreen: bool,
    },
}

/// Policy decision for `window.open` / popup requests.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum PopupDecision {
    /// Allow the popup.
    Allow,
    /// Block the popup.
    Block,
}

/// Evaluates whether a popup should be allowed under the user-gesture rule.
pub fn evaluate_popup(user_gesture: bool, block_popups: bool) -> PopupDecision {
    if !block_popups || user_gesture {
        PopupDecision::Allow
    } else {
        PopupDecision::Block
    }
}

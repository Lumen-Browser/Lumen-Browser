//! Reactive browser state store and command/event reducers.

use crate::commands::{Command, Event, TabDelta};
use crate::engine::BrowserEngine;
use crate::model::{
    ClosedTabRecord, LoadState, Profile, ProfileId, ProfileKind, SecurityState, TabGroup,
    TabGroupId, TabId, TabState, WindowId, WindowState,
};
use std::collections::HashMap;
use url::Url;

/// Errors returned by [`BrowserStore::dispatch`].
#[derive(Debug, thiserror::Error)]
pub enum StoreError {
    /// Referenced profile does not exist.
    #[error("unknown profile: {0:?}")]
    UnknownProfile(ProfileId),
    /// Referenced window does not exist.
    #[error("unknown window: {0:?}")]
    UnknownWindow(WindowId),
    /// Referenced tab does not exist.
    #[error("unknown tab: {0:?}")]
    UnknownTab(TabId),
    /// No recently closed tab is available.
    #[error("no recently closed tab to reopen")]
    NothingToReopen,
    /// Engine operation failed.
    #[error("engine error: {0}")]
    Engine(String),
}

const MAX_RECENTLY_CLOSED: usize = 25;

fn default_new_tab_url() -> Url {
    Url::parse("about:blank").unwrap_or_else(|_| {
        // `about:blank` is a valid static URL; fallback unreachable.
        unreachable!("static URL must parse")
    })
}

/// Central state store owning profiles, windows, tabs, and engine dispatch.
pub struct BrowserStore<E: BrowserEngine> {
    engine: E,
    profiles: HashMap<ProfileId, Profile>,
    windows: HashMap<WindowId, WindowState>,
    tabs: HashMap<TabId, TabState>,
    tab_groups: HashMap<TabGroupId, TabGroup>,
    recently_closed: Vec<ClosedTabRecord>,
    next_window_id: u64,
    next_tab_id: u64,
    next_group_id: u64,
    /// Whether unrequested popups (without user gesture) are blocked.
    pub block_popups: bool,
}

impl<E: BrowserEngine> BrowserStore<E> {
    /// Creates a new [`BrowserStore`] with a default persistent profile.
    pub fn new(engine: E) -> (Self, ProfileId) {
        let default_profile = Profile {
            id: ProfileId::new(),
            name: "Default".to_string(),
            kind: ProfileKind::Persistent,
        };
        let profile_id = default_profile.id;
        let mut profiles = HashMap::new();
        profiles.insert(profile_id, default_profile);

        let store = Self {
            engine,
            profiles,
            windows: HashMap::new(),
            tabs: HashMap::new(),
            tab_groups: HashMap::new(),
            recently_closed: Vec::new(),
            next_window_id: 1,
            next_tab_id: 1,
            next_group_id: 1,
            block_popups: true,
        };
        (store, profile_id)
    }

    /// Returns a reference to the underlying engine.
    pub fn engine(&self) -> &E {
        &self.engine
    }

    /// Registers an additional profile (e.g., Incognito or named profile).
    pub fn add_profile(&mut self, name: impl Into<String>, kind: ProfileKind) -> ProfileId {
        let id = ProfileId::new();
        self.profiles.insert(
            id,
            Profile {
                id,
                name: name.into(),
                kind,
            },
        );
        id
    }

    /// Creates a new tab group.
    pub fn create_tab_group(
        &mut self,
        title: impl Into<String>,
        color: impl Into<String>,
    ) -> TabGroupId {
        let id = TabGroupId(self.next_group_id);
        self.next_group_id += 1;
        self.tab_groups.insert(
            id,
            TabGroup {
                id,
                title: title.into(),
                color: color.into(),
                collapsed: false,
            },
        );
        id
    }

    /// Returns a window by ID.
    pub fn window(&self, id: WindowId) -> Option<&WindowState> {
        self.windows.get(&id)
    }

    /// Returns a tab by ID.
    pub fn tab(&self, id: TabId) -> Option<&TabState> {
        self.tabs.get(&id)
    }

    /// Returns all active windows.
    pub fn windows(&self) -> &HashMap<WindowId, WindowState> {
        &self.windows
    }

    /// Returns all active tabs.
    pub fn tabs(&self) -> &HashMap<TabId, TabState> {
        &self.tabs
    }

    /// Returns a tab group by ID.
    pub fn tab_group(&self, id: TabGroupId) -> Option<&TabGroup> {
        self.tab_groups.get(&id)
    }

    /// Returns the recently closed tab stack.
    pub fn recently_closed(&self) -> &[ClosedTabRecord] {
        &self.recently_closed
    }

    fn alloc_window_id(&mut self) -> WindowId {
        let id = WindowId(self.next_window_id);
        self.next_window_id += 1;
        id
    }

    fn alloc_tab_id(&mut self) -> TabId {
        let id = TabId(self.next_tab_id);
        self.next_tab_id += 1;
        id
    }

    /// Dispatches a [`Command`], updates state, calls the [`BrowserEngine`], and returns emitted [`Event`]s.
    pub fn dispatch(&mut self, cmd: Command) -> Result<Vec<Event>, StoreError> {
        match cmd {
            Command::NewWindow { profile, url } => self.handle_new_window(profile, url),
            Command::CloseWindow(window_id) => self.handle_close_window(window_id),
            Command::NewTab {
                window,
                url,
                foreground,
            } => self.handle_new_tab(window, url, foreground),
            Command::CloseTab(tab_id) => self.handle_close_tab(tab_id),
            Command::ActivateTab(tab_id) => self.handle_activate_tab(tab_id),
            Command::ReorderTab { tab, to_index } => self.handle_reorder_tab(tab, to_index),
            Command::MoveTab {
                tab,
                to_window,
                index,
            } => self.handle_move_tab(tab, to_window, index),
            Command::DuplicateTab(tab_id) => {
                let tab = self
                    .tabs
                    .get(&tab_id)
                    .ok_or(StoreError::UnknownTab(tab_id))?
                    .clone();
                self.handle_new_tab(tab.window_id, Some(tab.url), true)
            }
            Command::PinTab { tab, pinned } => {
                let t = self.tabs.get_mut(&tab).ok_or(StoreError::UnknownTab(tab))?;
                t.pinned = pinned;
                Ok(vec![Event::TabUpdated(
                    tab,
                    TabDelta {
                        pinned: Some(pinned),
                        ..Default::default()
                    },
                )])
            }
            Command::MuteTab { tab, muted } => {
                if !self.tabs.contains_key(&tab) {
                    return Err(StoreError::UnknownTab(tab));
                }
                self.engine
                    .set_audio_muted(tab, muted)
                    .map_err(|e| StoreError::Engine(e.to_string()))?;
                if let Some(t) = self.tabs.get_mut(&tab) {
                    t.muted = muted;
                }
                Ok(vec![Event::TabUpdated(
                    tab,
                    TabDelta {
                        muted: Some(muted),
                        ..Default::default()
                    },
                )])
            }
            Command::GroupTab { tab, group } => {
                let t = self.tabs.get_mut(&tab).ok_or(StoreError::UnknownTab(tab))?;
                t.group = group;
                Ok(vec![Event::TabUpdated(
                    tab,
                    TabDelta {
                        group: Some(group),
                        ..Default::default()
                    },
                )])
            }
            Command::ReopenClosedTab => self.handle_reopen_closed_tab(),
            Command::Navigate { tab, url } => {
                if !self.tabs.contains_key(&tab) {
                    return Err(StoreError::UnknownTab(tab));
                }
                self.engine
                    .navigate(tab, &url)
                    .map_err(|e| StoreError::Engine(e.to_string()))?;
                let security = match url.scheme() {
                    "https" => SecurityState::Secure,
                    "kestrel" => SecurityState::Internal,
                    _ => SecurityState::Insecure,
                };
                if let Some(t) = self.tabs.get_mut(&tab) {
                    t.url = url.clone();
                    t.security = security;
                }
                Ok(vec![Event::TabUpdated(
                    tab,
                    TabDelta {
                        url: Some(url),
                        security: Some(security),
                        ..Default::default()
                    },
                )])
            }
            Command::Back(tab) => {
                if !self.tabs.contains_key(&tab) {
                    return Err(StoreError::UnknownTab(tab));
                }
                self.engine
                    .go_back(tab)
                    .map_err(|e| StoreError::Engine(e.to_string()))?;
                Ok(Vec::new())
            }
            Command::Forward(tab) => {
                if !self.tabs.contains_key(&tab) {
                    return Err(StoreError::UnknownTab(tab));
                }
                self.engine
                    .go_forward(tab)
                    .map_err(|e| StoreError::Engine(e.to_string()))?;
                Ok(Vec::new())
            }
            Command::Reload { tab, hard } => {
                if !self.tabs.contains_key(&tab) {
                    return Err(StoreError::UnknownTab(tab));
                }
                self.engine
                    .reload(tab, hard)
                    .map_err(|e| StoreError::Engine(e.to_string()))?;
                Ok(Vec::new())
            }
            Command::Stop(tab) => {
                if !self.tabs.contains_key(&tab) {
                    return Err(StoreError::UnknownTab(tab));
                }
                self.engine
                    .stop_load(tab)
                    .map_err(|e| StoreError::Engine(e.to_string()))?;
                Ok(Vec::new())
            }
            Command::Find { tab, query, opts } => {
                if !self.tabs.contains_key(&tab) {
                    return Err(StoreError::UnknownTab(tab));
                }
                self.engine
                    .find(tab, &query, opts)
                    .map_err(|e| StoreError::Engine(e.to_string()))?;
                Ok(Vec::new())
            }
            Command::StopFinding {
                tab,
                clear_selection,
            } => {
                if !self.tabs.contains_key(&tab) {
                    return Err(StoreError::UnknownTab(tab));
                }
                self.engine
                    .stop_finding(tab, clear_selection)
                    .map_err(|e| StoreError::Engine(e.to_string()))?;
                Ok(Vec::new())
            }
            Command::SetZoom { tab, level } => {
                if !self.tabs.contains_key(&tab) {
                    return Err(StoreError::UnknownTab(tab));
                }
                self.engine
                    .set_zoom(tab, level)
                    .map_err(|e| StoreError::Engine(e.to_string()))?;
                if let Some(t) = self.tabs.get_mut(&tab) {
                    t.zoom = level;
                }
                Ok(vec![Event::TabUpdated(
                    tab,
                    TabDelta {
                        zoom: Some(level),
                        ..Default::default()
                    },
                )])
            }
            Command::DiscardTab(tab) => self.handle_discard_tab(tab),
            Command::RestoreTab(tab) => self.handle_restore_tab(tab),
        }
    }

    /// Applies an [`Event`] coming from the Chromium engine glue into the store.
    pub fn apply_engine_event(&mut self, event: &Event) {
        match event {
            Event::TabUpdated(tab_id, delta) => {
                if let Some(tab) = self.tabs.get_mut(tab_id) {
                    if let Some(url) = &delta.url {
                        tab.url = url.clone();
                    }
                    if let Some(title) = &delta.title {
                        tab.title = title.clone();
                    }
                    if let Some(favicon) = &delta.favicon {
                        tab.favicon = favicon.clone();
                    }
                    if let Some(loading) = &delta.loading {
                        tab.loading = loading.clone();
                    }
                    if let Some(v) = delta.can_go_back {
                        tab.can_go_back = v;
                    }
                    if let Some(v) = delta.can_go_forward {
                        tab.can_go_forward = v;
                    }
                    if let Some(v) = delta.audible {
                        tab.audible = v;
                    }
                    if let Some(v) = delta.muted {
                        tab.muted = v;
                    }
                    if let Some(v) = delta.pinned {
                        tab.pinned = v;
                    }
                    if let Some(v) = delta.group {
                        tab.group = v;
                    }
                    if let Some(v) = delta.security {
                        tab.security = v;
                    }
                    if let Some(v) = delta.zoom {
                        tab.zoom = v;
                    }
                    if let Some(v) = delta.fullscreen {
                        tab.fullscreen = v;
                    }
                }
            }
            Event::RendererCrashed { tab, status } => {
                if let Some(t) = self.tabs.get_mut(tab) {
                    t.loading = LoadState::Crashed { status: *status };
                }
            }
            Event::FullscreenChanged { tab, fullscreen } => {
                if let Some(t) = self.tabs.get_mut(tab) {
                    t.fullscreen = *fullscreen;
                    if let Some(win) = self.windows.get_mut(&t.window_id) {
                        win.fullscreen = *fullscreen;
                    }
                }
            }
            _ => {}
        }
    }

    fn handle_new_window(
        &mut self,
        profile: ProfileId,
        url: Option<Url>,
    ) -> Result<Vec<Event>, StoreError> {
        if !self.profiles.contains_key(&profile) {
            return Err(StoreError::UnknownProfile(profile));
        }
        let window_id = self.alloc_window_id();
        self.engine
            .create_window(window_id, profile)
            .map_err(|e| StoreError::Engine(e.to_string()))?;

        self.windows.insert(
            window_id,
            WindowState {
                id: window_id,
                profile_id: profile,
                tabs: Vec::new(),
                active_tab: None,
                fullscreen: false,
            },
        );

        let mut events = vec![Event::WindowCreated(window_id)];
        let mut tab_events = self.handle_new_tab(window_id, url, true)?;
        events.append(&mut tab_events);
        Ok(events)
    }

    fn handle_close_window(&mut self, window_id: WindowId) -> Result<Vec<Event>, StoreError> {
        let win = self
            .windows
            .remove(&window_id)
            .ok_or(StoreError::UnknownWindow(window_id))?;

        let mut events = Vec::new();
        for tab_id in win.tabs {
            self.engine
                .close_tab(tab_id)
                .map_err(|e| StoreError::Engine(e.to_string()))?;
            self.tabs.remove(&tab_id);
            events.push(Event::TabClosed(tab_id));
        }
        self.engine
            .close_window(window_id)
            .map_err(|e| StoreError::Engine(e.to_string()))?;
        events.push(Event::WindowClosed(window_id));
        Ok(events)
    }

    fn handle_new_tab(
        &mut self,
        window_id: WindowId,
        url: Option<Url>,
        foreground: bool,
    ) -> Result<Vec<Event>, StoreError> {
        let profile_id = self
            .windows
            .get(&window_id)
            .ok_or(StoreError::UnknownWindow(window_id))?
            .profile_id;
        let url = url.unwrap_or_else(default_new_tab_url);
        let tab_id = self.alloc_tab_id();

        self.engine
            .create_tab(tab_id, profile_id, window_id, &url)
            .map_err(|e| StoreError::Engine(e.to_string()))?;

        let tab_state = TabState::new(tab_id, window_id, url);
        self.tabs.insert(tab_id, tab_state);

        let win = self
            .windows
            .get_mut(&window_id)
            .ok_or(StoreError::UnknownWindow(window_id))?;
        win.tabs.push(tab_id);

        let mut events = vec![Event::TabCreated(tab_id)];
        if foreground || win.active_tab.is_none() {
            win.active_tab = Some(tab_id);
            self.engine
                .activate_tab(window_id, tab_id)
                .map_err(|e| StoreError::Engine(e.to_string()))?;
            events.push(Event::TabActivated {
                window: window_id,
                tab: tab_id,
            });
        }
        Ok(events)
    }

    fn handle_close_tab(&mut self, tab_id: TabId) -> Result<Vec<Event>, StoreError> {
        let tab = self
            .tabs
            .remove(&tab_id)
            .ok_or(StoreError::UnknownTab(tab_id))?;

        self.engine
            .close_tab(tab_id)
            .map_err(|e| StoreError::Engine(e.to_string()))?;

        let win = self
            .windows
            .get_mut(&tab.window_id)
            .ok_or(StoreError::UnknownWindow(tab.window_id))?;
        let index = win.tabs.iter().position(|&id| id == tab_id).unwrap_or(0);
        win.tabs.retain(|&id| id != tab_id);

        // Record for reopen-closed-tab unless incognito.
        let is_incognito = self
            .profiles
            .get(&win.profile_id)
            .is_some_and(|p| p.kind == ProfileKind::Incognito);
        if !is_incognito {
            self.recently_closed.push(ClosedTabRecord {
                url: tab.url,
                title: tab.title,
                window_id: tab.window_id,
                index,
            });
            if self.recently_closed.len() > MAX_RECENTLY_CLOSED {
                self.recently_closed.remove(0);
            }
        }

        let mut events = vec![Event::TabClosed(tab_id)];
        if win.tabs.is_empty() {
            self.windows.remove(&tab.window_id);
            self.engine
                .close_window(tab.window_id)
                .map_err(|e| StoreError::Engine(e.to_string()))?;
            events.push(Event::WindowClosed(tab.window_id));
        } else if win.active_tab == Some(tab_id) {
            let next_idx = index.min(win.tabs.len() - 1);
            let next_tab = win.tabs[next_idx];
            win.active_tab = Some(next_tab);
            self.engine
                .activate_tab(tab.window_id, next_tab)
                .map_err(|e| StoreError::Engine(e.to_string()))?;
            events.push(Event::TabActivated {
                window: tab.window_id,
                tab: next_tab,
            });
        }
        Ok(events)
    }

    fn handle_activate_tab(&mut self, tab_id: TabId) -> Result<Vec<Event>, StoreError> {
        let window_id = self
            .tabs
            .get(&tab_id)
            .ok_or(StoreError::UnknownTab(tab_id))?
            .window_id;
        let win = self
            .windows
            .get_mut(&window_id)
            .ok_or(StoreError::UnknownWindow(window_id))?;
        win.active_tab = Some(tab_id);
        self.engine
            .activate_tab(window_id, tab_id)
            .map_err(|e| StoreError::Engine(e.to_string()))?;
        Ok(vec![Event::TabActivated {
            window: window_id,
            tab: tab_id,
        }])
    }

    fn handle_reorder_tab(
        &mut self,
        tab_id: TabId,
        to_index: usize,
    ) -> Result<Vec<Event>, StoreError> {
        let window_id = self
            .tabs
            .get(&tab_id)
            .ok_or(StoreError::UnknownTab(tab_id))?
            .window_id;
        let win = self
            .windows
            .get_mut(&window_id)
            .ok_or(StoreError::UnknownWindow(window_id))?;
        win.tabs.retain(|&id| id != tab_id);
        let clamped = to_index.min(win.tabs.len());
        win.tabs.insert(clamped, tab_id);
        Ok(vec![Event::TabMoved {
            tab: tab_id,
            window: window_id,
            index: clamped,
        }])
    }

    fn handle_move_tab(
        &mut self,
        tab_id: TabId,
        to_window: WindowId,
        index: usize,
    ) -> Result<Vec<Event>, StoreError> {
        if !self.windows.contains_key(&to_window) {
            return Err(StoreError::UnknownWindow(to_window));
        }
        let from_window = self
            .tabs
            .get(&tab_id)
            .ok_or(StoreError::UnknownTab(tab_id))?
            .window_id;

        if from_window == to_window {
            return self.handle_reorder_tab(tab_id, index);
        }

        let mut events = Vec::new();
        if let Some(src) = self.windows.get_mut(&from_window) {
            src.tabs.retain(|&id| id != tab_id);
            if src.active_tab == Some(tab_id) {
                src.active_tab = src.tabs.first().copied();
            }
            if src.tabs.is_empty() {
                self.windows.remove(&from_window);
                self.engine
                    .close_window(from_window)
                    .map_err(|e| StoreError::Engine(e.to_string()))?;
                events.push(Event::WindowClosed(from_window));
            }
        }

        if let Some(tab) = self.tabs.get_mut(&tab_id) {
            tab.window_id = to_window;
        }
        let dst = self
            .windows
            .get_mut(&to_window)
            .ok_or(StoreError::UnknownWindow(to_window))?;
        let clamped = index.min(dst.tabs.len());
        dst.tabs.insert(clamped, tab_id);
        dst.active_tab = Some(tab_id);

        events.push(Event::TabMoved {
            tab: tab_id,
            window: to_window,
            index: clamped,
        });
        events.push(Event::TabActivated {
            window: to_window,
            tab: tab_id,
        });
        Ok(events)
    }

    fn handle_reopen_closed_tab(&mut self) -> Result<Vec<Event>, StoreError> {
        let record = self
            .recently_closed
            .pop()
            .ok_or(StoreError::NothingToReopen)?;
        let target_window = if self.windows.contains_key(&record.window_id) {
            record.window_id
        } else if let Some(&first_win) = self.windows.keys().next() {
            first_win
        } else {
            return Err(StoreError::UnknownWindow(record.window_id));
        };
        self.handle_new_tab(target_window, Some(record.url), true)
    }

    fn handle_discard_tab(&mut self, tab_id: TabId) -> Result<Vec<Event>, StoreError> {
        let tab = self
            .tabs
            .get_mut(&tab_id)
            .ok_or(StoreError::UnknownTab(tab_id))?;
        if tab.discarded {
            return Ok(Vec::new());
        }
        tab.discarded = true;
        self.engine
            .close_tab(tab_id)
            .map_err(|e| StoreError::Engine(e.to_string()))?;
        Ok(Vec::new())
    }

    fn handle_restore_tab(&mut self, tab_id: TabId) -> Result<Vec<Event>, StoreError> {
        let (window_id, url, discarded) = {
            let tab = self
                .tabs
                .get(&tab_id)
                .ok_or(StoreError::UnknownTab(tab_id))?;
            (tab.window_id, tab.url.clone(), tab.discarded)
        };
        if !discarded {
            return Ok(Vec::new());
        }
        let profile_id = self
            .windows
            .get(&window_id)
            .ok_or(StoreError::UnknownWindow(window_id))?
            .profile_id;
        self.engine
            .create_tab(tab_id, profile_id, window_id, &url)
            .map_err(|e| StoreError::Engine(e.to_string()))?;
        if let Some(tab) = self.tabs.get_mut(&tab_id) {
            tab.discarded = false;
        }
        Ok(Vec::new())
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::commands::{evaluate_popup, PopupDecision};
    use crate::engine::{MockCall, MockEngine};
    use crate::model::{FindOpts, TerminationStatus, ZoomLevel};

    fn example_url(s: &str) -> Url {
        Url::parse(s).expect("valid test URL")
    }

    #[test]
    fn window_and_multi_tab_lifecycle() {
        let engine = MockEngine::new();
        let (mut store, profile) = BrowserStore::new(engine);

        let ev = store
            .dispatch(Command::NewWindow {
                profile,
                url: Some(example_url("https://example.com")),
            })
            .expect("new window");
        assert!(matches!(ev[0], Event::WindowCreated(_)));
        let win_id = match ev[0] {
            Event::WindowCreated(id) => id,
            _ => unreachable!(),
        };

        // Open 4 more tabs -> 5 tabs total
        for i in 1..5 {
            store
                .dispatch(Command::NewTab {
                    window: win_id,
                    url: Some(example_url(&format!("https://example.com/{i}"))),
                    foreground: true,
                })
                .expect("new tab");
        }
        let win = store.window(win_id).expect("window exists");
        assert_eq!(win.tabs.len(), 5);
        let first_tab = win.tabs[0];
        let last_tab = win.tabs[4];
        assert_eq!(win.active_tab, Some(last_tab));

        // Activate first tab
        store
            .dispatch(Command::ActivateTab(first_tab))
            .expect("activate");
        assert_eq!(store.window(win_id).unwrap().active_tab, Some(first_tab));

        // Reorder last tab to index 0
        store
            .dispatch(Command::ReorderTab {
                tab: last_tab,
                to_index: 0,
            })
            .expect("reorder");
        assert_eq!(store.window(win_id).unwrap().tabs[0], last_tab);

        // Close active tab and reopen it
        store
            .dispatch(Command::CloseTab(first_tab))
            .expect("close tab");
        assert_eq!(store.window(win_id).unwrap().tabs.len(), 4);
        assert_eq!(store.recently_closed().len(), 1);

        store
            .dispatch(Command::ReopenClosedTab)
            .expect("reopen closed tab");
        assert_eq!(store.window(win_id).unwrap().tabs.len(), 5);
    }

    #[test]
    fn move_tab_between_windows_closes_empty_source_window() {
        let engine = MockEngine::new();
        let (mut store, profile) = BrowserStore::new(engine);

        let ev1 = store
            .dispatch(Command::NewWindow {
                profile,
                url: Some(example_url("https://a.example")),
            })
            .unwrap();
        let w1 = match ev1[0] {
            Event::WindowCreated(id) => id,
            _ => unreachable!(),
        };
        let t1 = store.window(w1).unwrap().tabs[0];

        let ev2 = store
            .dispatch(Command::NewWindow {
                profile,
                url: Some(example_url("https://b.example")),
            })
            .unwrap();
        let w2 = match ev2[0] {
            Event::WindowCreated(id) => id,
            _ => unreachable!(),
        };

        let move_events = store
            .dispatch(Command::MoveTab {
                tab: t1,
                to_window: w2,
                index: 1,
            })
            .unwrap();

        assert!(move_events.contains(&Event::WindowClosed(w1)));
        assert!(store.window(w1).is_none());
        assert_eq!(store.window(w2).unwrap().tabs.len(), 2);
        assert_eq!(store.tab(t1).unwrap().window_id, w2);
    }

    #[test]
    fn navigation_zoom_find_mute_pin_and_crash_events() {
        let engine = MockEngine::new();
        let (mut store, profile) = BrowserStore::new(engine.clone());

        let ev = store
            .dispatch(Command::NewWindow {
                profile,
                url: Some(example_url("https://example.com")),
            })
            .unwrap();
        let tab_id = match ev[1] {
            Event::TabCreated(id) => id,
            _ => unreachable!(),
        };

        store
            .dispatch(Command::Navigate {
                tab: tab_id,
                url: example_url("http://insecure.example"),
            })
            .unwrap();
        assert_eq!(store.tab(tab_id).unwrap().security, SecurityState::Insecure);

        store.dispatch(Command::Back(tab_id)).unwrap();
        store.dispatch(Command::Forward(tab_id)).unwrap();
        store
            .dispatch(Command::Reload {
                tab: tab_id,
                hard: true,
            })
            .unwrap();
        store.dispatch(Command::Stop(tab_id)).unwrap();
        store
            .dispatch(Command::Find {
                tab: tab_id,
                query: "hello".to_string(),
                opts: FindOpts::default(),
            })
            .unwrap();
        store
            .dispatch(Command::StopFinding {
                tab: tab_id,
                clear_selection: true,
            })
            .unwrap();

        let zoom = ZoomLevel::default().zoom_in();
        store
            .dispatch(Command::SetZoom {
                tab: tab_id,
                level: zoom,
            })
            .unwrap();
        assert_eq!(store.tab(tab_id).unwrap().zoom, zoom);

        store
            .dispatch(Command::MuteTab {
                tab: tab_id,
                muted: true,
            })
            .unwrap();
        assert!(store.tab(tab_id).unwrap().muted);

        store
            .dispatch(Command::PinTab {
                tab: tab_id,
                pinned: true,
            })
            .unwrap();
        assert!(store.tab(tab_id).unwrap().pinned);

        store.apply_engine_event(&Event::RendererCrashed {
            tab: tab_id,
            status: TerminationStatus::Abnormal,
        });
        assert!(matches!(
            store.tab(tab_id).unwrap().loading,
            LoadState::Crashed {
                status: TerminationStatus::Abnormal
            }
        ));

        let calls = engine.calls();
        assert!(calls.iter().any(|c| matches!(c, MockCall::Reload(_, true))));
        assert!(calls.iter().any(|c| matches!(c, MockCall::SetZoom(_, _))));
    }

    #[test]
    fn incognito_does_not_record_recently_closed() {
        let engine = MockEngine::new();
        let (mut store, _) = BrowserStore::new(engine);
        let incog = store.add_profile("Incognito", ProfileKind::Incognito);

        let ev = store
            .dispatch(Command::NewWindow {
                profile: incog,
                url: Some(example_url("https://secret.example")),
            })
            .unwrap();
        let tab_id = match ev[1] {
            Event::TabCreated(id) => id,
            _ => unreachable!(),
        };

        store.dispatch(Command::CloseTab(tab_id)).unwrap();
        assert!(store.recently_closed().is_empty());
    }

    #[test]
    fn discard_and_restore_tab() {
        let engine = MockEngine::new();
        let (mut store, profile) = BrowserStore::new(engine);
        let ev = store
            .dispatch(Command::NewWindow {
                profile,
                url: Some(example_url("https://example.com")),
            })
            .unwrap();
        let tab_id = match ev[1] {
            Event::TabCreated(id) => id,
            _ => unreachable!(),
        };

        store.dispatch(Command::DiscardTab(tab_id)).unwrap();
        assert!(store.tab(tab_id).unwrap().discarded);
        store.dispatch(Command::RestoreTab(tab_id)).unwrap();
        assert!(!store.tab(tab_id).unwrap().discarded);
    }

    #[test]
    fn popup_policy_requires_user_gesture_when_blocking_enabled() {
        assert_eq!(evaluate_popup(false, true), PopupDecision::Block);
        assert_eq!(evaluate_popup(true, true), PopupDecision::Allow);
        assert_eq!(evaluate_popup(false, false), PopupDecision::Allow);
    }
}

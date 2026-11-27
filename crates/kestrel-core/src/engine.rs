//! Engine abstraction trait and mock implementation for unit tests.

use crate::model::{FindOpts, ProfileId, TabId, WindowId, ZoomLevel};
use std::path::Path;
use std::sync::{Arc, Mutex};
use url::Url;

/// Engine operations implemented by `chromium-glue` and mocked in unit tests.
pub trait BrowserEngine {
    /// Error type returned by engine operations.
    type Error: std::error::Error + Send + Sync + 'static;

    /// Creates a new top-level browser window.
    fn create_window(&self, window: WindowId, profile: ProfileId) -> Result<(), Self::Error>;

    /// Closes a browser window.
    fn close_window(&self, window: WindowId) -> Result<(), Self::Error>;

    /// Creates a new tab inside `window` and begins loading `url`.
    fn create_tab(
        &self,
        tab: TabId,
        profile: ProfileId,
        window: WindowId,
        url: &Url,
    ) -> Result<(), Self::Error>;

    /// Closes an existing tab.
    fn close_tab(&self, tab: TabId) -> Result<(), Self::Error>;

    /// Activates (shows/focuses) `tab` in its window.
    fn activate_tab(&self, window: WindowId, tab: TabId) -> Result<(), Self::Error>;

    /// Navigates `tab` to `url`.
    fn navigate(&self, tab: TabId, url: &Url) -> Result<(), Self::Error>;

    /// Navigates back in `tab`.
    fn go_back(&self, tab: TabId) -> Result<(), Self::Error>;

    /// Navigates forward in `tab`.
    fn go_forward(&self, tab: TabId) -> Result<(), Self::Error>;

    /// Reloads `tab`.
    fn reload(&self, tab: TabId, hard: bool) -> Result<(), Self::Error>;

    /// Stops loading `tab`.
    fn stop_load(&self, tab: TabId) -> Result<(), Self::Error>;

    /// Runs find-in-page on `tab`.
    fn find(&self, tab: TabId, query: &str, opts: FindOpts) -> Result<(), Self::Error>;

    /// Stops find-in-page on `tab`.
    fn stop_finding(&self, tab: TabId, clear_selection: bool) -> Result<(), Self::Error>;

    /// Sets zoom level on `tab`.
    fn set_zoom(&self, tab: TabId, level: ZoomLevel) -> Result<(), Self::Error>;

    /// Sets audio mute state on `tab`.
    fn set_audio_muted(&self, tab: TabId, muted: bool) -> Result<(), Self::Error>;

    /// Prints `tab` to a PDF file at `path`.
    fn print_to_pdf(&self, tab: TabId, path: &Path) -> Result<(), Self::Error>;
}

/// Recorded engine call for verifying [`crate::store::BrowserStore`] in tests.
#[derive(Debug, Clone, PartialEq)]
pub enum MockCall {
    /// `create_window`
    CreateWindow(WindowId, ProfileId),
    /// `close_window`
    CloseWindow(WindowId),
    /// `create_tab`
    CreateTab(TabId, ProfileId, WindowId, Url),
    /// `close_tab`
    CloseTab(TabId),
    /// `activate_tab`
    ActivateTab(WindowId, TabId),
    /// `navigate`
    Navigate(TabId, Url),
    /// `go_back`
    GoBack(TabId),
    /// `go_forward`
    GoForward(TabId),
    /// `reload`
    Reload(TabId, bool),
    /// `stop_load`
    StopLoad(TabId),
    /// `find`
    Find(TabId, String, FindOpts),
    /// `stop_finding`
    StopFinding(TabId, bool),
    /// `set_zoom`
    SetZoom(TabId, ZoomLevel),
    /// `set_audio_muted`
    SetAudioMuted(TabId, bool),
    /// `print_to_pdf`
    PrintToPdf(TabId, String),
}

/// Error type for [`MockEngine`].
#[derive(Debug, thiserror::Error)]
#[error("mock engine error: {0}")]
pub struct MockEngineError(pub String);

/// In-memory mock [`BrowserEngine`] recording all calls.
#[derive(Debug, Default, Clone)]
pub struct MockEngine {
    calls: Arc<Mutex<Vec<MockCall>>>,
}

impl MockEngine {
    /// Creates a new empty [`MockEngine`].
    pub fn new() -> Self {
        Self::default()
    }

    /// Returns a snapshot of all recorded calls.
    pub fn calls(&self) -> Vec<MockCall> {
        self.calls.lock().map(|g| g.clone()).unwrap_or_default()
    }

    fn record(&self, call: MockCall) {
        if let Ok(mut guard) = self.calls.lock() {
            guard.push(call);
        }
    }
}

impl BrowserEngine for MockEngine {
    type Error = MockEngineError;

    fn create_window(&self, window: WindowId, profile: ProfileId) -> Result<(), Self::Error> {
        self.record(MockCall::CreateWindow(window, profile));
        Ok(())
    }

    fn close_window(&self, window: WindowId) -> Result<(), Self::Error> {
        self.record(MockCall::CloseWindow(window));
        Ok(())
    }

    fn create_tab(
        &self,
        tab: TabId,
        profile: ProfileId,
        window: WindowId,
        url: &Url,
    ) -> Result<(), Self::Error> {
        self.record(MockCall::CreateTab(tab, profile, window, url.clone()));
        Ok(())
    }

    fn close_tab(&self, tab: TabId) -> Result<(), Self::Error> {
        self.record(MockCall::CloseTab(tab));
        Ok(())
    }

    fn activate_tab(&self, window: WindowId, tab: TabId) -> Result<(), Self::Error> {
        self.record(MockCall::ActivateTab(window, tab));
        Ok(())
    }

    fn navigate(&self, tab: TabId, url: &Url) -> Result<(), Self::Error> {
        self.record(MockCall::Navigate(tab, url.clone()));
        Ok(())
    }

    fn go_back(&self, tab: TabId) -> Result<(), Self::Error> {
        self.record(MockCall::GoBack(tab));
        Ok(())
    }

    fn go_forward(&self, tab: TabId) -> Result<(), Self::Error> {
        self.record(MockCall::GoForward(tab));
        Ok(())
    }

    fn reload(&self, tab: TabId, hard: bool) -> Result<(), Self::Error> {
        self.record(MockCall::Reload(tab, hard));
        Ok(())
    }

    fn stop_load(&self, tab: TabId) -> Result<(), Self::Error> {
        self.record(MockCall::StopLoad(tab));
        Ok(())
    }

    fn find(&self, tab: TabId, query: &str, opts: FindOpts) -> Result<(), Self::Error> {
        self.record(MockCall::Find(tab, query.to_string(), opts));
        Ok(())
    }

    fn stop_finding(&self, tab: TabId, clear_selection: bool) -> Result<(), Self::Error> {
        self.record(MockCall::StopFinding(tab, clear_selection));
        Ok(())
    }

    fn set_zoom(&self, tab: TabId, level: ZoomLevel) -> Result<(), Self::Error> {
        self.record(MockCall::SetZoom(tab, level));
        Ok(())
    }

    fn set_audio_muted(&self, tab: TabId, muted: bool) -> Result<(), Self::Error> {
        self.record(MockCall::SetAudioMuted(tab, muted));
        Ok(())
    }

    fn print_to_pdf(&self, tab: TabId, path: &Path) -> Result<(), Self::Error> {
        self.record(MockCall::PrintToPdf(
            tab,
            path.to_string_lossy().into_owned(),
        ));
        Ok(())
    }
}

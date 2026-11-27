//! Core domain model, command/event protocol, and reactive state store for Kestrel Browser.
//!
//! `kestrel-core` must never depend on `chromium-glue` types in its public API
//! so all core browser logic remains unit-testable without Chromium.
#![forbid(unsafe_code)]
#![warn(missing_docs)]

pub mod commands;
pub mod engine;
pub mod model;
pub mod store;

pub use commands::{evaluate_popup, Command, Event, PopupDecision, TabDelta};
pub use engine::{BrowserEngine, MockCall, MockEngine, MockEngineError};
pub use model::{
    ClosedTabRecord, FaviconRef, FindOpts, LoadState, Profile, ProfileId, ProfileKind,
    SecurityState, TabGroup, TabGroupId, TabId, TabState, TerminationStatus, WindowId, WindowState,
    ZoomLevel,
};
pub use store::{BrowserStore, StoreError};

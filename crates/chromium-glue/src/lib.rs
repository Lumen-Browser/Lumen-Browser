//! Safe Rust wrappers around the Chromium embedder layer (`cxx::bridge` + `libkestrel_chromium`).
//!
//! Replaces `cef-glue` for direct `content::WebContents` / `views::Widget` integration.
#![warn(missing_docs)]

mod bridge;
mod engine;

pub use engine::{
    post_io, post_ui, queue_ui, quit_message_loop, run_subprocess, run_with_engine, ActionSink,
    ChromiumEngine, EventSink,
};

use std::path::PathBuf;

/// Errors returned by `chromium-glue`.
#[derive(Debug, thiserror::Error)]
pub enum ChromiumGlueError {
    /// Chromium initialization failed.
    #[error("Chromium initialization failed (exit code: {0})")]
    InitFailed(i32),
}

/// Configuration for launching the Chromium browser process.
#[derive(Debug, Clone)]
pub struct LaunchConfig {
    /// Optional cache directory for persistent profile data.
    pub cache_path: Option<PathBuf>,
    /// Optional path to Chromium's internal log file.
    pub chromium_log_file: Option<PathBuf>,
    /// Chromium log severity level.
    pub log_severity: ChromiumLogLevel,
    /// Extra command-line switches to pass to Chromium.
    pub switches: Vec<(String, Option<String>)>,
}

/// Log severity levels mapped to Chromium's logging levels.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum ChromiumLogLevel {
    /// Default logging.
    #[default]
    Default = 0,
    /// Verbose logging.
    Verbose = 1,
    /// Info logging.
    Info = 2,
    /// Warning logging.
    Warning = 3,
    /// Error logging.
    Error = 4,
    /// Disable logging.
    Disable = 5,
}

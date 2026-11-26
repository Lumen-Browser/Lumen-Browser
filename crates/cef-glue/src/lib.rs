//! Safe Rust wrappers around CEF (`cef` crate).
//!
//! This is the only crate in the workspace permitted to use `unsafe` for CEF FFI.
#![warn(missing_docs)]

mod engine;
#[cfg(target_os = "macos")]
mod mac;
mod scheme;
mod shell;

#[cfg(target_os = "macos")]
pub use engine::run_helper_process;
pub use engine::{post_io, post_ui, queue_ui, run_with_engine, CefEngine, EventSink};
pub use shell::ActionSink;

use std::path::PathBuf;

/// Errors returned by `cef-glue`.
#[derive(Debug, thiserror::Error)]
pub enum CefGlueError {
    /// CEF framework could not be loaded (macOS).
    #[error("failed to load Chromium Embedded Framework library")]
    FrameworkLoadFailed,
    /// CEF initialization failed.
    #[error("CEF initialization failed (exit code: {0})")]
    InitFailed(i32),
}

/// Configuration for launching the CEF browser process.
#[derive(Debug, Clone)]
pub struct LaunchConfig {
    /// Optional cache directory for persistent profile data.
    pub cache_path: Option<PathBuf>,
    /// Optional path to CEF's own log file.
    pub cef_log_file: Option<PathBuf>,
    /// CEF log severity level.
    pub log_severity: CefLogLevel,
    /// Extra command-line switches to pass to Chromium/CEF.
    pub switches: Vec<(String, Option<String>)>,
}

/// Log severity levels mapped to CEF's `LogSeverity`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum CefLogLevel {
    /// Default CEF logging.
    #[default]
    Default,
    /// Verbose logging.
    Verbose,
    /// Info logging.
    Info,
    /// Warning logging.
    Warning,
    /// Error logging.
    Error,
    /// Disable CEF logging.
    Disable,
}

impl From<CefLogLevel> for cef::LogSeverity {
    fn from(level: CefLogLevel) -> Self {
        match level {
            CefLogLevel::Default => cef::LogSeverity::DEFAULT,
            CefLogLevel::Verbose => cef::LogSeverity::VERBOSE,
            CefLogLevel::Info => cef::LogSeverity::INFO,
            CefLogLevel::Warning => cef::LogSeverity::WARNING,
            CefLogLevel::Error => cef::LogSeverity::ERROR,
            CefLogLevel::Disable => cef::LogSeverity::DISABLE,
        }
    }
}

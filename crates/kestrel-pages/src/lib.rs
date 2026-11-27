//! Internal `kestrel://` pages, error interstitials, and privileged IPC framework.
#![forbid(unsafe_code)]
#![warn(missing_docs)]

pub mod chrome;
pub mod ipc;
pub mod pages;
pub mod popover;
pub mod settings;

pub use ipc::{IpcDispatcher, IpcError, IpcRequest, IpcResponse, MAX_IPC_PAYLOAD_BYTES};
pub use pages::{
    escape_html, render_error_page, render_internal_page, ErrorKind, PageResponse, INTERNAL_CSP,
};

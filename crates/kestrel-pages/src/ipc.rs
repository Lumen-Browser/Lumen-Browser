//! Privileged IPC framework with origin allowlisting, schema validation, and rate limits.

use serde::{Deserialize, Serialize};
use serde_json::{json, Value};
use std::collections::HashMap;
use url::Url;

/// Maximum allowed IPC JSON request payload in bytes (64 KiB).
pub const MAX_IPC_PAYLOAD_BYTES: usize = 64 * 1024;

/// Maximum requests per origin per window before rate-limiting.
pub const MAX_REQUESTS_PER_WINDOW: u32 = 120;

/// Incoming IPC request envelope.
#[derive(Debug, Clone, Deserialize, Serialize)]
pub struct IpcRequest {
    /// Caller-assigned request ID.
    pub id: u64,
    /// Method name (e.g. `version.info`, `settings.get`).
    pub method: String,
    /// Typed method parameters.
    #[serde(default)]
    pub params: Value,
}

/// Outgoing IPC response envelope.
#[derive(Debug, Clone, Deserialize, Serialize, PartialEq)]
pub struct IpcResponse {
    /// Matching request ID.
    pub id: u64,
    /// Success payload.
    #[serde(skip_serializing_if = "Option::is_none")]
    pub result: Option<Value>,
    /// Error payload.
    #[serde(skip_serializing_if = "Option::is_none")]
    pub error: Option<IpcError>,
}

/// Structured IPC error.
#[derive(Debug, Clone, Deserialize, Serialize, PartialEq, Eq)]
pub struct IpcError {
    /// Numeric error code.
    pub code: i32,
    /// Human-readable error message.
    pub message: String,
}

#[derive(Debug, Deserialize)]
struct SettingsGetParams {
    key: String,
}

#[derive(Debug, Deserialize)]
struct SettingsSetParams {
    key: String,
    value: Value,
}

#[derive(Debug, Deserialize)]
struct SyncTestParams {
    server_url: String,
}

#[derive(Debug, Deserialize)]
struct SyncLoginParams {
    server_url: String,
    username: String,
    password: String,
    passphrase: String,
    #[serde(default)]
    device_name: String,
    #[serde(default)]
    register: bool,
}

#[derive(Debug, Deserialize)]
struct SyncToggleParams {
    kind: String,
    enabled: bool,
}

/// Privileged IPC dispatcher for `kestrel://` internal pages.
#[derive(Debug, Default)]
pub struct IpcDispatcher {
    settings: HashMap<String, Value>,
    request_counts: HashMap<String, u32>,
}

impl IpcDispatcher {
    /// Creates a new [`IpcDispatcher`] with default settings.
    pub fn new() -> Self {
        let mut settings = HashMap::new();
        settings.insert("privacy.block_popups".to_string(), json!(true));
        settings.insert("appearance.theme".to_string(), json!("system"));
        Self {
            settings,
            request_counts: HashMap::new(),
        }
    }

    /// Returns `true` only if `origin` is a `kestrel://` internal page.
    pub fn is_privileged_origin(origin: &Url) -> bool {
        origin.scheme() == "kestrel" && origin.host_str().is_some()
    }

    /// Validates, rate-limits, and dispatches a raw JSON IPC payload from `origin`.
    pub fn handle_raw(&mut self, origin: &Url, raw_json: &str) -> IpcResponse {
        if raw_json.len() > MAX_IPC_PAYLOAD_BYTES {
            return Self::err(0, -32600, "IPC payload exceeds size limit");
        }
        let req: IpcRequest = match serde_json::from_str(raw_json) {
            Ok(r) => r,
            Err(e) => return Self::err(0, -32700, &format!("invalid JSON: {e}")),
        };
        self.handle(origin, req)
    }

    /// Dispatches a parsed [`IpcRequest`] after checking origin allowlist and rate limits.
    pub fn handle(&mut self, origin: &Url, req: IpcRequest) -> IpcResponse {
        if !Self::is_privileged_origin(origin) {
            tracing::warn!(origin = %origin, method = %req.method, "Denied privileged IPC from untrusted origin");
            return Self::err(req.id, -32001, "origin not authorized for privileged IPC");
        }

        let origin_key = origin.host_str().unwrap_or_default().to_string();
        let count = self.request_counts.entry(origin_key.clone()).or_insert(0);
        *count += 1;
        if *count > MAX_REQUESTS_PER_WINDOW {
            return Self::err(req.id, -32002, "rate limit exceeded");
        }

        if !Self::is_method_allowed(&origin_key, &req.method) {
            return Self::err(
                req.id,
                -32601,
                "method not allowlisted for this internal page",
            );
        }

        match req.method.as_str() {
            "version.info" => Self::ok(
                req.id,
                json!({
                    "name": "Kestrel",
                    "version": env!("CARGO_PKG_VERSION"),
                    "engine": "Chromium Embedder",
                    "chromium_milestone": 156
                }),
            ),
            "settings.get" => match serde_json::from_value::<SettingsGetParams>(req.params) {
                Ok(p) => {
                    let val = self.settings.get(&p.key).cloned().unwrap_or(Value::Null);
                    Self::ok(req.id, json!({ "key": p.key, "value": val }))
                }
                Err(e) => Self::err(req.id, -32602, &format!("invalid params: {e}")),
            },
            "settings.set" => match serde_json::from_value::<SettingsSetParams>(req.params) {
                Ok(p) => {
                    self.settings.insert(p.key, p.value);
                    Self::ok(req.id, json!({ "ok": true }))
                }
                Err(e) => Self::err(req.id, -32602, &format!("invalid params: {e}")),
            },
            "newtab.top_sites" => Self::ok(
                req.id,
                json!({
                    "sites": [
                        { "title": "Example", "url": "https://example.com" },
                        { "title": "Rust", "url": "https://www.rust-lang.org" }
                    ]
                }),
            ),
            "sync.status" => Self::ok(
                req.id,
                json!({
                    "connected": self.settings.get("sync.connected").and_then(Value::as_bool).unwrap_or(false),
                    "server_url": self.settings.get("sync.server_url").cloned().unwrap_or(Value::String(String::new())),
                    "username": self.settings.get("sync.username").cloned().unwrap_or(Value::String(String::new())),
                    "status": self.settings.get("sync.status").cloned().unwrap_or(Value::String("disconnected".to_owned())),
                }),
            ),
            "sync.test_connection" => match serde_json::from_value::<SyncTestParams>(req.params) {
                Ok(p) => {
                    let trimmed = p.server_url.trim();
                    if !trimmed.starts_with("http://") && !trimmed.starts_with("https://") {
                        return Self::err(
                            req.id,
                            -32602,
                            "server_url must start with http:// or https://",
                        );
                    }
                    Self::ok(req.id, json!({ "ok": true, "server_url": trimmed }))
                }
                Err(e) => Self::err(req.id, -32602, &format!("invalid params: {e}")),
            },
            "sync.login" => match serde_json::from_value::<SyncLoginParams>(req.params) {
                Ok(p) => {
                    let url = p.server_url.trim();
                    if !url.starts_with("http://") && !url.starts_with("https://") {
                        return Self::err(
                            req.id,
                            -32602,
                            "server_url must start with http:// or https://",
                        );
                    }
                    if p.username.trim().len() < 3
                        || p.password.len() < 8
                        || p.passphrase.is_empty()
                    {
                        return Self::err(
                            req.id,
                            -32602,
                            "invalid credentials or empty passphrase",
                        );
                    }
                    self.settings
                        .insert("sync.connected".to_owned(), json!(true));
                    self.settings
                        .insert("sync.server_url".to_owned(), json!(url));
                    self.settings
                        .insert("sync.username".to_owned(), json!(p.username.trim()));
                    self.settings
                        .insert("sync.status".to_owned(), json!("syncing"));
                    let _ = (&p.device_name, p.register);
                    Self::ok(req.id, json!({ "ok": true, "status": "syncing" }))
                }
                Err(e) => Self::err(req.id, -32602, &format!("invalid params: {e}")),
            },
            "sync.trigger" => Self::ok(req.id, json!({ "ok": true, "status": "syncing" })),
            "sync.set_toggle" => match serde_json::from_value::<SyncToggleParams>(req.params) {
                Ok(p) => {
                    self.settings
                        .insert(format!("sync.toggle.{}", p.kind), json!(p.enabled));
                    Self::ok(
                        req.id,
                        json!({ "ok": true, "kind": p.kind, "enabled": p.enabled }),
                    )
                }
                Err(e) => Self::err(req.id, -32602, &format!("invalid params: {e}")),
            },
            "sync.disconnect" => {
                self.settings
                    .insert("sync.connected".to_owned(), json!(false));
                self.settings
                    .insert("sync.status".to_owned(), json!("disconnected"));
                Self::ok(req.id, json!({ "ok": true, "status": "disconnected" }))
            }
            _ => Self::err(req.id, -32601, "unknown method"),
        }
    }

    fn is_method_allowed(host: &str, method: &str) -> bool {
        match method {
            "version.info" => matches!(host, "version" | "newtab"),
            "settings.get" => matches!(host, "settings" | "newtab"),
            "settings.set" => host == "settings",
            "newtab.top_sites" => host == "newtab",
            "sync.status"
            | "sync.test_connection"
            | "sync.login"
            | "sync.trigger"
            | "sync.set_toggle"
            | "sync.disconnect" => host == "settings",
            _ => false,
        }
    }

    fn ok(id: u64, result: Value) -> IpcResponse {
        IpcResponse {
            id,
            result: Some(result),
            error: None,
        }
    }

    fn err(id: u64, code: i32, message: &str) -> IpcResponse {
        IpcResponse {
            id,
            result: None,
            error: Some(IpcError {
                code,
                message: message.to_string(),
            }),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::pages::{render_error_page, render_internal_page, ErrorKind};

    #[test]
    fn denies_web_origins_for_privileged_ipc() {
        let mut ipc = IpcDispatcher::new();
        for untrusted in [
            "https://evil.example",
            "http://localhost:8080",
            "file:///etc/passwd",
            "about:blank",
        ] {
            let origin = Url::parse(untrusted).unwrap();
            let resp = ipc.handle_raw(
                &origin,
                r#"{"id":1,"method":"settings.set","params":{"key":"x","value":1}}"#,
            );
            assert!(resp.error.is_some(), "expected denial for {untrusted}");
            assert_eq!(resp.error.unwrap().code, -32001);
        }
    }

    #[test]
    fn allows_kestrel_origins_according_to_allowlist() {
        let mut ipc = IpcDispatcher::new();
        let settings_origin = Url::parse("kestrel://settings").unwrap();
        let newtab_origin = Url::parse("kestrel://newtab").unwrap();

        let resp = ipc.handle_raw(
            &settings_origin,
            r#"{"id":1,"method":"settings.set","params":{"key":"appearance.theme","value":"dark"}}"#,
        );
        assert!(resp.error.is_none());

        // `newtab` cannot call `settings.set`
        let denied = ipc.handle_raw(
            &newtab_origin,
            r#"{"id":2,"method":"settings.set","params":{"key":"appearance.theme","value":"light"}}"#,
        );
        assert_eq!(denied.error.unwrap().code, -32601);

        // `version.info` works on `kestrel://version`
        let ver_origin = Url::parse("kestrel://version").unwrap();
        let ver = ipc.handle_raw(
            &ver_origin,
            r#"{"id":3,"method":"version.info","params":{}}"#,
        );
        assert!(ver.result.is_some());

        // `sync.login` allowed on `kestrel://settings` but denied on `kestrel://newtab`
        let sync_ok = ipc.handle_raw(
            &settings_origin,
            r#"{"id":4,"method":"sync.login","params":{"server_url":"https://lumen.sidharthprabhu.co.in","username":"sid","password":"password123","passphrase":"e2ee-key","register":false}}"#,
        );
        assert!(sync_ok.error.is_none());

        let sync_denied = ipc.handle_raw(
            &newtab_origin,
            r#"{"id":5,"method":"sync.status","params":{}}"#,
        );
        assert_eq!(sync_denied.error.unwrap().code, -32601);
    }

    #[test]
    fn escapes_html_in_error_pages_and_404() {
        let resp = render_error_page(
            ErrorKind::DnsFailed,
            "https://example.com/<script>alert(1)</script>",
            "<img onerror=alert(1)>",
        );
        let html = String::from_utf8(resp.body).unwrap();
        assert!(!html.contains("<script>"));
        assert!(!html.contains("<img"));
        assert!(html.contains("&lt;script&gt;"));

        let not_found = render_internal_page("unknown<script>");
        assert_eq!(not_found.status, 404);
        let nf_html = String::from_utf8(not_found.body).unwrap();
        assert!(!nf_html.contains("<script>alert"));
    }
}

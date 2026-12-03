//! Shared sync protocol types and REST API payloads for Lumen/Kestrel Sync.

use serde::{Deserialize, Deserializer, Serialize};
use uuid::Uuid;

fn deserialize_i64_lenient<'de, D>(deserializer: D) -> Result<i64, D::Error>
where
    D: Deserializer<'de>,
{
    #[derive(Deserialize)]
    #[serde(untagged)]
    enum Num {
        Int(i64),
        Float(f64),
    }
    match Num::deserialize(deserializer)? {
        Num::Int(v) => Ok(v),
        Num::Float(f) => Ok(f as i64),
    }
}

/// Categories of browser data synchronized with the self-hosted server.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum SyncEntityKind {
    /// Browsing history URLs and visit records.
    History,
    /// Bookmarks and bookmark folders.
    Bookmark,
    /// Saved login credentials and blocklist entries.
    Password,
    /// Browser workspaces / Spaces.
    Space,
    /// Tab groups within a window or space.
    TabGroup,
    /// Open tabs for session handoff/restore.
    OpenTab,
    /// User theme configuration.
    Theme,
    /// General browser preferences.
    Pref,
    /// Per-origin site settings and permissions.
    SiteSetting,
    /// Custom search engines.
    SearchEngine,
    /// Installed extensions and their settings.
    Extension,
}

impl SyncEntityKind {
    /// Returns the canonical snake_case string representation for storage and AAD binding.
    #[must_use]
    pub const fn as_str(self) -> &'static str {
        match self {
            Self::History => "history",
            Self::Bookmark => "bookmark",
            Self::Password => "password",
            Self::Space => "space",
            Self::TabGroup => "tab_group",
            Self::OpenTab => "open_tab",
            Self::Theme => "theme",
            Self::Pref => "pref",
            Self::SiteSetting => "site_setting",
            Self::SearchEngine => "search_engine",
            Self::Extension => "extension",
        }
    }

    /// Parses a [`SyncEntityKind`] from its canonical snake_case string.
    #[must_use]
    pub fn from_str_name(s: &str) -> Option<Self> {
        match s {
            "history" => Some(Self::History),
            "bookmark" => Some(Self::Bookmark),
            "password" => Some(Self::Password),
            "space" => Some(Self::Space),
            "tab_group" => Some(Self::TabGroup),
            "open_tab" => Some(Self::OpenTab),
            "theme" => Some(Self::Theme),
            "pref" => Some(Self::Pref),
            "site_setting" => Some(Self::SiteSetting),
            "search_engine" => Some(Self::SearchEngine),
            "extension" => Some(Self::Extension),
            _ => None,
        }
    }
}

/// An end-to-end encrypted sync record exchanged between client and server.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct SyncEnvelope {
    /// Stable client-generated UUID identifying this entity.
    pub id: Uuid,
    /// Entity category.
    pub kind: SyncEntityKind,
    /// Monotonic server sequence number (`0` for unpushed client items).
    pub seq: u64,
    /// Client modification timestamp in microseconds since Unix epoch.
    #[serde(deserialize_with = "deserialize_i64_lenient")]
    pub updated_at_us: i64,
    /// Whether this record represents a deletion tombstone.
    pub deleted: bool,
    /// Base64-encoded 12-byte ChaCha20-Poly1305 nonce (empty when `deleted == true`).
    pub nonce: String,
    /// Base64-encoded AEAD ciphertext + tag (empty when `deleted == true`).
    pub ciphertext: String,
}

/// Server healthcheck response (`GET /health`).
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct HealthResponse {
    /// Service status (e.g. `"ok"`).
    pub status: String,
    /// Server crate version.
    pub version: String,
}

/// Request payload for `POST /api/v1/auth/register`.
#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct AuthRegisterRequest {
    /// Account username.
    pub username: String,
    /// Account login password (hashed with Argon2id on the server).
    pub password: String,
    /// Human-readable device name (e.g. `"MacBook Pro"`).
    pub device_name: String,
}

/// Request payload for `POST /api/v1/auth/login`.
#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct AuthLoginRequest {
    /// Account username.
    pub username: String,
    /// Account login password.
    pub password: String,
    /// Human-readable device name.
    pub device_name: String,
}

/// Response returned on successful registration or login.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct AuthResponse {
    /// Server-assigned user UUID.
    pub user_id: Uuid,
    /// Server-assigned device UUID for this session.
    pub device_id: Uuid,
    /// Bearer token for authenticating subsequent sync requests.
    pub token: String,
    /// Base64-encoded 16-byte per-user salt for client-side E2EE key derivation.
    pub salt: String,
}

/// Request payload for `POST /api/v1/sync/push`.
#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct PushRequest {
    /// Originating device UUID.
    pub device_id: Uuid,
    /// Batch of encrypted envelopes to store on the server.
    pub items: Vec<SyncEnvelope>,
}

/// Result for a single accepted item in a push batch.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct PushAccepted {
    /// Entity UUID.
    pub id: Uuid,
    /// Newly assigned server sequence number.
    pub seq: u64,
}

/// Details of a push conflict when the server holds a newer version.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct PushConflict {
    /// Entity UUID.
    pub id: Uuid,
    /// Entity category.
    pub kind: SyncEntityKind,
    /// Current server sequence number for this entity.
    pub server_seq: u64,
    /// Human-readable conflict reason.
    pub reason: String,
}

/// Response payload for `POST /api/v1/sync/push`.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct PushResponse {
    /// Items accepted and assigned new server sequence numbers.
    pub accepted: Vec<PushAccepted>,
    /// Items rejected due to conflicts.
    pub conflicts: Vec<PushConflict>,
    /// Latest server sequence number after this push.
    pub latest_seq: u64,
}

/// Response payload for `GET /api/v1/sync/pull`.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct PullResponse {
    /// Encrypted envelopes with `seq > since`, ordered by `seq` ascending.
    pub items: Vec<SyncEnvelope>,
    /// Highest `seq` present in this response (or `since` if empty).
    pub latest_seq: u64,
    /// Whether additional items remain on the server beyond this page.
    pub has_more: bool,
}

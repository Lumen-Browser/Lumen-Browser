//! Typed JSON payloads for all synchronized browser entity kinds.

use serde::{Deserialize, Serialize};
use uuid::Uuid;

use crate::protocol::SyncEntityKind;

/// Derives a deterministic UUIDv5 for entities identified by a natural key
/// (such as URLs, pref keys, origin+username, or extension IDs).
#[must_use]
pub fn deterministic_entity_uuid(kind: SyncEntityKind, natural_key: &str) -> Uuid {
    let input = format!("kestrel-sync:{}:{natural_key}", kind.as_str());
    Uuid::new_v5(&Uuid::NAMESPACE_URL, input.as_bytes())
}

/// Synced browsing history URL record.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct HistorySyncPayload {
    /// Visited URL.
    pub url: String,
    /// Page title.
    pub title: String,
    /// Total visit count.
    pub visit_count: i64,
    /// Typed visit count.
    pub typed_count: i64,
    /// Last visit timestamp in microseconds.
    pub last_visit_us: i64,
}

/// Synced bookmark or folder node.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct BookmarkSyncPayload {
    /// Stable bookmark GUID.
    pub guid: String,
    /// Optional parent folder GUID.
    pub parent_guid: Option<String>,
    /// `"url"` or `"folder"`.
    pub kind: String,
    /// Display title.
    pub title: String,
    /// Target URL if `kind == "url"`.
    pub url: Option<String>,
    /// Position within parent folder.
    pub position: i64,
    /// Creation timestamp in microseconds.
    pub date_added_us: i64,
    /// Modification timestamp in microseconds.
    pub date_modified_us: i64,
}

/// Synced saved login credential (stored inside the E2EE [`crate::protocol::SyncEnvelope`]).
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct PasswordSyncPayload {
    /// Canonical origin (e.g. `https://example.com`).
    pub origin: String,
    /// Optional form action origin.
    pub action_origin: Option<String>,
    /// Account username or email.
    pub username: String,
    /// Base64-encoded encrypted password bytes (or local vault ciphertext).
    pub password_enc_b64: String,
    /// Base64-encoded AEAD nonce.
    pub nonce_b64: String,
    /// Creation timestamp in microseconds.
    pub created_us: i64,
    /// Last-used timestamp in microseconds.
    pub last_used_us: Option<i64>,
    /// Usage counter.
    pub times_used: i64,
}

/// Synced browser workspace / Space.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct SpaceSyncPayload {
    /// Space UUID string.
    pub id: String,
    /// Space display name.
    pub name: String,
    /// Optional icon name or emoji.
    pub icon: Option<String>,
    /// Optional theme color hex.
    pub color: Option<String>,
    /// Ordering position.
    pub position: i64,
}

/// Synced tab group.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct TabGroupSyncPayload {
    /// Tab group UUID string.
    pub id: String,
    /// Optional parent space ID.
    pub space_id: Option<String>,
    /// Group title.
    pub title: String,
    /// Optional group color.
    pub color: Option<String>,
    /// Whether the group is collapsed.
    pub collapsed: bool,
    /// Ordering position.
    pub position: i64,
}

/// Synced open tab for cross-device handoff/restore.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct OpenTabSyncPayload {
    /// Tab UUID string.
    pub id: String,
    /// Originating device ID.
    pub device_id: String,
    /// Optional parent space ID.
    pub space_id: Option<String>,
    /// Optional parent tab group ID.
    pub group_id: Option<String>,
    /// Current tab URL.
    pub url: String,
    /// Current tab title.
    pub title: String,
    /// Whether the tab is pinned.
    pub pinned: bool,
    /// Ordering position.
    pub position: i64,
}

/// Synced browser theme configuration.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct ThemeSyncPayload {
    /// Theme UUID or slug.
    pub id: String,
    /// Theme display name.
    pub name: String,
    /// `"light"`, `"dark"`, or `"system"`.
    pub mode: String,
    /// Optional accent color hex.
    pub accent_color: Option<String>,
    /// Optional custom CSS overrides.
    pub custom_css: Option<String>,
    /// Optional new-tab wallpaper URL.
    pub wallpaper_url: Option<String>,
}

/// Synced browser preference entry.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct PrefSyncPayload {
    /// Preference key.
    pub key: String,
    /// JSON preference value.
    pub value: serde_json::Value,
}

/// Synced per-origin site setting.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct SiteSettingSyncPayload {
    /// Origin URL.
    pub origin: String,
    /// Setting key.
    pub key: String,
    /// Setting value.
    pub value: String,
}

/// Synced custom search engine.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct SearchEngineSyncPayload {
    /// Display name.
    pub name: String,
    /// Omnibox keyword.
    pub keyword: String,
    /// Search URL template (with `{searchTerms}`).
    pub url_template: String,
    /// Optional autocomplete suggest URL.
    pub suggest_url: Option<String>,
    /// Whether this is the default search engine.
    pub is_default: bool,
}

/// Synced installed extension state and settings.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct ExtensionSyncPayload {
    /// Extension identifier.
    pub id: String,
    /// Extension display name.
    pub name: String,
    /// Extension version string.
    pub version: String,
    /// Whether the extension is enabled.
    pub enabled: bool,
    /// Whether allowed in Incognito profiles.
    pub allow_in_incognito: bool,
    /// Raw MV3 `manifest.json` string.
    pub manifest_json: String,
    /// JSON-serialized extension settings/storage.
    pub settings: serde_json::Value,
}

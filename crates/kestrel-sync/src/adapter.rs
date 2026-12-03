//! SQLite-backed [`SyncDataSource`] adapter covering all browser entity kinds.

use std::sync::{Arc, Mutex};

use anyhow::Context;
use base64::{engine::general_purpose::STANDARD as B64, Engine as _};
use kestrel_storage::SyncRepo;
use rusqlite::{params, Connection, OptionalExtension};
use uuid::Uuid;

use crate::{
    engine::{SyncDataSource, SyncEntityPayload},
    entities::{
        deterministic_entity_uuid, BookmarkSyncPayload, ExtensionSyncPayload, HistorySyncPayload,
        OpenTabSyncPayload, PasswordSyncPayload, PrefSyncPayload, SearchEngineSyncPayload,
        SiteSettingSyncPayload, SpaceSyncPayload, TabGroupSyncPayload, ThemeSyncPayload,
    },
    protocol::SyncEntityKind,
};

/// Bridges `kestrel-storage` SQLite tables with [`crate::SyncEngine`].
pub struct SqliteSyncDataSource {
    conn: Arc<Mutex<Connection>>,
}

impl SqliteSyncDataSource {
    /// Creates a new [`SqliteSyncDataSource`] wrapping a shared SQLite connection.
    #[must_use]
    pub const fn new(conn: Arc<Mutex<Connection>>) -> Self {
        Self { conn }
    }

    fn keymap_key(kind: SyncEntityKind, id: &Uuid) -> String {
        format!("keymap:{}:{id}", kind.as_str())
    }

    fn enabled_key(kind: SyncEntityKind) -> String {
        format!("sync_enabled_{}", kind.as_str())
    }

    /// Returns whether syncing is enabled for `kind` (defaults to `true`).
    pub fn is_kind_enabled(&self, kind: SyncEntityKind) -> anyhow::Result<bool> {
        let guard = self
            .conn
            .lock()
            .map_err(|_| anyhow::anyhow!("db mutex poisoned"))?;
        let repo = SyncRepo::new(&guard);
        Ok(repo
            .get_meta(&Self::enabled_key(kind))?
            .map(|v| v != "false")
            .unwrap_or(true))
    }

    /// Enables or disables syncing for a specific [`SyncEntityKind`].
    pub fn set_kind_enabled(&self, kind: SyncEntityKind, enabled: bool) -> anyhow::Result<()> {
        let guard = self
            .conn
            .lock()
            .map_err(|_| anyhow::anyhow!("db mutex poisoned"))?;
        let repo = SyncRepo::new(&guard);
        repo.set_meta(
            &Self::enabled_key(kind),
            if enabled { "true" } else { "false" },
        )?;
        Ok(())
    }

    /// Records a local modification for an entity identified by `natural_key`
    /// (e.g., bookmark GUID, URL, pref key, `"origin\0username"`, space ID, extension ID).
    pub fn record_change(
        &self,
        kind: SyncEntityKind,
        natural_key: &str,
        updated_at_us: i64,
    ) -> anyhow::Result<Uuid> {
        let id = Uuid::parse_str(natural_key)
            .unwrap_or_else(|_| deterministic_entity_uuid(kind, natural_key));
        let guard = self
            .conn
            .lock()
            .map_err(|_| anyhow::anyhow!("db mutex poisoned"))?;
        let repo = SyncRepo::new(&guard);
        repo.set_meta(&Self::keymap_key(kind, &id), natural_key)?;
        repo.mark_dirty(&id.to_string(), kind.as_str(), updated_at_us)?;
        Ok(id)
    }

    /// Records a local deletion tombstone for an entity identified by `natural_key`.
    pub fn record_deletion(
        &self,
        kind: SyncEntityKind,
        natural_key: &str,
        updated_at_us: i64,
    ) -> anyhow::Result<Uuid> {
        let id = Uuid::parse_str(natural_key)
            .unwrap_or_else(|_| deterministic_entity_uuid(kind, natural_key));
        let guard = self
            .conn
            .lock()
            .map_err(|_| anyhow::anyhow!("db mutex poisoned"))?;
        let repo = SyncRepo::new(&guard);
        repo.set_meta(&Self::keymap_key(kind, &id), natural_key)?;
        repo.mark_deleted(&id.to_string(), kind.as_str(), updated_at_us)?;
        Ok(id)
    }

    fn serialize_entity(
        conn: &Connection,
        kind: SyncEntityKind,
        id: &Uuid,
    ) -> anyhow::Result<Option<Vec<u8>>> {
        let repo = SyncRepo::new(conn);
        let natural_key = repo
            .get_meta(&Self::keymap_key(kind, id))?
            .unwrap_or_else(|| id.to_string());

        match kind {
            SyncEntityKind::History => {
                let row: Option<(String, String, i64, i64, i64)> = conn
                    .query_row(
                        "SELECT url, title, visit_count, typed_count, last_visit_us FROM urls WHERE url = ?1",
                        params![natural_key],
                        |r| Ok((r.get(0)?, r.get(1)?, r.get(2)?, r.get(3)?, r.get(4)?)),
                    )
                    .optional()?;
                Ok(row
                    .map(|(url, title, visit_count, typed_count, last_visit_us)| {
                        serde_json::to_vec(&HistorySyncPayload {
                            url,
                            title,
                            visit_count,
                            typed_count,
                            last_visit_us,
                        })
                    })
                    .transpose()?)
            }
            SyncEntityKind::Bookmark => {
                let row = conn
                    .query_row(
                        "SELECT b.guid, p.guid, b.kind, b.title, b.url, b.position, b.date_added_us, b.date_modified_us
                         FROM bookmarks b
                         LEFT JOIN bookmarks p ON b.parent_id = p.id
                         WHERE b.guid = ?1",
                        params![natural_key],
                        |r| {
                            Ok(BookmarkSyncPayload {
                                guid: r.get(0)?,
                                parent_guid: r.get(1)?,
                                kind: r.get(2)?,
                                title: r.get(3)?,
                                url: r.get(4)?,
                                position: r.get(5)?,
                                date_added_us: r.get(6)?,
                                date_modified_us: r.get(7)?,
                            })
                        },
                    )
                    .optional()?;
                Ok(row.map(|p| serde_json::to_vec(&p)).transpose()?)
            }
            SyncEntityKind::Password => {
                let Some((origin, username)) = natural_key.split_once('\0') else {
                    return Ok(None);
                };
                let row = conn
                    .query_row(
                        "SELECT action_origin, password_enc, nonce, created_us, last_used_us, times_used
                         FROM logins WHERE origin = ?1 AND username = ?2",
                        params![origin, username],
                        |r| {
                            let enc: Vec<u8> = r.get(1)?;
                            let nonce: Vec<u8> = r.get(2)?;
                            Ok(PasswordSyncPayload {
                                origin: origin.to_owned(),
                                action_origin: r.get(0)?,
                                username: username.to_owned(),
                                password_enc_b64: B64.encode(enc),
                                nonce_b64: B64.encode(nonce),
                                created_us: r.get(3)?,
                                last_used_us: r.get(4)?,
                                times_used: r.get(5)?,
                            })
                        },
                    )
                    .optional()?;
                Ok(row.map(|p| serde_json::to_vec(&p)).transpose()?)
            }
            SyncEntityKind::Space => {
                let row = conn
                    .query_row(
                        "SELECT id, name, icon, color, position FROM spaces WHERE id = ?1",
                        params![natural_key],
                        |r| {
                            Ok(SpaceSyncPayload {
                                id: r.get(0)?,
                                name: r.get(1)?,
                                icon: r.get(2)?,
                                color: r.get(3)?,
                                position: r.get(4)?,
                            })
                        },
                    )
                    .optional()?;
                Ok(row.map(|p| serde_json::to_vec(&p)).transpose()?)
            }
            SyncEntityKind::TabGroup => {
                let row = conn
                    .query_row(
                        "SELECT id, space_id, title, color, collapsed, position FROM tab_groups WHERE id = ?1",
                        params![natural_key],
                        |r| {
                            Ok(TabGroupSyncPayload {
                                id: r.get(0)?,
                                space_id: r.get(1)?,
                                title: r.get(2)?,
                                color: r.get(3)?,
                                collapsed: r.get::<_, i32>(4)? != 0,
                                position: r.get(5)?,
                            })
                        },
                    )
                    .optional()?;
                Ok(row.map(|p| serde_json::to_vec(&p)).transpose()?)
            }
            SyncEntityKind::OpenTab => {
                let row = conn
                    .query_row(
                        "SELECT id, device_id, space_id, group_id, url, title, pinned, position FROM open_tabs WHERE id = ?1",
                        params![natural_key],
                        |r| {
                            Ok(OpenTabSyncPayload {
                                id: r.get(0)?,
                                device_id: r.get(1)?,
                                space_id: r.get(2)?,
                                group_id: r.get(3)?,
                                url: r.get(4)?,
                                title: r.get(5)?,
                                pinned: r.get::<_, i32>(6)? != 0,
                                position: r.get(7)?,
                            })
                        },
                    )
                    .optional()?;
                Ok(row.map(|p| serde_json::to_vec(&p)).transpose()?)
            }
            SyncEntityKind::Theme => {
                let row = conn
                    .query_row(
                        "SELECT id, name, mode, accent_color, custom_css, wallpaper_url FROM themes WHERE id = ?1",
                        params![natural_key],
                        |r| {
                            Ok(ThemeSyncPayload {
                                id: r.get(0)?,
                                name: r.get(1)?,
                                mode: r.get(2)?,
                                accent_color: r.get(3)?,
                                custom_css: r.get(4)?,
                                wallpaper_url: r.get(5)?,
                            })
                        },
                    )
                    .optional()?;
                Ok(row.map(|p| serde_json::to_vec(&p)).transpose()?)
            }
            SyncEntityKind::Pref => {
                let row: Option<String> = conn
                    .query_row(
                        "SELECT value FROM prefs WHERE key = ?1",
                        params![natural_key],
                        |r| r.get(0),
                    )
                    .optional()?;
                Ok(row
                    .map(|raw| {
                        let value: serde_json::Value = serde_json::from_str(&raw)?;
                        serde_json::to_vec(&PrefSyncPayload {
                            key: natural_key,
                            value,
                        })
                    })
                    .transpose()?)
            }
            SyncEntityKind::SiteSetting => {
                let Some((origin, key)) = natural_key.split_once('\0') else {
                    return Ok(None);
                };
                let row: Option<String> = conn
                    .query_row(
                        "SELECT value FROM site_settings WHERE origin = ?1 AND key = ?2",
                        params![origin, key],
                        |r| r.get(0),
                    )
                    .optional()?;
                Ok(row
                    .map(|value| {
                        serde_json::to_vec(&SiteSettingSyncPayload {
                            origin: origin.to_owned(),
                            key: key.to_owned(),
                            value,
                        })
                    })
                    .transpose()?)
            }
            SyncEntityKind::SearchEngine => {
                let row: Option<(String, String, String, Option<String>, i32)> = conn
                    .query_row(
                        "SELECT name, keyword, url_template, suggest_url, is_default FROM search_engines WHERE keyword = ?1",
                        params![natural_key],
                        |r| Ok((r.get(0)?, r.get(1)?, r.get(2)?, r.get(3)?, r.get(4)?)),
                    )
                    .optional()?;
                Ok(row
                    .map(|(name, keyword, url_template, suggest_url, is_default)| {
                        serde_json::to_vec(&SearchEngineSyncPayload {
                            name,
                            keyword,
                            url_template,
                            suggest_url,
                            is_default: is_default != 0,
                        })
                    })
                    .transpose()?)
            }
            SyncEntityKind::Extension => {
                let row: Option<(String, String, String, i32, i32, String, String)> = conn
                    .query_row(
                        "SELECT id, name, version, enabled, allow_in_incognito, manifest_json, settings_json
                         FROM extensions_sync WHERE id = ?1",
                        params![natural_key],
                        |r| Ok((r.get(0)?, r.get(1)?, r.get(2)?, r.get(3)?, r.get(4)?, r.get(5)?, r.get(6)?)),
                    )
                    .optional()?;
                Ok(row
                    .map(
                        |(
                            id,
                            name,
                            version,
                            enabled,
                            allow_in_incognito,
                            manifest_json,
                            settings_json,
                        )| {
                            let settings: serde_json::Value = serde_json::from_str(&settings_json)?;
                            serde_json::to_vec(&ExtensionSyncPayload {
                                id,
                                name,
                                version,
                                enabled: enabled != 0,
                                allow_in_incognito: allow_in_incognito != 0,
                                manifest_json,
                                settings,
                            })
                        },
                    )
                    .transpose()?)
            }
        }
    }

    fn apply_one(conn: &Connection, item: &SyncEntityPayload) -> anyhow::Result<()> {
        let repo = SyncRepo::new(conn);
        let id_str = item.id.to_string();

        // LWW check: if local state is newer, keep local and skip remote overwrite.
        if let Some(local) = repo.get_state(&id_str, item.kind.as_str())? {
            if local.updated_at_us > item.updated_at_us {
                return Ok(());
            }
        }

        if item.deleted {
            let natural_key = repo
                .get_meta(&Self::keymap_key(item.kind, &item.id))?
                .unwrap_or_else(|| id_str.clone());
            Self::delete_local(conn, item.kind, &natural_key)?;
            repo.mark_synced(
                &id_str,
                item.kind.as_str(),
                item.server_seq,
                item.updated_at_us,
                true,
            )?;
            return Ok(());
        }

        let natural_key = match item.kind {
            SyncEntityKind::History => {
                let p: HistorySyncPayload = serde_json::from_slice(&item.plaintext)?;
                conn.execute(
                    "INSERT INTO urls (url, title, visit_count, typed_count, last_visit_us, hidden)
                     VALUES (?1, ?2, ?3, ?4, ?5, 0)
                     ON CONFLICT(url) DO UPDATE SET
                         title = excluded.title,
                         visit_count = MAX(urls.visit_count, excluded.visit_count),
                         typed_count = MAX(urls.typed_count, excluded.typed_count),
                         last_visit_us = MAX(urls.last_visit_us, excluded.last_visit_us)",
                    params![
                        p.url,
                        p.title,
                        p.visit_count,
                        p.typed_count,
                        p.last_visit_us
                    ],
                )?;
                p.url
            }
            SyncEntityKind::Bookmark => {
                let p: BookmarkSyncPayload = serde_json::from_slice(&item.plaintext)?;
                let parent_id: Option<i64> = if let Some(ref pg) = p.parent_guid {
                    conn.query_row(
                        "SELECT id FROM bookmarks WHERE guid = ?1",
                        params![pg],
                        |r| r.get(0),
                    )
                    .optional()?
                } else {
                    None
                };
                conn.execute(
                    "INSERT INTO bookmarks (guid, parent_id, kind, title, url, position, date_added_us, date_modified_us)
                     VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8)
                     ON CONFLICT(guid) DO UPDATE SET
                         parent_id = excluded.parent_id,
                         kind = excluded.kind,
                         title = excluded.title,
                         url = excluded.url,
                         position = excluded.position,
                         date_modified_us = excluded.date_modified_us",
                    params![p.guid, parent_id, p.kind, p.title, p.url, p.position, p.date_added_us, p.date_modified_us],
                )?;
                p.guid
            }
            SyncEntityKind::Password => {
                let p: PasswordSyncPayload = serde_json::from_slice(&item.plaintext)?;
                let enc = B64.decode(&p.password_enc_b64)?;
                let nonce = B64.decode(&p.nonce_b64)?;
                conn.execute(
                    "INSERT INTO logins (origin, action_origin, username, password_enc, nonce, created_us, last_used_us, times_used)
                     VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8)
                     ON CONFLICT(origin, username) DO UPDATE SET
                         action_origin = excluded.action_origin,
                         password_enc = excluded.password_enc,
                         nonce = excluded.nonce,
                         last_used_us = excluded.last_used_us,
                         times_used = MAX(logins.times_used, excluded.times_used)",
                    params![p.origin, p.action_origin, p.username, enc, nonce, p.created_us, p.last_used_us, p.times_used],
                )?;
                format!("{}\0{}", p.origin, p.username)
            }
            SyncEntityKind::Space => {
                let p: SpaceSyncPayload = serde_json::from_slice(&item.plaintext)?;
                conn.execute(
                    "INSERT INTO spaces (id, name, icon, color, position, updated_at_us)
                     VALUES (?1, ?2, ?3, ?4, ?5, ?6)
                     ON CONFLICT(id) DO UPDATE SET
                         name = excluded.name,
                         icon = excluded.icon,
                         color = excluded.color,
                         position = excluded.position,
                         updated_at_us = excluded.updated_at_us",
                    params![
                        p.id,
                        p.name,
                        p.icon,
                        p.color,
                        p.position,
                        item.updated_at_us
                    ],
                )?;
                p.id
            }
            SyncEntityKind::TabGroup => {
                let p: TabGroupSyncPayload = serde_json::from_slice(&item.plaintext)?;
                conn.execute(
                    "INSERT INTO tab_groups (id, space_id, title, color, collapsed, position, updated_at_us)
                     VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7)
                     ON CONFLICT(id) DO UPDATE SET
                         space_id = excluded.space_id,
                         title = excluded.title,
                         color = excluded.color,
                         collapsed = excluded.collapsed,
                         position = excluded.position,
                         updated_at_us = excluded.updated_at_us",
                    params![p.id, p.space_id, p.title, p.color, i32::from(p.collapsed), p.position, item.updated_at_us],
                )?;
                p.id
            }
            SyncEntityKind::OpenTab => {
                let p: OpenTabSyncPayload = serde_json::from_slice(&item.plaintext)?;
                conn.execute(
                    "INSERT INTO open_tabs (id, device_id, space_id, group_id, url, title, pinned, position, updated_at_us)
                     VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9)
                     ON CONFLICT(id) DO UPDATE SET
                         device_id = excluded.device_id,
                         space_id = excluded.space_id,
                         group_id = excluded.group_id,
                         url = excluded.url,
                         title = excluded.title,
                         pinned = excluded.pinned,
                         position = excluded.position,
                         updated_at_us = excluded.updated_at_us",
                    params![p.id, p.device_id, p.space_id, p.group_id, p.url, p.title, i32::from(p.pinned), p.position, item.updated_at_us],
                )?;
                p.id
            }
            SyncEntityKind::Theme => {
                let p: ThemeSyncPayload = serde_json::from_slice(&item.plaintext)?;
                conn.execute(
                    "INSERT INTO themes (id, name, mode, accent_color, custom_css, wallpaper_url, updated_at_us)
                     VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7)
                     ON CONFLICT(id) DO UPDATE SET
                         name = excluded.name,
                         mode = excluded.mode,
                         accent_color = excluded.accent_color,
                         custom_css = excluded.custom_css,
                         wallpaper_url = excluded.wallpaper_url,
                         updated_at_us = excluded.updated_at_us",
                    params![p.id, p.name, p.mode, p.accent_color, p.custom_css, p.wallpaper_url, item.updated_at_us],
                )?;
                p.id
            }
            SyncEntityKind::Pref => {
                let p: PrefSyncPayload = serde_json::from_slice(&item.plaintext)?;
                let val_str = serde_json::to_string(&p.value)?;
                conn.execute(
                    "INSERT INTO prefs (key, value) VALUES (?1, ?2)
                     ON CONFLICT(key) DO UPDATE SET value = excluded.value",
                    params![p.key, val_str],
                )?;
                p.key
            }
            SyncEntityKind::SiteSetting => {
                let p: SiteSettingSyncPayload = serde_json::from_slice(&item.plaintext)?;
                conn.execute(
                    "INSERT INTO site_settings (origin, key, value) VALUES (?1, ?2, ?3)
                     ON CONFLICT(origin, key) DO UPDATE SET value = excluded.value",
                    params![p.origin, p.key, p.value],
                )?;
                format!("{}\0{}", p.origin, p.key)
            }
            SyncEntityKind::SearchEngine => {
                let p: SearchEngineSyncPayload = serde_json::from_slice(&item.plaintext)?;
                conn.execute(
                    "INSERT INTO search_engines (name, keyword, url_template, suggest_url, is_default)
                     VALUES (?1, ?2, ?3, ?4, ?5)
                     ON CONFLICT(keyword) DO UPDATE SET
                         name = excluded.name,
                         url_template = excluded.url_template,
                         suggest_url = excluded.suggest_url,
                         is_default = excluded.is_default",
                    params![p.name, p.keyword, p.url_template, p.suggest_url, i32::from(p.is_default)],
                )?;
                p.keyword
            }
            SyncEntityKind::Extension => {
                let p: ExtensionSyncPayload = serde_json::from_slice(&item.plaintext)?;
                let settings_json = serde_json::to_string(&p.settings)?;
                conn.execute(
                    "INSERT INTO extensions_sync (id, name, version, enabled, allow_in_incognito, manifest_json, settings_json, updated_at_us)
                     VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8)
                     ON CONFLICT(id) DO UPDATE SET
                         name = excluded.name,
                         version = excluded.version,
                         enabled = excluded.enabled,
                         allow_in_incognito = excluded.allow_in_incognito,
                         manifest_json = excluded.manifest_json,
                         settings_json = excluded.settings_json,
                         updated_at_us = excluded.updated_at_us",
                    params![
                        p.id,
                        p.name,
                        p.version,
                        i32::from(p.enabled),
                        i32::from(p.allow_in_incognito),
                        p.manifest_json,
                        settings_json,
                        item.updated_at_us
                    ],
                )?;
                p.id
            }
        };

        repo.set_meta(&Self::keymap_key(item.kind, &item.id), &natural_key)?;
        repo.mark_synced(
            &id_str,
            item.kind.as_str(),
            item.server_seq,
            item.updated_at_us,
            false,
        )?;
        Ok(())
    }

    fn delete_local(conn: &Connection, kind: SyncEntityKind, key: &str) -> anyhow::Result<()> {
        match kind {
            SyncEntityKind::History => {
                conn.execute("DELETE FROM urls WHERE url = ?1", params![key])?;
            }
            SyncEntityKind::Bookmark => {
                conn.execute("DELETE FROM bookmarks WHERE guid = ?1", params![key])?;
            }
            SyncEntityKind::Password => {
                if let Some((origin, username)) = key.split_once('\0') {
                    conn.execute(
                        "DELETE FROM logins WHERE origin = ?1 AND username = ?2",
                        params![origin, username],
                    )?;
                }
            }
            SyncEntityKind::Space => {
                conn.execute("DELETE FROM spaces WHERE id = ?1", params![key])?;
            }
            SyncEntityKind::TabGroup => {
                conn.execute("DELETE FROM tab_groups WHERE id = ?1", params![key])?;
            }
            SyncEntityKind::OpenTab => {
                conn.execute("DELETE FROM open_tabs WHERE id = ?1", params![key])?;
            }
            SyncEntityKind::Theme => {
                conn.execute("DELETE FROM themes WHERE id = ?1", params![key])?;
            }
            SyncEntityKind::Pref => {
                conn.execute("DELETE FROM prefs WHERE key = ?1", params![key])?;
            }
            SyncEntityKind::SiteSetting => {
                if let Some((origin, k)) = key.split_once('\0') {
                    conn.execute(
                        "DELETE FROM site_settings WHERE origin = ?1 AND key = ?2",
                        params![origin, k],
                    )?;
                }
            }
            SyncEntityKind::SearchEngine => {
                conn.execute(
                    "DELETE FROM search_engines WHERE keyword = ?1",
                    params![key],
                )?;
            }
            SyncEntityKind::Extension => {
                conn.execute("DELETE FROM extensions_sync WHERE id = ?1", params![key])?;
            }
        }
        Ok(())
    }
}

impl SyncDataSource for SqliteSyncDataSource {
    fn collect_dirty(&self, limit: usize) -> anyhow::Result<Vec<SyncEntityPayload>> {
        let guard = self
            .conn
            .lock()
            .map_err(|_| anyhow::anyhow!("db mutex poisoned"))?;
        let repo = SyncRepo::new(&guard);
        let dirty_rows = repo.list_dirty(limit)?;
        let mut out = Vec::with_capacity(dirty_rows.len());

        for row in dirty_rows {
            let Some(kind) = SyncEntityKind::from_str_name(&row.kind) else {
                continue;
            };
            let enabled = repo
                .get_meta(&Self::enabled_key(kind))?
                .map(|v| v != "false")
                .unwrap_or(true);
            if !enabled {
                continue;
            }

            let id = Uuid::parse_str(&row.entity_id)
                .with_context(|| format!("invalid sync_state uuid: {}", row.entity_id))?;

            let plaintext = if row.deleted {
                Vec::new()
            } else {
                match Self::serialize_entity(&guard, kind, &id)? {
                    Some(bytes) => bytes,
                    None => continue,
                }
            };

            out.push(SyncEntityPayload {
                id,
                kind,
                server_seq: row.server_seq,
                updated_at_us: row.updated_at_us,
                deleted: row.deleted,
                plaintext,
            });
        }

        Ok(out)
    }

    fn apply_remote(&self, items: Vec<SyncEntityPayload>) -> anyhow::Result<()> {
        let guard = self
            .conn
            .lock()
            .map_err(|_| anyhow::anyhow!("db mutex poisoned"))?;
        for item in &items {
            Self::apply_one(&guard, item)?;
        }
        Ok(())
    }

    fn mark_pushed(
        &self,
        accepted: &[(Uuid, SyncEntityKind, u64, i64, bool)],
    ) -> anyhow::Result<()> {
        let guard = self
            .conn
            .lock()
            .map_err(|_| anyhow::anyhow!("db mutex poisoned"))?;
        let repo = SyncRepo::new(&guard);
        for (id, kind, seq, updated_at_us, deleted) in accepted {
            repo.mark_synced(
                &id.to_string(),
                kind.as_str(),
                *seq,
                *updated_at_us,
                *deleted,
            )?;
        }
        Ok(())
    }

    fn last_pull_seq(&self) -> anyhow::Result<u64> {
        let guard = self
            .conn
            .lock()
            .map_err(|_| anyhow::anyhow!("db mutex poisoned"))?;
        Ok(SyncRepo::new(&guard).last_pull_seq()?)
    }

    fn set_last_pull_seq(&self, seq: u64) -> anyhow::Result<()> {
        let guard = self
            .conn
            .lock()
            .map_err(|_| anyhow::anyhow!("db mutex poisoned"))?;
        Ok(SyncRepo::new(&guard).set_last_pull_seq(seq)?)
    }

    fn reset_sync_state(&self) -> anyhow::Result<()> {
        let guard = self
            .conn
            .lock()
            .map_err(|_| anyhow::anyhow!("db mutex poisoned"))?;
        Ok(SyncRepo::new(&guard).reset_all()?)
    }
}

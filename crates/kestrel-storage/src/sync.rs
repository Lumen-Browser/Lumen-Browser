//! Local synchronization metadata, dirty tracking, and tombstone repository.

use rusqlite::{params, Connection, OptionalExtension};

use crate::db::StorageError;

/// A local entity's sync tracking record.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SyncStateRecord {
    /// Stable entity UUID string.
    pub entity_id: String,
    /// Canonical entity kind string (e.g. `"bookmark"`, `"password"`).
    pub kind: String,
    /// Last known server sequence number (`0` if never pushed).
    pub server_seq: u64,
    /// Last local or remote modification timestamp in microseconds.
    pub updated_at_us: i64,
    /// Whether this entity is a deletion tombstone.
    pub deleted: bool,
    /// Whether local changes are pending push to the server.
    pub dirty: bool,
}

/// Repository for `sync_meta` and `sync_state` tables.
pub struct SyncRepo<'a> {
    conn: &'a Connection,
}

impl<'a> SyncRepo<'a> {
    /// Creates a new [`SyncRepo`] borrowing `conn`.
    #[must_use]
    pub const fn new(conn: &'a Connection) -> Self {
        Self { conn }
    }

    /// Reads a metadata value from `sync_meta`.
    pub fn get_meta(&self, key: &str) -> Result<Option<String>, StorageError> {
        let val = self
            .conn
            .query_row(
                "SELECT value FROM sync_meta WHERE key = ?1",
                params![key],
                |r| r.get(0),
            )
            .optional()?;
        Ok(val)
    }

    /// Writes or updates a metadata value in `sync_meta`.
    pub fn set_meta(&self, key: &str, value: &str) -> Result<(), StorageError> {
        self.conn.execute(
            "INSERT INTO sync_meta (key, value) VALUES (?1, ?2)
             ON CONFLICT(key) DO UPDATE SET value = excluded.value",
            params![key, value],
        )?;
        Ok(())
    }

    /// Removes a metadata key from `sync_meta`.
    pub fn delete_meta(&self, key: &str) -> Result<(), StorageError> {
        self.conn
            .execute("DELETE FROM sync_meta WHERE key = ?1", params![key])?;
        Ok(())
    }

    /// Returns the last pulled server sequence number (defaults to `0`).
    pub fn last_pull_seq(&self) -> Result<u64, StorageError> {
        let val = self.get_meta("last_pull_seq")?;
        Ok(val.and_then(|s| s.parse::<u64>().ok()).unwrap_or(0))
    }

    /// Updates the last pulled server sequence number.
    pub fn set_last_pull_seq(&self, seq: u64) -> Result<(), StorageError> {
        self.set_meta("last_pull_seq", &seq.to_string())
    }

    /// Marks an entity as locally modified and pending push.
    pub fn mark_dirty(
        &self,
        entity_id: &str,
        kind: &str,
        updated_at_us: i64,
    ) -> Result<(), StorageError> {
        self.conn.execute(
            "INSERT INTO sync_state (entity_id, kind, server_seq, updated_at_us, deleted, dirty)
             VALUES (?1, ?2, 0, ?3, 0, 1)
             ON CONFLICT(entity_id, kind) DO UPDATE SET
                 updated_at_us = excluded.updated_at_us,
                 deleted = 0,
                 dirty = 1",
            params![entity_id, kind, updated_at_us],
        )?;
        Ok(())
    }

    /// Marks an entity as locally deleted (tombstone) and pending push.
    pub fn mark_deleted(
        &self,
        entity_id: &str,
        kind: &str,
        updated_at_us: i64,
    ) -> Result<(), StorageError> {
        self.conn.execute(
            "INSERT INTO sync_state (entity_id, kind, server_seq, updated_at_us, deleted, dirty)
             VALUES (?1, ?2, 0, ?3, 1, 1)
             ON CONFLICT(entity_id, kind) DO UPDATE SET
                 updated_at_us = excluded.updated_at_us,
                 deleted = 1,
                 dirty = 1",
            params![entity_id, kind, updated_at_us],
        )?;
        Ok(())
    }

    /// Lists up to `limit` dirty entities waiting to be pushed.
    pub fn list_dirty(&self, limit: usize) -> Result<Vec<SyncStateRecord>, StorageError> {
        let mut stmt = self.conn.prepare(
            "SELECT entity_id, kind, server_seq, updated_at_us, deleted, dirty
             FROM sync_state
             WHERE dirty = 1
             ORDER BY updated_at_us ASC
             LIMIT ?1",
        )?;

        let rows = stmt.query_map(params![limit as i64], |r| {
            Ok(SyncStateRecord {
                entity_id: r.get(0)?,
                kind: r.get(1)?,
                server_seq: r.get::<_, i64>(2)? as u64,
                updated_at_us: r.get(3)?,
                deleted: r.get::<_, i32>(4)? != 0,
                dirty: r.get::<_, i32>(5)? != 0,
            })
        })?;

        let mut out = Vec::new();
        for row in rows {
            out.push(row?);
        }
        Ok(out)
    }

    /// Marks an entity as synced with the server at `server_seq`.
    pub fn mark_synced(
        &self,
        entity_id: &str,
        kind: &str,
        server_seq: u64,
        updated_at_us: i64,
        deleted: bool,
    ) -> Result<(), StorageError> {
        self.conn.execute(
            "INSERT INTO sync_state (entity_id, kind, server_seq, updated_at_us, deleted, dirty)
             VALUES (?1, ?2, ?3, ?4, ?5, 0)
             ON CONFLICT(entity_id, kind) DO UPDATE SET
                 server_seq = excluded.server_seq,
                 updated_at_us = excluded.updated_at_us,
                 deleted = excluded.deleted,
                 dirty = 0",
            params![
                entity_id,
                kind,
                server_seq as i64,
                updated_at_us,
                i32::from(deleted)
            ],
        )?;
        Ok(())
    }

    /// Looks up the sync state for a specific entity.
    pub fn get_state(
        &self,
        entity_id: &str,
        kind: &str,
    ) -> Result<Option<SyncStateRecord>, StorageError> {
        let row = self
            .conn
            .query_row(
                "SELECT entity_id, kind, server_seq, updated_at_us, deleted, dirty
                 FROM sync_state
                 WHERE entity_id = ?1 AND kind = ?2",
                params![entity_id, kind],
                |r| {
                    Ok(SyncStateRecord {
                        entity_id: r.get(0)?,
                        kind: r.get(1)?,
                        server_seq: r.get::<_, i64>(2)? as u64,
                        updated_at_us: r.get(3)?,
                        deleted: r.get::<_, i32>(4)? != 0,
                        dirty: r.get::<_, i32>(5)? != 0,
                    })
                },
            )
            .optional()?;
        Ok(row)
    }

    /// Clears all sync metadata and state (e.g., when disconnecting/resetting sync).
    pub fn reset_all(&self) -> Result<(), StorageError> {
        self.conn
            .execute_batch("DELETE FROM sync_meta; DELETE FROM sync_state;")?;
        Ok(())
    }
}

//! Preferences, per-site settings, and clear-browsing-data operations.

use crate::db::{now_us, StorageError};
use crate::history::HistoryRepo;
use rusqlite::{params, Connection, OptionalExtension};
use serde_json::Value;

/// Typed preferences repository (`prefs` table).
pub struct PrefsRepo<'a> {
    conn: &'a Connection,
}

impl<'a> PrefsRepo<'a> {
    /// Creates a [`PrefsRepo`] wrapping `conn`.
    pub fn new(conn: &'a Connection) -> Self {
        Self { conn }
    }

    /// Gets a JSON preference value by `key`.
    pub fn get(&self, key: &str) -> Result<Option<Value>, StorageError> {
        let raw: Option<String> = self
            .conn
            .query_row("SELECT value FROM prefs WHERE key = ?1", [key], |r| {
                r.get(0)
            })
            .optional()?;
        match raw {
            Some(s) => Ok(Some(serde_json::from_str(&s)?)),
            None => Ok(None),
        }
    }

    /// Sets a JSON preference value for `key`.
    pub fn set(&self, key: &str, value: &Value) -> Result<(), StorageError> {
        let serialized = serde_json::to_string(value)?;
        self.conn.execute(
            "INSERT INTO prefs (key, value) VALUES (?1, ?2)
             ON CONFLICT(key) DO UPDATE SET value = excluded.value",
            params![key, serialized],
        )?;
        Ok(())
    }
}

/// Per-origin site settings repository (`site_settings` table).
pub struct SiteSettingsRepo<'a> {
    conn: &'a Connection,
}

impl<'a> SiteSettingsRepo<'a> {
    /// Creates a [`SiteSettingsRepo`] wrapping `conn`.
    pub fn new(conn: &'a Connection) -> Self {
        Self { conn }
    }

    /// Gets a setting for `origin` and `key`.
    pub fn get(&self, origin: &str, key: &str) -> Result<Option<String>, StorageError> {
        let val = self
            .conn
            .query_row(
                "SELECT value FROM site_settings WHERE origin = ?1 AND key = ?2",
                params![origin, key],
                |r| r.get(0),
            )
            .optional()?;
        Ok(val)
    }

    /// Sets a setting for `origin` and `key`.
    pub fn set(&self, origin: &str, key: &str, value: &str) -> Result<(), StorageError> {
        self.conn.execute(
            "INSERT INTO site_settings (origin, key, value) VALUES (?1, ?2, ?3)
             ON CONFLICT(origin, key) DO UPDATE SET value = excluded.value",
            params![origin, key, value],
        )?;
        Ok(())
    }
}

/// Options for clearing browsing data in a time range.
#[derive(Debug, Clone, Copy, Default)]
pub struct ClearDataOptions {
    /// Clear browsing history.
    pub history: bool,
    /// Clear cached favicons.
    pub favicons: bool,
    /// Clear per-site settings.
    pub site_settings: bool,
    /// Start of range (microseconds); `0` clears from the beginning of time.
    pub from_us: i64,
}

/// Clears selected browsing data types from `conn`.
pub fn clear_browsing_data(conn: &Connection, opts: ClearDataOptions) -> Result<(), StorageError> {
    if opts.history {
        HistoryRepo::new(conn).delete_range(opts.from_us, now_us())?;
    }
    if opts.favicons {
        conn.execute(
            "DELETE FROM favicons WHERE updated_us >= ?1",
            [opts.from_us],
        )?;
    }
    if opts.site_settings {
        conn.execute("DELETE FROM site_settings", [])?;
    }
    Ok(())
}

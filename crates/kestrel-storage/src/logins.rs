//! Encrypted login/password repository (`logins` and `login_blocklist` tables).

use crate::db::{now_us, StorageError};
use rusqlite::{params, Connection, OptionalExtension};

/// Encrypted login record stored in SQLite.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct StoredLogin {
    /// Row ID.
    pub id: i64,
    /// Canonical origin (e.g. `https://example.com`).
    pub origin: String,
    /// Optional form action origin.
    pub action_origin: Option<String>,
    /// Account username or email.
    pub username: String,
    /// AES-256-GCM ciphertext + tag.
    pub password_enc: Vec<u8>,
    /// 12-byte AEAD nonce.
    pub nonce: Vec<u8>,
    /// Creation timestamp in microseconds.
    pub created_us: i64,
    /// Last-used timestamp in microseconds.
    pub last_used_us: Option<i64>,
    /// Number of times autofilled.
    pub times_used: i64,
}

/// Repository for saved logins and never-save blocklist (`logins`, `login_blocklist`).
pub struct LoginsRepo<'a> {
    conn: &'a Connection,
}

impl<'a> LoginsRepo<'a> {
    /// Creates a [`LoginsRepo`] wrapping `conn`.
    pub fn new(conn: &'a Connection) -> Self {
        Self { conn }
    }

    /// Inserts or updates a saved login for `(origin, username)`.
    pub fn save(
        &self,
        origin: &str,
        action_origin: Option<&str>,
        username: &str,
        password_enc: &[u8],
        nonce: &[u8],
    ) -> Result<(), StorageError> {
        let now = now_us();
        self.conn.execute(
            "INSERT INTO logins (origin, action_origin, username, password_enc, nonce, created_us, last_used_us, times_used)
             VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?6, 1)
             ON CONFLICT(origin, username) DO UPDATE SET
               action_origin = excluded.action_origin,
               password_enc = excluded.password_enc,
               nonce = excluded.nonce,
               last_used_us = excluded.last_used_us,
               times_used = logins.times_used + 1",
            params![origin, action_origin, username, password_enc, nonce, now],
        )?;
        Ok(())
    }

    /// Returns all saved logins for `origin`, most recently used first.
    pub fn list_for_origin(&self, origin: &str) -> Result<Vec<StoredLogin>, StorageError> {
        let mut stmt = self.conn.prepare(
            "SELECT id, origin, action_origin, username, password_enc, nonce, created_us, last_used_us, times_used
             FROM logins WHERE origin = ?1
             ORDER BY COALESCE(last_used_us, created_us) DESC",
        )?;
        let rows = stmt
            .query_map([origin], |r| {
                Ok(StoredLogin {
                    id: r.get(0)?,
                    origin: r.get(1)?,
                    action_origin: r.get(2)?,
                    username: r.get(3)?,
                    password_enc: r.get(4)?,
                    nonce: r.get(5)?,
                    created_us: r.get(6)?,
                    last_used_us: r.get(7)?,
                    times_used: r.get(8)?,
                })
            })?
            .collect::<Result<Vec<_>, _>>()?;
        Ok(rows)
    }

    /// Lists all saved logins across all origins.
    pub fn list_all(&self) -> Result<Vec<StoredLogin>, StorageError> {
        let mut stmt = self.conn.prepare(
            "SELECT id, origin, action_origin, username, password_enc, nonce, created_us, last_used_us, times_used
             FROM logins ORDER BY origin ASC, username ASC",
        )?;
        let rows = stmt
            .query_map([], |r| {
                Ok(StoredLogin {
                    id: r.get(0)?,
                    origin: r.get(1)?,
                    action_origin: r.get(2)?,
                    username: r.get(3)?,
                    password_enc: r.get(4)?,
                    nonce: r.get(5)?,
                    created_us: r.get(6)?,
                    last_used_us: r.get(7)?,
                    times_used: r.get(8)?,
                })
            })?
            .collect::<Result<Vec<_>, _>>()?;
        Ok(rows)
    }

    /// Deletes a saved login by `id`.
    pub fn delete(&self, id: i64) -> Result<(), StorageError> {
        self.conn
            .execute("DELETE FROM logins WHERE id = ?1", [id])?;
        Ok(())
    }

    /// Adds `origin` to the never-save password blocklist.
    pub fn add_blocklist(&self, origin: &str) -> Result<(), StorageError> {
        self.conn.execute(
            "INSERT OR IGNORE INTO login_blocklist (origin) VALUES (?1)",
            [origin],
        )?;
        Ok(())
    }

    /// Checks whether `origin` is in the never-save blocklist.
    pub fn is_blocklisted(&self, origin: &str) -> Result<bool, StorageError> {
        let found: Option<String> = self
            .conn
            .query_row(
                "SELECT origin FROM login_blocklist WHERE origin = ?1",
                [origin],
                |r| r.get(0),
            )
            .optional()?;
        Ok(found.is_some())
    }
}

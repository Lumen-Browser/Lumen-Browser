//! SQLite connection management, WAL setup, migrations, and integrity checks.

use rusqlite::Connection;
use std::path::Path;
use std::time::{SystemTime, UNIX_EPOCH};

/// Errors returned by `kestrel-storage`.
#[derive(Debug, thiserror::Error)]
pub enum StorageError {
    /// Underlying SQLite error.
    #[error("sqlite error: {0}")]
    Sqlite(#[from] rusqlite::Error),
    /// JSON serialization error.
    #[error("json error: {0}")]
    Json(#[from] serde_json::Error),
    /// Database integrity check failed.
    #[error("database integrity check failed: {0}")]
    Corruption(String),
}

/// Embedded SQL migrations in order.
const MIGRATIONS: &[(i64, &str)] = &[
    (1, include_str!("../migrations/0001_core.sql")),
    (2, include_str!("../migrations/0002_passwords.sql")),
    (3, include_str!("../migrations/0003_sync.sql")),
    (
        4,
        include_str!("../migrations/0004_spaces_themes_extensions.sql"),
    ),
];

/// Returns current UNIX timestamp in microseconds.
pub fn now_us() -> i64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_micros() as i64)
        .unwrap_or(0)
}

/// Opens a SQLite database at `path` (creating parent dirs) and runs migrations.
pub fn open_db(path: &Path) -> Result<Connection, StorageError> {
    if let Some(parent) = path.parent() {
        let _ = std::fs::create_dir_all(parent);
    }
    let conn = Connection::open(path)?;
    init_connection(&conn)?;
    Ok(conn)
}

/// Opens an in-memory SQLite database (useful for tests or ephemeral state) and runs migrations.
pub fn open_in_memory() -> Result<Connection, StorageError> {
    let conn = Connection::open_in_memory()?;
    init_connection(&conn)?;
    Ok(conn)
}

fn init_connection(conn: &Connection) -> Result<(), StorageError> {
    conn.execute_batch("PRAGMA foreign_keys = ON; PRAGMA journal_mode = WAL;")?;
    conn.execute(
        "CREATE TABLE IF NOT EXISTS _migrations (version INTEGER PRIMARY KEY, applied_us INTEGER NOT NULL)",
        [],
    )?;

    for &(version, sql) in MIGRATIONS {
        let already: i64 = conn.query_row(
            "SELECT COUNT(*) FROM _migrations WHERE version = ?1",
            [version],
            |r| r.get(0),
        )?;
        if already == 0 {
            conn.execute_batch(sql)?;
            conn.execute(
                "INSERT INTO _migrations (version, applied_us) VALUES (?1, ?2)",
                [version, now_us()],
            )?;
        }
    }
    Ok(())
}

/// Runs `PRAGMA quick_check` to verify database integrity.
pub fn check_integrity(conn: &Connection) -> Result<(), StorageError> {
    let res: String = conn.query_row("PRAGMA quick_check", [], |r| r.get(0))?;
    if res.eq_ignore_ascii_case("ok") {
        Ok(())
    } else {
        Err(StorageError::Corruption(res))
    }
}

//! History repository with visit recording, frecency ranking, and range deletion.

use crate::db::StorageError;
use rusqlite::{params, Connection};
use serde::{Deserialize, Serialize};

/// A history entry returned from queries.
#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct HistoryEntry {
    /// URL string.
    pub url: String,
    /// Page title.
    pub title: String,
    /// Total visit count.
    pub visit_count: i64,
    /// Last visit timestamp in microseconds.
    pub last_visit_us: i64,
    /// Computed frecency score.
    pub frecency: f64,
}

/// Computes a frecency score blending visit count, typed count, and recency.
pub fn compute_frecency(visit_count: i64, typed_count: i64, age_hours: f64) -> f64 {
    let base = (visit_count as f64) + (typed_count as f64) * 2.0;
    let recency_weight = if age_hours < 4.0 {
        4.0
    } else if age_hours < 24.0 {
        2.5
    } else if age_hours < 24.0 * 7.0 {
        1.5
    } else {
        0.5
    };
    base * recency_weight
}

/// Repository for browsing history (`urls` + `visits` tables).
pub struct HistoryRepo<'a> {
    conn: &'a Connection,
}

impl<'a> HistoryRepo<'a> {
    /// Creates a [`HistoryRepo`] wrapping `conn`.
    pub fn new(conn: &'a Connection) -> Self {
        Self { conn }
    }

    /// Records a page visit at `visit_time_us`.
    pub fn record_visit(
        &self,
        url: &str,
        title: &str,
        visit_time_us: i64,
        typed: bool,
    ) -> Result<(), StorageError> {
        let typed_inc: i64 = i64::from(typed);
        self.conn.execute(
            "INSERT INTO urls (url, title, visit_count, typed_count, last_visit_us)
             VALUES (?1, ?2, 1, ?3, ?4)
             ON CONFLICT(url) DO UPDATE SET
               title = CASE WHEN excluded.title != '' THEN excluded.title ELSE urls.title END,
               visit_count = urls.visit_count + 1,
               typed_count = urls.typed_count + excluded.typed_count,
               last_visit_us = MAX(urls.last_visit_us, excluded.last_visit_us)",
            params![url, title, typed_inc, visit_time_us],
        )?;
        let url_id: i64 =
            self.conn
                .query_row("SELECT id FROM urls WHERE url = ?1", [url], |r| r.get(0))?;
        self.conn.execute(
            "INSERT INTO visits (url_id, visit_time_us, transition) VALUES (?1, ?2, 0)",
            params![url_id, visit_time_us],
        )?;
        Ok(())
    }

    /// Queries history matching `query` (substring on URL or title), sorted by frecency.
    pub fn query(
        &self,
        query: &str,
        now_us: i64,
        limit: usize,
    ) -> Result<Vec<HistoryEntry>, StorageError> {
        let pattern = format!("%{query}%");
        let mut stmt = self.conn.prepare(
            "SELECT url, title, visit_count, typed_count, last_visit_us
             FROM urls
             WHERE hidden = 0 AND (url LIKE ?1 OR title LIKE ?1)
             ORDER BY last_visit_us DESC
             LIMIT ?2",
        )?;
        let rows = stmt.query_map(params![pattern, (limit * 4).max(50) as i64], |r| {
            let url: String = r.get(0)?;
            let title: String = r.get(1)?;
            let visit_count: i64 = r.get(2)?;
            let typed_count: i64 = r.get(3)?;
            let last_visit_us: i64 = r.get(4)?;
            let age_hours = ((now_us - last_visit_us).max(0) as f64) / 3_600_000_000.0;
            let frecency = compute_frecency(visit_count, typed_count, age_hours);
            Ok(HistoryEntry {
                url,
                title,
                visit_count,
                last_visit_us,
                frecency,
            })
        })?;
        let mut entries: Vec<HistoryEntry> = rows.collect::<Result<Vec<_>, _>>()?;
        entries.sort_by(|a, b| {
            b.frecency
                .partial_cmp(&a.frecency)
                .unwrap_or(std::cmp::Ordering::Equal)
        });
        entries.truncate(limit);
        Ok(entries)
    }

    /// Deletes visits in `[from_us, to_us]` and prunes orphaned URLs.
    pub fn delete_range(&self, from_us: i64, to_us: i64) -> Result<(), StorageError> {
        self.conn.execute(
            "DELETE FROM visits WHERE visit_time_us >= ?1 AND visit_time_us <= ?2",
            params![from_us, to_us],
        )?;
        self.conn.execute(
            "DELETE FROM urls WHERE id NOT IN (SELECT DISTINCT url_id FROM visits)",
            [],
        )?;
        Ok(())
    }

    /// Clears all history entries.
    pub fn clear_all(&self) -> Result<(), StorageError> {
        self.conn.execute("DELETE FROM visits", [])?;
        self.conn.execute("DELETE FROM urls", [])?;
        Ok(())
    }
}

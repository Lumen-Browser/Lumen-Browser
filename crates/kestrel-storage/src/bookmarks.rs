//! Bookmarks repository with folder tree, search, and HTML import/export.

use crate::db::{now_us, StorageError};
use rusqlite::{params, Connection};
use serde::{Deserialize, Serialize};
use uuid::Uuid;

/// Kind of bookmark node.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum BookmarkKind {
    /// A bookmarked URL.
    Url,
    /// A folder containing child bookmarks.
    Folder,
}

/// A bookmark or folder node.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct Bookmark {
    /// Row ID.
    pub id: i64,
    /// Stable GUID.
    pub guid: String,
    /// Optional parent folder ID.
    pub parent_id: Option<i64>,
    /// Node kind.
    pub kind: BookmarkKind,
    /// Display title.
    pub title: String,
    /// URL if `kind == BookmarkKind::Url`.
    pub url: Option<String>,
    /// Position within parent folder.
    pub position: i64,
}

/// Repository for bookmarks (`bookmarks` table).
pub struct BookmarksRepo<'a> {
    conn: &'a Connection,
}

impl<'a> BookmarksRepo<'a> {
    /// Creates a [`BookmarksRepo`] wrapping `conn`.
    pub fn new(conn: &'a Connection) -> Self {
        Self { conn }
    }

    /// Adds a URL bookmark.
    pub fn add_url(
        &self,
        parent_id: Option<i64>,
        title: &str,
        url: &str,
    ) -> Result<Bookmark, StorageError> {
        self.insert(parent_id, BookmarkKind::Url, title, Some(url))
    }

    /// Adds a bookmark folder.
    pub fn add_folder(
        &self,
        parent_id: Option<i64>,
        title: &str,
    ) -> Result<Bookmark, StorageError> {
        self.insert(parent_id, BookmarkKind::Folder, title, None)
    }

    fn insert(
        &self,
        parent_id: Option<i64>,
        kind: BookmarkKind,
        title: &str,
        url: Option<&str>,
    ) -> Result<Bookmark, StorageError> {
        let guid = Uuid::new_v4().to_string();
        let now = now_us();
        let pos: i64 = self.conn.query_row(
            "SELECT COALESCE(MAX(position), -1) + 1 FROM bookmarks WHERE parent_id IS ?1",
            [parent_id],
            |r| r.get(0),
        )?;
        let kind_str = match kind {
            BookmarkKind::Url => "url",
            BookmarkKind::Folder => "folder",
        };
        self.conn.execute(
            "INSERT INTO bookmarks (guid, parent_id, kind, title, url, position, date_added_us, date_modified_us)
             VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?7)",
            params![guid, parent_id, kind_str, title, url, pos, now],
        )?;
        let id = self.conn.last_insert_rowid();
        Ok(Bookmark {
            id,
            guid,
            parent_id,
            kind,
            title: title.to_string(),
            url: url.map(str::to_string),
            position: pos,
        })
    }

    /// Lists all bookmarks ordered by position.
    pub fn list_all(&self) -> Result<Vec<Bookmark>, StorageError> {
        let mut stmt = self.conn.prepare(
            "SELECT id, guid, parent_id, kind, title, url, position
             FROM bookmarks ORDER BY position ASC, id ASC",
        )?;
        let rows = stmt.query_map([], |r| {
            let kind_str: String = r.get(3)?;
            let kind = if kind_str == "folder" {
                BookmarkKind::Folder
            } else {
                BookmarkKind::Url
            };
            Ok(Bookmark {
                id: r.get(0)?,
                guid: r.get(1)?,
                parent_id: r.get(2)?,
                kind,
                title: r.get(4)?,
                url: r.get(5)?,
                position: r.get(6)?,
            })
        })?;
        Ok(rows.collect::<Result<Vec<_>, _>>()?)
    }

    /// Deletes a bookmark (and cascading children if a folder) by ID.
    pub fn delete(&self, id: i64) -> Result<(), StorageError> {
        self.conn
            .execute("DELETE FROM bookmarks WHERE id = ?1", [id])?;
        Ok(())
    }

    /// Exports all URL bookmarks as Netscape Bookmark HTML.
    pub fn export_html(&self) -> Result<String, StorageError> {
        let items = self.list_all()?;
        let mut out = String::from(
            "<!DOCTYPE NETSCAPE-Bookmark-file-1>\n<META HTTP-EQUIV=\"Content-Type\" CONTENT=\"text/html; charset=UTF-8\">\n<TITLE>Bookmarks</TITLE>\n<H1>Bookmarks</H1>\n<DL><p>\n",
        );
        for b in items {
            if let Some(url) = b.url {
                let safe_url = html_escape(&url);
                let safe_title = html_escape(&b.title);
                out.push_str(&format!("  <DT><A HREF=\"{safe_url}\">{safe_title}</A>\n"));
            }
        }
        out.push_str("</DL><p>\n");
        Ok(out)
    }

    /// Imports `<A HREF="...">Title</A>` links from Netscape Bookmark HTML.
    pub fn import_html(&self, html: &str) -> Result<usize, StorageError> {
        let mut count = 0;
        for line in html.lines() {
            let lower = line.to_ascii_lowercase();
            if let Some(href_pos) = lower.find("href=\"") {
                let rest = &line[href_pos + 6..];
                if let Some(end_quote) = rest.find('"') {
                    let url = &rest[..end_quote];
                    let title = rest[end_quote..]
                        .split_once('>')
                        .and_then(|(_, after)| after.split_once('<').map(|(t, _)| t))
                        .unwrap_or(url);
                    self.add_url(None, title.trim(), url.trim())?;
                    count += 1;
                }
            }
        }
        Ok(count)
    }
}

fn html_escape(s: &str) -> String {
    s.replace('&', "&amp;")
        .replace('<', "&lt;")
        .replace('>', "&gt;")
        .replace('"', "&quot;")
}

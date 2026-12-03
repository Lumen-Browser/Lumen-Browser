//! SQLite storage layer, migrations, history, bookmarks, prefs, and site settings.
#![forbid(unsafe_code)]
#![warn(missing_docs)]

pub mod bookmarks;
pub mod db;
pub mod history;
pub mod logins;
pub mod prefs;
pub mod sync;

pub use bookmarks::{Bookmark, BookmarkKind, BookmarksRepo};
pub use db::{check_integrity, now_us, open_db, open_in_memory, StorageError};
pub use history::{compute_frecency, HistoryEntry, HistoryRepo};
pub use logins::{LoginsRepo, StoredLogin};
pub use prefs::{
    clear_browsing_data, ClearDataOptions, PrefsRepo, SitePermissionsRepo, SiteSettingsRepo,
};
pub use sync::{SyncRepo, SyncStateRecord};

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    #[test]
    fn migrations_and_integrity_check_pass() {
        let conn = open_in_memory().expect("open in-memory db");
        check_integrity(&conn).expect("integrity check");
    }

    #[test]
    fn history_records_visits_ranks_by_frecency_and_clears() {
        let conn = open_in_memory().unwrap();
        let repo = HistoryRepo::new(&conn);
        let now = 10_000_000_000_000i64;
        repo.record_visit(
            "https://old.example",
            "Old",
            now - 86_400_000_000 * 30,
            false,
        )
        .unwrap();
        repo.record_visit("https://rust-lang.org", "Rust", now - 1_000_000, true)
            .unwrap();
        repo.record_visit("https://rust-lang.org", "Rust", now, true)
            .unwrap();

        let results = repo.query("", now, 10).unwrap();
        assert_eq!(results.len(), 2);
        assert_eq!(results[0].url, "https://rust-lang.org");

        clear_browsing_data(
            &conn,
            ClearDataOptions {
                history: true,
                from_us: 0,
                ..Default::default()
            },
        )
        .unwrap();
        assert!(repo.query("", now, 10).unwrap().is_empty());
    }

    #[test]
    fn bookmarks_crud_and_html_roundtrip() {
        let conn = open_in_memory().unwrap();
        let repo = BookmarksRepo::new(&conn);
        let folder = repo.add_folder(None, "Dev").unwrap();
        repo.add_url(Some(folder.id), "Example", "https://example.com")
            .unwrap();

        let html = repo.export_html().unwrap();
        assert!(html.contains("https://example.com"));

        let conn2 = open_in_memory().unwrap();
        let repo2 = BookmarksRepo::new(&conn2);
        let imported = repo2.import_html(&html).unwrap();
        assert_eq!(imported, 1);
        assert_eq!(repo2.list_all().unwrap()[0].title, "Example");
    }

    #[test]
    fn prefs_and_site_settings_persist() {
        let conn = open_in_memory().unwrap();
        let prefs = PrefsRepo::new(&conn);
        prefs.set("appearance.theme", &json!("light")).unwrap();
        assert_eq!(prefs.get("appearance.theme").unwrap(), Some(json!("light")));

        let site = SiteSettingsRepo::new(&conn);
        site.set("https://example.com", "zoom", "1.5").unwrap();
        assert_eq!(
            site.get("https://example.com", "zoom").unwrap().as_deref(),
            Some("1.5")
        );

        let perms = SitePermissionsRepo::new(&conn);
        perms
            .set("https://example.com", "camera", "allow", None)
            .unwrap();
        perms
            .set("https://example.com", "geolocation", "block", None)
            .unwrap();
        assert_eq!(
            perms.get("https://example.com", "camera").unwrap(),
            Some(("allow".to_string(), None))
        );
        assert_eq!(
            perms.list_for_origin("https://example.com").unwrap().len(),
            2
        );
        assert_eq!(perms.list_all().unwrap().len(), 2);
        perms.delete("https://example.com", "camera").unwrap();
        assert_eq!(perms.get("https://example.com", "camera").unwrap(), None);

        let logins = LoginsRepo::new(&conn);
        logins
            .save(
                "https://example.com",
                None,
                "alice",
                b"cipher",
                b"nonce1234567",
            )
            .unwrap();
        let list = logins.list_for_origin("https://example.com").unwrap();
        assert_eq!(list.len(), 1);
        assert_eq!(list[0].username, "alice");
        assert!(!logins.is_blocklisted("https://example.com").unwrap());
        logins.add_blocklist("https://example.com").unwrap();
        assert!(logins.is_blocklisted("https://example.com").unwrap());
        logins.delete(list[0].id).unwrap();
        assert!(logins.list_all().unwrap().is_empty());
    }

    #[test]
    fn sync_repo_tracks_dirty_tombstones_and_cursor() {
        let conn = open_in_memory().unwrap();
        let sync = SyncRepo::new(&conn);
        assert_eq!(sync.last_pull_seq().unwrap(), 0);

        sync.mark_dirty("id-1", "bookmark", 100).unwrap();
        sync.mark_deleted("id-2", "password", 200).unwrap();

        let dirty = sync.list_dirty(10).unwrap();
        assert_eq!(dirty.len(), 2);
        assert!(!dirty[0].deleted);
        assert!(dirty[1].deleted);

        sync.mark_synced("id-1", "bookmark", 5, 100, false).unwrap();
        sync.set_last_pull_seq(5).unwrap();
        assert_eq!(sync.last_pull_seq().unwrap(), 5);
        assert_eq!(sync.list_dirty(10).unwrap().len(), 1);

        sync.reset_all().unwrap();
        assert_eq!(sync.last_pull_seq().unwrap(), 0);
        assert!(sync.list_dirty(10).unwrap().is_empty());
    }
}

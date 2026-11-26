-- 0001_core.sql: Baseline schema per AGENTS.md §7
CREATE TABLE IF NOT EXISTS meta (
  key TEXT PRIMARY KEY,
  value TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS urls (
  id INTEGER PRIMARY KEY,
  url TEXT NOT NULL UNIQUE,
  title TEXT NOT NULL DEFAULT '',
  visit_count INTEGER NOT NULL DEFAULT 0,
  typed_count INTEGER NOT NULL DEFAULT 0,
  last_visit_us INTEGER NOT NULL,
  hidden INTEGER NOT NULL DEFAULT 0
);

CREATE TABLE IF NOT EXISTS visits (
  id INTEGER PRIMARY KEY,
  url_id INTEGER NOT NULL REFERENCES urls(id) ON DELETE CASCADE,
  visit_time_us INTEGER NOT NULL,
  from_visit INTEGER,
  transition INTEGER NOT NULL,
  duration_us INTEGER
);

CREATE INDEX IF NOT EXISTS idx_visits_time ON visits(visit_time_us);
CREATE INDEX IF NOT EXISTS idx_urls_last_visit ON urls(last_visit_us);

CREATE TABLE IF NOT EXISTS bookmarks (
  id INTEGER PRIMARY KEY,
  guid TEXT NOT NULL UNIQUE,
  parent_id INTEGER REFERENCES bookmarks(id) ON DELETE CASCADE,
  kind TEXT NOT NULL CHECK(kind IN ('url', 'folder')),
  title TEXT NOT NULL,
  url TEXT,
  position INTEGER NOT NULL,
  date_added_us INTEGER NOT NULL,
  date_modified_us INTEGER NOT NULL
);

CREATE TABLE IF NOT EXISTS favicons (
  id INTEGER PRIMARY KEY,
  page_url TEXT NOT NULL,
  icon_url TEXT,
  data BLOB NOT NULL,
  width INTEGER,
  height INTEGER,
  updated_us INTEGER NOT NULL
);

CREATE INDEX IF NOT EXISTS idx_favicons_page ON favicons(page_url);

CREATE TABLE IF NOT EXISTS downloads (
  id INTEGER PRIMARY KEY,
  guid TEXT NOT NULL UNIQUE,
  url TEXT NOT NULL,
  referrer TEXT,
  target_path TEXT NOT NULL,
  state TEXT NOT NULL,
  received_bytes INTEGER NOT NULL,
  total_bytes INTEGER,
  mime TEXT,
  danger TEXT,
  start_us INTEGER NOT NULL,
  end_us INTEGER
);

CREATE TABLE IF NOT EXISTS site_permissions (
  origin TEXT NOT NULL,
  permission TEXT NOT NULL,
  decision TEXT NOT NULL CHECK(decision IN ('allow', 'block', 'ask')),
  expires_us INTEGER,
  updated_us INTEGER NOT NULL,
  PRIMARY KEY (origin, permission)
);

CREATE TABLE IF NOT EXISTS site_settings (
  origin TEXT NOT NULL,
  key TEXT NOT NULL,
  value TEXT NOT NULL,
  PRIMARY KEY (origin, key)
);

CREATE TABLE IF NOT EXISTS search_engines (
  id INTEGER PRIMARY KEY,
  name TEXT NOT NULL,
  keyword TEXT NOT NULL UNIQUE,
  url_template TEXT NOT NULL,
  suggest_url TEXT,
  is_default INTEGER NOT NULL DEFAULT 0
);

CREATE TABLE IF NOT EXISTS prefs (
  key TEXT PRIMARY KEY,
  value TEXT NOT NULL
);

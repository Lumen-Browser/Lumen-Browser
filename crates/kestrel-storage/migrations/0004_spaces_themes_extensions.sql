-- 0004_spaces_themes_extensions.sql: Spaces, tab groups, open tabs, themes, and extensions sync tables

CREATE TABLE IF NOT EXISTS spaces (
    id TEXT PRIMARY KEY,
    name TEXT NOT NULL,
    icon TEXT,
    color TEXT,
    position INTEGER NOT NULL DEFAULT 0,
    updated_at_us INTEGER NOT NULL
);

CREATE TABLE IF NOT EXISTS tab_groups (
    id TEXT PRIMARY KEY,
    space_id TEXT,
    title TEXT NOT NULL,
    color TEXT,
    collapsed INTEGER NOT NULL DEFAULT 0,
    position INTEGER NOT NULL DEFAULT 0,
    updated_at_us INTEGER NOT NULL
);

CREATE TABLE IF NOT EXISTS open_tabs (
    id TEXT PRIMARY KEY,
    device_id TEXT NOT NULL,
    space_id TEXT,
    group_id TEXT,
    url TEXT NOT NULL,
    title TEXT NOT NULL DEFAULT '',
    pinned INTEGER NOT NULL DEFAULT 0,
    position INTEGER NOT NULL DEFAULT 0,
    updated_at_us INTEGER NOT NULL
);

CREATE TABLE IF NOT EXISTS themes (
    id TEXT PRIMARY KEY,
    name TEXT NOT NULL,
    mode TEXT NOT NULL DEFAULT 'dark',
    accent_color TEXT,
    custom_css TEXT,
    wallpaper_url TEXT,
    updated_at_us INTEGER NOT NULL
);

CREATE TABLE IF NOT EXISTS extensions_sync (
    id TEXT PRIMARY KEY,
    name TEXT NOT NULL,
    version TEXT NOT NULL,
    enabled INTEGER NOT NULL DEFAULT 1,
    allow_in_incognito INTEGER NOT NULL DEFAULT 0,
    manifest_json TEXT NOT NULL,
    settings_json TEXT NOT NULL DEFAULT '{}',
    updated_at_us INTEGER NOT NULL
);

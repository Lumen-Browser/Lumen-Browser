-- 0003_sync.sql: Local synchronization metadata, dirty queue, and tombstones

CREATE TABLE IF NOT EXISTS sync_meta (
    key TEXT PRIMARY KEY,
    value TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS sync_state (
    entity_id TEXT NOT NULL,
    kind TEXT NOT NULL,
    server_seq INTEGER NOT NULL DEFAULT 0,
    updated_at_us INTEGER NOT NULL,
    deleted INTEGER NOT NULL DEFAULT 0,
    dirty INTEGER NOT NULL DEFAULT 1,
    PRIMARY KEY (entity_id, kind)
);

CREATE INDEX IF NOT EXISTS idx_sync_state_dirty
    ON sync_state(dirty, updated_at_us);

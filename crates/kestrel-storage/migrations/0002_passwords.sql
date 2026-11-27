-- 0002_passwords.sql (values encrypted with AEAD; vault key stored with 0600)
CREATE TABLE IF NOT EXISTS logins (
  id INTEGER PRIMARY KEY,
  origin TEXT NOT NULL,
  action_origin TEXT,
  username TEXT NOT NULL,
  password_enc BLOB NOT NULL,
  nonce BLOB NOT NULL,
  created_us INTEGER NOT NULL,
  last_used_us INTEGER,
  times_used INTEGER NOT NULL DEFAULT 0,
  UNIQUE(origin, username)
);

CREATE INDEX IF NOT EXISTS idx_logins_origin ON logins(origin);

CREATE TABLE IF NOT EXISTS login_blocklist (
  origin TEXT PRIMARY KEY
);

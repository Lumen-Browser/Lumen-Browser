# Self-Hosted Cloud Sync Guide — Lumen Browser

Lumen Browser includes a lightweight, **end-to-end encrypted (E2EE)** self-hosted sync server (`sync-server`) that runs on any Linux (`x86_64` / `arm64`), macOS, or Windows machine—from a Raspberry Pi 4 to a cloud VPS.

---

## 1. Security & E2EE Architecture
- **Client-Side Encryption:** Before leaving your browser, all synced data (History, Bookmarks, Saved Passwords, Spaces, Tab Groups, Open Tabs, Themes, Preferences, Site Settings, Search Engines, and Extensions) is encrypted locally with **ChaCha20-Poly1305** using a 256-bit key derived from your **E2EE Passphrase** via **Argon2id**.
- **Zero-Knowledge Server:** `sync-server` only stores ciphertext blobs, nonces, monotonic sequence numbers (`seq`), and deletion tombstones. Even if the server's SQLite database is copied, plaintext URLs, passwords, and tabs cannot be read without your E2EE passphrase.
- **Keychain Storage:** Session tokens and derived keys are stored in your OS keychain (`KeyringCredentialStore`).

---

## 2. Running `sync-server`

### Docker Compose (Recommended — Any Architecture)
```bash
cd sync-server
docker compose up -d
```
Verify:
```bash
curl http://localhost:8443/health
# {"status":"ok","version":"0.1.0"}
```

### Native Binary (`cargo run` / `systemd`)
```bash
cargo run --release -p sync-server
```
Environment variables:
- `SYNC_HOST` (default: `0.0.0.0`)
- `SYNC_PORT` (default: `8443`)
- `SYNC_DB_PATH` (default: `./kestrel-sync.db`)

---

## 3. HTTPS & Remote Access
Always expose `sync-server` over HTTPS when syncing outside your local network:
- **Cloudflare Tunnel:** Route `https://your-domain.com` → `http://localhost:8443` (and optionally `/webhook` → `http://localhost:9000`).
- **Tailscale:** `tailscale serve --bg 8443` provides automatic HTTPS across your tailnet.
- **Caddy:** `reverse_proxy localhost:8443` for automatic Let's Encrypt certificates.

---

## 4. Automatic Deployments on Every Commit
Every push to `main` touching `sync-server/` or `crates/kestrel-sync/` runs `.github/workflows/sync-server.yml`:
1. Runs `cargo fmt`, `cargo clippy`, and `cargo test`.
2. Publishes multi-arch (`linux/amd64` + `linux/arm64`) images to `ghcr.io/sidharth-prabhu/lumen-sync-server:latest`.

Installed devices auto-update via **Watchtower** (included in `docker-compose.yml`, polling every 60s) and/or the HMAC-SHA256-verified **GitHub Webhook Receiver** (`sync-server/deploy/webhook-receiver.py` + `sync-server/deploy/update.sh`), which automatically rolls back if `/health` fails.

---

## 5. Backups (SQLite WAL)
Because `sync-server` uses SQLite in WAL mode, use SQLite's online `.backup` command rather than `cp`:
```bash
sqlite3 /var/lib/docker/volumes/sync-server_lumen_sync_data/_data/kestrel-sync.db ".backup '/backups/kestrel-sync-$(date +%F).db'"
```

---

## 6. Connecting Lumen Browser
1. Open `kestrel://settings` and select **Cloud sync**.
2. Enter your **Server URL or IP** (e.g. `https://lumen.sidharthprabhu.co.in`), **Username**, **Account Password**, and **E2EE Encryption Passphrase**.
3. Click **Create Account** (on your first device) or **Sign in & Sync** (on additional devices).
4. Syncing starts automatically and runs in the background.

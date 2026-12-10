# Architecture Overview

Lumen Browser uses a **hybrid Rust + Chromium** architecture:

- **Chromium** handles web content rendering (Blink, V8, networking, GPU, and process sandboxing).
- **Rust** handles the browser product: core domain model, storage, privacy/adblocking, security policies, password vault, sync, downloads, and build automation.

---

## Codebase Map

| Area | Location | What Lives Here |
| :--- | :--- | :--- |
| **App Entry & Wiring** | `crates/kestrel-app/` | Main binary, startup, initialization, wiring crates together |
| **Tab, Window & Profile Model** | `crates/kestrel-core/` | `Profile`, `Window`, `Tab`, commands, events (engine-agnostic) |
| **UI Shell & Shortcuts** | `crates/kestrel-ui/` | Shell UI state, menus, keyboard shortcuts |
| **Internal Pages & IPC** | `crates/kestrel-pages/` | `kestrel://` scheme handler, WebUI assets, privileged IPC |
| **Chromium Shell (C++/ObjC++)** | `chromium/chrome_shell/` | Custom Chromium UI (Spaces, Sync, Adblock, Updater, Link Preview, Color Picker) |
| **Chromium Embedder & FFI** | `chromium/kestrel_embedder/`, `crates/chromium-glue/` | `cxx` FFI bridge and safe Rust wrappers around Chromium |
| **Ad & Tracker Blocking** | `crates/kestrel-privacy/`, `chromium/adblock_ffi/` | `adblock-rust` integration, filter lists, cookie/HTTPS-only policies |
| **Security Policies** | `crates/kestrel-security/` | Cert policy, permissions, safe browsing, URL spoof checks |
| **Storage & Persistence** | `crates/kestrel-storage/` | SQLite (`rusqlite`) migrations, bookmarks, history, logins, prefs |
| **Omnibox** | `crates/kestrel-omnibox/` | URL/input parsing, ranking, suggestions |
| **Passwords & Autofill** | `crates/kestrel-passwords/` | Password vault, `ring`/`argon2`/`keyring` crypto, autofill |
| **Downloads** | `crates/kestrel-downloads/` | Download manager logic and dangerous-file checks |
| **Sync (Client & Server)** | `crates/kestrel-sync/`, `sync-server/` | E2EE sync client (`ChaCha20-Poly1305`) and Axum sync server |
| **Extensions** | `crates/kestrel-ext/` | Extension integration |
| **Updater** | `crates/kestrel-update/` | Update client & signature verification |
| **Localization & Testing** | `crates/kestrel-i18n/`, `crates/kestrel-testkit/` | i18n helpers and shared test harnesses |
| **Build Automation** | `xtask/` | `cargo xtask` commands (`setup`, `run`, `bundle`, `lint`, `test`) |
| **Platform Packaging** | `packaging/` | macOS (`.app`, entitlements), Windows (`.wxs`, `.nsi`), Linux (`.spec`, `AppRun`) |
| **Design & Planning Docs** | `docs/` | Architecture decisions (`DECISIONS.md`), tasks (`TASKS.md`), threat model (`THREAT_MODEL.md`) |

---

## Threading & Process Model

- **Browser Process:** Owns the UI loop, window/tab state, storage, privacy/security services, and privileged IPC.
- **Chromium Subprocesses:** Renderer, GPU, Network, and Utility processes managed by Chromium with sandboxing enabled.
- **Tokio Worker Pool:** Handles SQLite queries, network requests, sync, and adblock filter compilation off the UI thread.

# AGENTS.md — Kestrel Browser (Rust + Chromium/CEF)

> **Audience:** AI coding agents (and human contributors) building this project.
> **Codename:** `Kestrel` (placeholder — rename via `xtask rename`; internal scheme `kestrel://`).
> **Read this file fully before writing code.** Then read `docs/DECISIONS.md` and `docs/TASKS.md` (create them if missing, see §13).

---

## 1. Mission

Build a **full-featured, cross-platform desktop web browser** (Windows, macOS, Linux) written in **Rust**, using the **Chromium engine via CEF (Chromium Embedded Framework)** for all web content rendering.

We do **not** write an HTML/CSS/JS engine. Chromium provides the web platform. We build the **browser product around it**: tabs, windows, omnibox, bookmarks, history, downloads, profiles, privacy/content blocking, passwords/autofill, permissions, internal pages, sync, extensions integration, DevTools integration, packaging, and auto-update.

### Non-Goals
- No custom rendering/layout/JS engine
- No forking Chromium (unless `docs/DECISIONS.md` explicitly records a switch)
- No mobile in v1
- No proprietary-codec/DRM shipping until licensing is resolved (see D-010)

### Success Criteria (v1.0)
See §14 "Definition of Done (v1.0)".

---

## 2. Rules of Engagement for Agents

1. **Work in small vertical increments.** One task (`T-xxx`) per branch/PR. Keep PRs reviewable (<~800 changed lines excluding generated/lock files).
2. **Never invent APIs.** For the CEF Rust bindings, `cef`/`cef-dll-sys` crates, or any dependency: read the actual crate source/docs (`cargo doc`, `~/.cargo/registry`, upstream repo) before use. If an API doesn't exist, write a spike note (§12) rather than guessing.
3. **Verify, then claim.** A task is done only when its **acceptance criteria** pass and CI is green (§10). Include evidence (command output, screenshot, test names) in the PR description.
4. **Security invariants are non-negotiable** (§9). Never disable the sandbox, web security, or site isolation — not even "temporarily" or "for tests" (use test-only flags gated behind `cfg(test)`/dev profile that can't ship).
5. **Safe Rust by default.** `unsafe` is allowed **only** inside `crates/cef-glue` (and platform FFI modules explicitly listed in §5). Every `unsafe` block needs a `// SAFETY:` comment.
6. **Don't block the CEF UI thread.** Do I/O, DB, and network on worker threads/tokio. Marshal back via CEF task posting (see §6.3).
7. **Record decisions.** Any architectural choice, dependency addition of note, or deviation from this file → append to `docs/DECISIONS.md` (ID, date, context, decision, consequences).
8. **Update `docs/TASKS.md`** status as you go (§13). Leave handoff notes for the next agent.
9. **If blocked > 2 attempts**, stop, write a precise blocker note (what you tried, exact errors, hypotheses) in `docs/BLOCKERS.md`, and pick another unblocked task.
10. **No secrets in the repo.** API keys, signing certs, tokens → env/CI secrets only. Provide `.env.example`.
11. **Cross-platform by default.** Gate platform-specific code with `cfg` and keep a shared trait; every feature must state per-platform status (✅/🚧/❌) in `docs/PLATFORM_MATRIX.md`.
12. **Prefer boring, widely used crates.** Check maintenance status, license (must be compatible: MIT/Apache-2.0/BSD/MPL; flag GPL/AGPL), and `cargo-deny` compliance before adding dependencies.
13. **Write tests with the code.** Untested logic (omnibox ranking, URL handling, filters, sync, crypto, DB) is not done.
14. **Don't touch files owned by another in-flight task** (see ownership in §5) without coordination; prefer interfaces/traits at crate boundaries.

---

## 3. Pinned Decisions & Open Spikes

### Pinned (change only via `docs/DECISIONS.md`)
| ID | Decision |
|---|---|
| D-001 | Engine: Chromium via **CEF**; Rust bindings from **`cef` / `cef-dll-sys`** (tauri-apps/cef-rs) unless spike S-001 shows blockers |
| D-002 | Language: Rust (stable toolchain pinned in `rust-toolchain.toml`), edition 2021+ |
| D-003 | Async runtime: `tokio`; CEF runs its own UI loop — bridge carefully (§6.3) |
| D-004 | Storage: SQLite via `rusqlite` (bundled), migrations via embedded SQL; KV/prefs as JSON/`serde` or SQLite table |
| D-005 | Internal pages (settings, new tab, history, etc.) served via custom scheme `kestrel://` as **web UI** (HTML/CSS/TS) with Rust backend over privileged IPC |
| D-006 | Initial shell UI: **start with CEF Views** (fast path), evaluate web-based chrome UI in spike S-003 |
| D-007 | Ad/tracker blocking: `adblock` crate (adblock-rust) |
| D-008 | Secrets: OS keychain via `keyring`; data AEAD via `RustCrypto`/`ring` |
| D-009 | Logging: `tracing`; crash reports: Crashpad via CEF + optional Sentry |
| D-010 | **No H.264/AAC/HEVC/Widevine** in v1 builds until licensing decision; document playback limits |
| D-011 | Updates: signed manifests; pin CEF version; policy to track Chromium security releases (§11) |

### Spikes (must be resolved early; results recorded in `docs/spikes/`)
| ID | Question | Output |
|---|---|---|
| S-001 | Is `cef` crate usable on all 3 OSes? Which CEF version? Which APIs (handlers, request contexts, scheme handlers, resource request handler, cookie manager, find, print, DevTools) are exposed? Missing APIs? | Capability table + gaps list |
| S-002 | CEF runtime style: **Chrome style** vs **Alloy style** — which supports needed features (extensions, PDF viewer, permission UI, custom UI)? | Recommendation + trade-offs |
| S-003 | Shell UI approach: CEF Views vs web-based chrome UI (separate privileged CEF browser) vs native toolkit | Prototype + decision |
| S-004 | Sandbox enablement per OS with Rust linking (esp. Windows sandbox lib, macOS helpers, Linux SUID/userns) | Working sandboxed build matrix |
| S-005 | Extensions: what does CEF (selected runtime) support? MV3? Install flows? | Scope decision (use CEF vs custom subset) |
| S-006 | Safe Browsing alternatives given CEF lacks Chrome's integration | Provider choice + privacy review |
| S-007 | Codec/DRM options and licensing path | Decision memo |
| S-008 | Passkeys/WebAuthn availability in CEF | Support matrix |
| S-009 | Notifications, geolocation, push backends under CEF | Support matrix + plan |

---

## 4. Product Feature Scope (Feature Registry)

Each feature has an ID used in tasks. Status tracked in `docs/TASKS.md`.

**Core browsing:** F-TABS, F-WINDOWS, F-NAV, F-POPUPS, F-FIND, F-ZOOM, F-PRINT, F-FULLSCREEN, F-CONTEXTMENU, F-DND, F-SHORTCUTS, F-SESSION, F-CRASH
**Shell UI:** F-TABSTRIP, F-TOOLBAR, F-OMNIBOX, F-SIDEBAR, F-THEMES, F-NEWTAB, F-ERRORPAGES, F-ONBOARDING, F-TASKMGR, F-READER, F-SCREENSHOT, F-CMDPALETTE
**Data:** F-PROFILES, F-INCOGNITO, F-HISTORY, F-BOOKMARKS, F-FAVICONS, F-PREFS, F-SITESETTINGS, F-IMPORT, F-EXPORT, F-CLEARDATA
**Downloads/Files:** F-DOWNLOADS, F-SAVEAS, F-PDF, F-PROTOCOLS
**Permissions/Security:** F-PERMS, F-CERTS, F-AUTHDIALOGS, F-JSDIALOGS, F-SANDBOX, F-SAFEBROWSING, F-URLSPOOF, F-INTERNALISO
**Privacy:** F-ADBLOCK, F-COOKIES, F-HTTPSONLY, F-DOH, F-TRACKPARAMS, F-GPC, F-PRIVDASH, F-PROXY, F-FPRINT
**Identity:** F-PASSWORDS, F-AUTOFILL, F-PASSKEYS, F-BREACH
**Extensibility:** F-EXT, F-DEVTOOLS, F-AUTOMATION
**Cloud:** F-ACCOUNT, F-SYNC, F-SENDTAB
**Media:** F-MEDIACTRL, F-PIP, F-AUTOPLAY, F-CODECS, F-DRM
**Quality:** F-A11Y, F-I18N, F-PERF, F-TELEMETRY, F-CRASHREPORT
**Distribution:** F-INSTALLER, F-UPDATER, F-DEFAULTBROWSER, F-ENTERPRISE, F-LICENSES

---

## 5. Repository Layout & Ownership

```
kestrel/
├── AGENTS.md                  # this file
├── Cargo.toml                 # workspace
├── rust-toolchain.toml
├── deny.toml                  # cargo-deny config
├── .github/workflows/         # CI
├── docs/
│   ├── DECISIONS.md           # ADR log
│   ├── TASKS.md               # status board (agents update)
│   ├── BLOCKERS.md
│   ├── PLATFORM_MATRIX.md
│   ├── THREAT_MODEL.md
│   └── spikes/
├── xtask/                     # build automation: fetch-cef, bundle, run, lint, release
├── crates/
│   ├── cef-glue/              # ONLY place for CEF FFI/unsafe; safe wrappers, handler adapters, thread helpers
│   ├── kestrel-app/           # main binary: startup, CEF init, subprocess dispatch
│   ├── kestrel-core/          # domain model: Profile, Window, Tab, commands, events, state store
│   ├── kestrel-ui/            # shell UI (Views or native), menus, shortcuts
│   ├── kestrel-pages/         # internal pages: web UI source + scheme handler + IPC backend
│   ├── kestrel-storage/       # SQLite, migrations, repositories (history, bookmarks, etc.)
│   ├── kestrel-omnibox/       # parsing, ranking, suggestions
│   ├── kestrel-privacy/       # adblock, cookies policy, HTTPS-only, tracking params
│   ├── kestrel-security/      # cert policy, permissions policy, safe-browsing client, URL spoof checks
│   ├── kestrel-downloads/     # download manager logic
│   ├── kestrel-passwords/     # vault, autofill detection logic, crypto
│   ├── kestrel-sync/          # client protocol, E2EE
│   ├── kestrel-ext/           # extension integration/subset API
│   ├── kestrel-update/        # updater client, signature verification
│   ├── kestrel-i18n/          # localization
│   └── kestrel-testkit/       # test helpers, CDP/WebDriver harness
├── web/                       # TS/HTML/CSS for internal pages & (optional) web chrome UI
├── sync-server/               # (separate crate/bin) axum-based backend
├── resources/                 # icons, locales, default filter lists, manifests
├── packaging/                 # wix/nsis, macOS plist/entitlements, flatpak, deb/rpm
└── tests/                     # integration/e2e tests
```

**Crate dependency rules:** `cef-glue` depends on nothing internal. `kestrel-core` must not depend on `cef-glue` types in public APIs (use traits) so logic is unit-testable without CEF. UI/privacy/security crates depend on `core` traits. `kestrel-app` wires everything.

---

## 6. Architecture

### 6.1 Process Model
```
Browser process (Rust: kestrel-app)  ── owns UI thread, CEF UI loop, all privileged logic
 ├─ Renderer processes (Chromium)     ── untrusted web content (sandboxed)
 ├─ GPU process (Chromium)
 ├─ Network service (Chromium)
 ├─ Utility processes (Chromium)
 └─ [Optional] helper executable(s) for CEF subprocesses (required on macOS; platform-specific elsewhere)
Worker pool (tokio) in browser process ── DB, network (sync/update), filter compilation, imports
```

### 6.2 Layers
```
 ┌──────────────── Shell UI (Views / web chrome) ─────────────────┐
 │  tab strip · toolbar · omnibox · menus · sidebars · dialogs     │
 └───────────────▲───────────────────────────────┬────────────────┘
          commands/intents                state/events (reactive store)
 ┌───────────────┴───────────────────────────────▼────────────────┐
 │ kestrel-core: Profile ▸ Window ▸ Tab ▸ NavigationState, Command │
 │ bus, Event bus, Services (traits)                               │
 └───▲────────────▲───────────────▲──────────────▲────────────────┘
     │            │               │              │
 storage      privacy         security       downloads … (service impls)
     │            │               │              │
 ┌───┴────────────┴───────────────┴──────────────┴────────────────┐
 │ cef-glue: safe wrappers, CEF handlers → core events/services    │
 └──────────────────────────────▲──────────────────────────────────┘
                                │ FFI
                           libcef (Chromium)
```

### 6.3 Threading Rules
- **CEF UI thread:** all CEF browser/host calls, UI creation. Never block.
- **CEF IO thread:** request/resource handlers run here by default — keep fast; offload heavy work.
- **Render process (V8):** only if we use render-process handlers (script injection, password detection). Keep minimal and sandbox-friendly.
- **Tokio pool:** DB, network, crypto-heavy, filter-list compilation. Provide `cef-glue::post_ui(|| ...)` and `post_io(...)` helpers (wrapping CEF task posting) for returning results.
- Core state mutation happens on a single **state thread/actor** (the UI thread, or a dedicated actor with message passing) — document choice in DECISIONS.md and enforce with types.

### 6.4 Core Domain Model (illustrative — adapt as needed)
```rust
pub struct ProfileId(Uuid);
pub struct WindowId(u64);
pub struct TabId(u64);

pub enum ProfileKind { Persistent, Incognito, Guest }

pub struct TabState {
    pub id: TabId,
    pub url: Url,
    pub title: String,
    pub favicon: Option<FaviconRef>,
    pub loading: LoadState,          // Idle | Loading{progress} | Failed{error}
    pub can_go_back: bool,
    pub can_go_forward: bool,
    pub audible: bool,
    pub muted: bool,
    pub pinned: bool,
    pub group: Option<TabGroupId>,
    pub security: SecurityState,     // Secure | Insecure | CertError | Dangerous | Internal
    pub discarded: bool,
    pub zoom: ZoomLevel,
}

pub enum Command {          // intents from UI/shortcuts/menus/internal pages
    NewTab { window: WindowId, url: Option<Url>, foreground: bool },
    CloseTab(TabId), ActivateTab(TabId), MoveTab { tab: TabId, to: WindowId, index: usize },
    Navigate { tab: TabId, input: OmniboxInput }, Back(TabId), Forward(TabId), Reload { tab: TabId, hard: bool }, Stop(TabId),
    Find { tab: TabId, query: String, opts: FindOpts }, SetZoom { tab: TabId, level: ZoomLevel },
    // ...
}

pub enum Event {            // facts emitted by engine glue/services
    TabCreated(TabId), TabUpdated(TabId, TabDelta), TabClosed(TabId),
    DownloadStarted(..), PermissionRequested(..), CertificateError(..), /* ... */
}

pub trait BrowserEngine {   // implemented by cef-glue; mocked in unit tests
    fn create_tab(&self, profile: ProfileId, url: Url, parent: WindowId) -> Result<TabId>;
    fn navigate(&self, tab: TabId, url: Url) -> Result<()>;
    fn close_tab(&self, tab: TabId) -> Result<()>;
    // ...
}
```

### 6.5 Internal Pages & IPC
- Scheme: `kestrel://<page>` (e.g., `newtab`, `settings`, `history`, `bookmarks`, `downloads`, `extensions`, `flags`, `version`, `credits`, `crashes`, `net-internals`, `policy`, `tasks`).
- Served by a CEF scheme handler factory from embedded assets in `kestrel-pages` (no network).
- **Privileged IPC** (page ↔ Rust): messages are JSON `{ id, method, params }` → `{ id, result | error }`. Methods are **allowlisted per page origin**; every method validates params with typed `serde` structs. Web (`http/https/file`) origins have **zero** access to this IPC.
- Naming: `history.query`, `bookmarks.add`, `settings.get`, `settings.set`, `downloads.list`, etc. Document each in `docs/IPC.md`.

---

## 7. Data Model (SQLite — baseline schema)

Migrations live in `crates/kestrel-storage/migrations/NNNN_name.sql`; applied in order; never edit shipped migrations — add new ones. Use `PRAGMA foreign_keys=ON; journal_mode=WAL`.

```sql
-- 0001_core.sql
CREATE TABLE meta (key TEXT PRIMARY KEY, value TEXT NOT NULL);

CREATE TABLE urls (
  id INTEGER PRIMARY KEY,
  url TEXT NOT NULL UNIQUE,
  title TEXT NOT NULL DEFAULT '',
  visit_count INTEGER NOT NULL DEFAULT 0,
  typed_count INTEGER NOT NULL DEFAULT 0,
  last_visit_us INTEGER NOT NULL,          -- microseconds since epoch
  hidden INTEGER NOT NULL DEFAULT 0
);
CREATE TABLE visits (
  id INTEGER PRIMARY KEY,
  url_id INTEGER NOT NULL REFERENCES urls(id) ON DELETE CASCADE,
  visit_time_us INTEGER NOT NULL,
  from_visit INTEGER, transition INTEGER NOT NULL, duration_us INTEGER
);
CREATE INDEX idx_visits_time ON visits(visit_time_us);
CREATE INDEX idx_urls_last_visit ON urls(last_visit_us);

CREATE TABLE bookmarks (
  id INTEGER PRIMARY KEY,
  guid TEXT NOT NULL UNIQUE,
  parent_id INTEGER REFERENCES bookmarks(id) ON DELETE CASCADE,
  kind TEXT NOT NULL CHECK(kind IN ('url','folder')),
  title TEXT NOT NULL, url TEXT, position INTEGER NOT NULL,
  date_added_us INTEGER NOT NULL, date_modified_us INTEGER NOT NULL
);

CREATE TABLE favicons (
  id INTEGER PRIMARY KEY, page_url TEXT NOT NULL, icon_url TEXT,
  data BLOB NOT NULL, width INTEGER, height INTEGER, updated_us INTEGER NOT NULL
);
CREATE INDEX idx_favicons_page ON favicons(page_url);

CREATE TABLE downloads (
  id INTEGER PRIMARY KEY, guid TEXT NOT NULL UNIQUE,
  url TEXT NOT NULL, referrer TEXT, target_path TEXT NOT NULL,
  state TEXT NOT NULL, received_bytes INTEGER NOT NULL, total_bytes INTEGER,
  mime TEXT, danger TEXT, start_us INTEGER NOT NULL, end_us INTEGER
);

CREATE TABLE site_permissions (
  origin TEXT NOT NULL, permission TEXT NOT NULL,         -- e.g. camera, microphone, geolocation, notifications
  decision TEXT NOT NULL CHECK(decision IN ('allow','block','ask')),
  expires_us INTEGER, updated_us INTEGER NOT NULL,
  PRIMARY KEY (origin, permission)
);

CREATE TABLE site_settings (origin TEXT NOT NULL, key TEXT NOT NULL, value TEXT NOT NULL, PRIMARY KEY(origin,key));

CREATE TABLE search_engines (
  id INTEGER PRIMARY KEY, name TEXT NOT NULL, keyword TEXT NOT NULL UNIQUE,
  url_template TEXT NOT NULL, suggest_url TEXT, is_default INTEGER NOT NULL DEFAULT 0
);

CREATE TABLE prefs (key TEXT PRIMARY KEY, value TEXT NOT NULL);   -- JSON values

-- 0002_passwords.sql  (values encrypted with AEAD; key from OS keychain)
CREATE TABLE logins (
  id INTEGER PRIMARY KEY, origin TEXT NOT NULL, action_origin TEXT,
  username TEXT NOT NULL, password_enc BLOB NOT NULL, nonce BLOB NOT NULL,
  created_us INTEGER NOT NULL, last_used_us INTEGER, times_used INTEGER NOT NULL DEFAULT 0
);
CREATE TABLE login_blocklist (origin TEXT PRIMARY KEY);

-- 0003_autofill.sql, 0004_sync.sql, 0005_tab_groups.sql, 0006_sessions.sql … added by tasks
```
Incognito profiles use **no persistent storage** (in-memory or none). Tests must assert nothing is written to disk.

---

## 8. Quality Bar: Coding Standards

- `cargo fmt --check`, `cargo clippy --workspace --all-targets -- -D warnings`
- `#![forbid(unsafe_code)]` in every crate except `cef-glue` (and explicitly allowed platform modules)
- Public items documented (`#![warn(missing_docs)]` for library crates)
- Errors: `thiserror` in libraries, `anyhow` at app edges; no `unwrap()/expect()` in non-test code except for provable invariants with comment
- No `println!` — use `tracing` with structured fields; never log secrets/URLs with credentials/passwords
- Time via injected clock trait for testability; IDs via `uuid`
- Feature flags via `Cargo` features **and** runtime prefs/field-trial config (`kestrel://flags`)
- Dependency hygiene: `cargo deny check`, `cargo audit` in CI
- Commit style: Conventional Commits (`feat(omnibox): ...`)
- Public API changes across crates require updating docs and callers in the same PR

---

## 9. Security Invariants (MUST ALWAYS HOLD)

1. **Sandbox + site isolation enabled** in all release builds on all OSes. CI includes a check that fails if `--no-sandbox`, `--disable-web-security`, `--single-process`, `--allow-running-insecure-content`, `--ignore-certificate-errors`, or equivalent are present outside `cfg(test)`/dev-only profile.
2. **Web content ↔ privileged IPC isolation:** only `kestrel://` origins loaded in dedicated, non-navigable-to-web internal browsers may call privileged IPC. Web pages cannot navigate internal frames to privileged origins in ways that gain access; verify with tests (`window.open('kestrel://settings')` from web must fail/redirect).
3. **All IPC input is untrusted** → strict schema validation, size limits, rate limits.
4. **Certificate errors never auto-bypass.** Bypass only via explicit user action, scoped to (host, cert fingerprint, session or short TTL), never for HSTS hosts.
5. **No secrets in logs, URLs, crash reports.** Passwords/tokens zeroized where practical (`zeroize`).
6. **Incognito isolation:** separate request context, no disk persistence, extensions disabled by default.
7. **URL display safety:** show origin prominently; guard against spoofing (IDN homographs, `@` userinfo, very long URLs, `about:blank`/`data:` tricks).
8. **Downloads:** dangerous types warn; never auto-open executables; apply Mark-of-the-Web/quarantine attributes.
9. **Update integrity:** updates are signature-verified (ed25519/minisign or platform-native); downgrade protection.
10. **Dependencies audited**; no `git` dependencies on unpinned refs; reproducible lockfile committed.
11. **Least privilege:** helper processes and services request only needed OS permissions/entitlements.
12. Maintain `docs/THREAT_MODEL.md`; update on every new privileged surface.

---

## 10. Build, Run, Test Commands

All via `xtask` (implement early; keep this section accurate):

```bash
cargo xtask setup              # install toolchain bits, fetch pinned CEF for host OS into ./third_party/cef
cargo xtask run [--release]    # build + stage resources + launch browser
cargo xtask bundle             # produce platform bundle (.app / dir / installer staging)
cargo xtask lint               # fmt + clippy + deny + audit
cargo xtask test               # unit tests (cargo nextest) + integration tests (CEF headless where possible)
cargo xtask e2e                # end-to-end tests using DevTools Protocol/WebDriver harness
cargo xtask web                # build web/ assets for internal pages
cargo xtask gen-ipc-docs       # regenerate docs/IPC.md from schema
cargo xtask rename <Name>      # rename codename/scheme/identifiers
cargo xtask release --channel nightly|beta|stable
```

### Test Strategy
| Layer | Tooling | Examples |
|---|---|---|
| Unit | `cargo nextest` | URL classify, omnibox ranking, frecency, filters, crypto, DB repos, sync merge |
| Property/Fuzz | `proptest`, `cargo-fuzz` | URL parsing, IPC decode, import parsers, filter parsing, update manifest |
| Integration | CEF in test mode + `kestrel-testkit` | navigation events, downloads, cookies per profile, permissions flows |
| E2E | CDP/WebDriver (`chromiumoxide`/`fantoccini`) + local test server | multi-tab flows, incognito isolation, session restore, adblock effect |
| Security | custom tests | privileged IPC isolation, sandbox flags audit, cert-bypass scoping |
| Compat | crawl script | top-N sites load + screenshot diff + console error budget |
| A11y | manual + automated | screen reader smoke, keyboard-only flows |
| Perf | benchmarks | startup time, memory per tab, scroll/frame time |

CI matrix: Windows (latest), macOS (Intel+ARM), Ubuntu (X11 + Wayland via xvfb/weston where feasible). Cache CEF downloads.

---

## 11. Chromium/CEF Update Policy
- Pin CEF version in `xtask/cef-version.toml`; record Chromium milestone.
- Weekly automated check for new CEF stable builds & Chromium security advisories; open an upgrade PR automatically.
- Upgrade runbook: bump version → regenerate/verify bindings → run full test matrix → compat crawl → ship via staged rollout. **Security releases target ≤ 7 days to users** (aspirational SLA; document actual).

---

## 12. Spike Template (`docs/spikes/S-00X-name.md`)
```
# S-00X: Title
Question:
Method (what was prototyped, versions):
Findings (with code/log evidence):
Gaps / Risks:
Recommendation:
Follow-up tasks (IDs):
```

---

## 13. Task Management Protocol

### `docs/TASKS.md` format
```
| ID | Title | Feature | Status | Owner(agent/human) | Branch/PR | Notes/Handoff |
```
Status values: `todo`, `in-progress`, `blocked`, `review`, `done`.

### Picking Work
1. Read `docs/TASKS.md`; choose the **lowest-numbered `todo` task whose dependencies are `done`**.
2. Mark `in-progress` (owner = you) in the **first commit** of your branch.
3. Implement → test → lint → update docs (`IPC.md`, `PLATFORM_MATRIX.md`, `DECISIONS.md`).
4. Open PR with the template below; mark `review`.
5. Reviewer agent/human verifies acceptance criteria; on merge mark `done`.

### PR Template
```
## Task: T-xxx — title
## What changed
## Acceptance criteria checklist (copy from task; tick each with evidence)
## Tests added/updated
## Security considerations (new privileged surface? IPC? file/network access?)
## Platform status (Win/mac/Linux)
## Docs updated (DECISIONS/IPC/PLATFORM_MATRIX/THREAT_MODEL)
## Follow-ups / known gaps
```

### Roles (for multi-agent setups)
| Role | Responsibility |
|---|---|
| **Architect** | Owns §3/§6, spikes, DECISIONS.md, interface design, cross-crate consistency |
| **Implementer** | Takes tasks, writes code/tests |
| **Security Reviewer** | Reviews anything touching IPC, schemes, permissions, certs, downloads, passwords, updater; maintains THREAT_MODEL |
| **QA/Test Engineer** | Builds testkit, e2e, compat crawl, regression suites |
| **Release Engineer** | Packaging, signing, updater, CI/CD, CEF upgrades |
| **Web UI Engineer** | `web/` internal pages and web chrome UI, a11y/i18n of those pages |

---

## 14. Backlog (Milestones → Tasks)

Format: **ID — Title** *(deps)* → **Acceptance Criteria (AC)**. Agents should split tasks further if they exceed one PR.

### M0 — Foundations & Spikes
- **T-001 — Workspace scaffolding** *(—)* → AC: workspace builds on 3 OSes; crates from §5 exist (empty/minimal); `rust-toolchain.toml`, `deny.toml`, `.editorconfig`, LICENSE placeholder, `docs/` skeleton present.
- **T-002 — `xtask` basics** *(T-001)* → AC: `setup`, `lint`, `test` implemented; `setup` downloads pinned CEF (checksum-verified) for host OS.
- **T-003 — CI pipeline** *(T-001)* → AC: GitHub Actions matrix runs fmt/clippy/deny/test; caches CEF; badge in README.
- **T-004 — Spike S-001 (cef crate capability)** *(T-002)* → AC: `docs/spikes/S-001` committed with capability table & gaps; minimal sample launches on host OS.
- **T-005 — Spike S-002 (runtime style)** *(T-004)* → AC: written recommendation + decision logged (D-012).
- **T-006 — Spike S-004 (sandbox matrix)** *(T-004)* → AC: documented working sandbox config per OS or blockers with evidence.
- **T-007 — Spikes S-003, S-005..S-009** *(T-004)* → AC: each spike doc exists with recommendation and follow-up tasks added to backlog.

### M1 — Hello Chromium
- **T-010 — CEF init/shutdown** *(T-004)* → AC: app initializes CEF, runs message loop, shuts down cleanly with no leaks/hangs; exit code 0.
- **T-011 — Subprocess dispatch & macOS helpers** *(T-010)* → AC: renderer/GPU/utility processes launch on all OSes; macOS bundle contains correct helper apps; sandbox config per S-004.
- **T-012 — Single window loading URL** *(T-010)* → AC: `cargo xtask run -- https://example.com` shows page; HTTPS works; window close quits app.
- **T-013 — Tracing/logging** *(T-010)* → AC: `tracing` logs to console+file; CEF log routed; log level via env/CLI.
- **T-014 — Platform matrix doc** *(T-012)* → AC: `PLATFORM_MATRIX.md` populated for completed features.

### M2 — Core Model & Navigation
- **T-020 — Domain model + state store** *(T-001)* → AC: `kestrel-core` has Profile/Window/Tab/Command/Event types, reducer/actor, unit tests ≥ 80% line coverage on reducers.
- **T-021 — `BrowserEngine` trait + CEF impl + mock** *(T-012, T-020)* → AC: create/close/navigate tab via trait; mock used in core tests.
- **T-022 — CEF handler adapters** (LifeSpan, Load, Display, Request, Keyboard, Focus, ContextMenu, JSDialog, Find, Drag, Download, Permission) *(T-021)* → AC: events flow to core (title/url/favicon/loading/can_go_back/forward); documented unsupported ones.
- **T-023 — Multi-tab in one window** *(T-022)* → AC: open/close/activate/reorder tabs via commands; each tab isolated; e2e test opens 5 tabs.
- **T-024 — Multi-window + tab move/drag-out** *(T-023)* → AC: move tab between windows; closing last window quits (configurable on macOS).
- **T-025 — Navigation commands & loading state** *(T-023)* → AC: back/forward/reload/hard reload/stop correct; history list menu; `beforeunload` prompt handled.
- **T-026 — Popups & `window.open`** *(T-023)* → AC: popup blocker with user-gesture rule; `noopener`; allow/block UI hook; tests.
- **T-027 — Renderer crash & hang handling** *(T-023)* → AC: crashed tab shows crash page w/ reload; hung tab prompts wait/kill; tests simulate crash.
- **T-028 — Find, zoom, print/PDF** *(T-023)* → AC: find with count/highlight/options; per-origin zoom persists (after storage); print-to-PDF saves valid file.
- **T-029 — Fullscreen & PiP hooks** *(T-023)* → AC: HTML fullscreen works with UI hide/exit; documented PiP status.

### M3 — Shell UI
- **T-030 — UI approach decision (S-003)** *(T-023)* → AC: DECISIONS entry (D-013); prototype demonstrating chosen approach.
- **T-031 — Tab strip UI** *(T-030)* → AC: favicons, titles, spinner, close, audio icon, drag-reorder, overflow handling, pinned tabs, keyboard nav, a11y labels.
- **T-032 — Toolbar** *(T-030)* → AC: back/forward/reload/home buttons reflect state; menu button; theme-aware.
- **T-033 — Omnibox core (`kestrel-omnibox`)** *(T-020)* → AC: classifier (URL vs search vs keyword); handles `localhost`, IPs, `host:port`, schemes, spaces; property tests; fuzz target.
- **T-034 — Omnibox UI + suggestions** *(T-033, T-041, T-042)* → AC: dropdown with history/bookmark/open-tab/search suggestions, inline autocomplete, keyboard nav, search-engine keywords; ranking via frecency tests.
- **T-035 — Internal scheme + asset serving** *(T-021)* → AC: `kestrel://version` renders from embedded assets; unknown pages 404 page; CSP set on internal pages.
- **T-036 — Privileged IPC framework** *(T-035)* → AC: allowlist per origin, schema validation, size/rate limits; negative tests (web origin denied); `docs/IPC.md` generated.
- **T-037 — New Tab Page** *(T-036, T-041)* → AC: top sites, search box, shortcuts editable; loads <300 ms warm.
- **T-038 — Settings page skeleton** *(T-036, T-044)* → AC: sections (General, Appearance, Search, Privacy, Passwords, Languages, Downloads, System, Accessibility, Reset); persists prefs.
- **T-039 — Error & interstitial pages** *(T-035)* → AC: DNS fail, offline, refused, timeout, SSL error, crashed, blocked; localized strings; no script injection from URL/error text.
- **T-040 — Context menus, shortcuts, native menus** *(T-023)* → AC: page/link/image/selection/editable/tab menus; customizable shortcuts persisted; macOS menu bar conventions.
- **T-040a — Themes (light/dark/system) + density** *(T-032)* → AC: switch live; internal pages follow theme; `prefers-color-scheme` forwarded to web content.
- **T-040b — Sidebar framework** *(T-030)* → AC: panels for bookmarks/history/downloads host internal pages.
- **T-040c — Onboarding & default-browser prompt** *(T-038)* → AC: first-run flow; import prompt hook.

### M4 — Storage, Profiles, Data
- **T-041 — DB layer + migrations + History repo** *(T-001)* → AC: `kestrel-storage` with WAL, migration runner, history CRUD/query, frecency calc; benchmarks; corruption recovery test.
- **T-042 — Bookmarks repo + UI** *(T-041, T-036)* → AC: tree CRUD, folders, bar, manager page, HTML import/export, tests.
- **T-043 — Favicons** *(T-041, T-022)* → AC: fetch/cache/expire; tab + omnibox + NTP usage.
- **T-044 — Prefs system** *(T-041)* → AC: typed prefs, change notifications, defaults, per-profile; enterprise-override layer stub.
- **T-045 — Profiles via CEF RequestContext** *(T-021, T-044)* → AC: separate cookies/cache/storage per profile on disk; profile switcher; guest profile; tests show isolation.
- **T-046 — Incognito** *(T-045)* → AC: in-memory context; test asserts no files created/modified in profile dir; no history/session/favicons; indicator in UI.
- **T-047 — Session restore** *(T-023, T-041)* → AC: persists windows/tabs/pins/groups/scroll/zoom; restores after kill -9; "recently closed".
- **T-048 — Clear browsing data** *(T-045)* → AC: time range + types (history, cookies, cache, site data, downloads, passwords, autofill); verified by tests.
- **T-049 — Site settings store + UI** *(T-044, T-036)* → AC: per-origin permissions/zoom/cookies/JS/images/popups/autoplay; manager page.
- **T-049a — Import from Chrome/Edge/Firefox/Brave/Safari** *(T-042, T-041)* → AC: parsers fuzzed; bookmarks/history/(passwords after T-080)/search engines; dry-run preview.
- **T-049b — Export/backup profile** *(T-045)* → AC: encrypted backup + restore roundtrip test.

### M5 — Downloads & Files
- **T-050 — Download manager core** *(T-022, T-041)* → AC: start/progress/pause/resume/cancel/retry; persistence; tests with local server (range, slow, interrupted).
- **T-051 — Download UI (bubble + page)** *(T-050, T-036)* → AC: progress, open, show in folder, clear, keyboard accessible.
- **T-052 — Dangerous file policy + MOTW/quarantine** *(T-050)* → AC: extension/MIME rules; warnings; MOTW (Windows ADS) / quarantine xattr (macOS) applied.
- **T-053 — Save as (HTML/MHTML/PDF/media/link)** *(T-050)* → AC: works from context menu & menu; files validated.
- **T-054 — External protocol handlers** *(T-022)* → AC: prompt for `mailto:`/`tel:`/custom; remember choice per origin; block dangerous schemes.
- **T-055 — PDF handling** *(T-005)* → AC: per S-002: built-in viewer works or fallback to download; settings toggle.
- **T-056 — File dialogs & drag-drop** *(T-022)* → AC: file inputs, save dialogs, drop-to-open.

### M6 — Permissions & Security
- **T-060 — Permission prompts & persistence** *(T-049, T-022)* → AC: camera/mic/geo/notifications/clipboard/etc.; prompt UI; persisted decisions; auto-revoke unused; tests per permission type.
- **T-061 — Certificate error handling** *(T-039, T-022)* → AC: interstitial; scoped bypass per invariants; HSTS hosts non-bypassable; tests with bad-cert local server.
- **T-062 — HTTP auth & client cert dialogs** *(T-022)* → AC: Basic/Digest/NTLM prompt UX; client-cert chooser; origin attribution.
- **T-063 — JS dialog policy** *(T-022)* → AC: origin-labeled dialogs; spam suppression; `beforeunload` rules.
- **T-064 — Sandbox enforcement in release** *(T-006)* → AC: CI audit script fails on forbidden flags; sandbox verified per OS with test (renderer cannot read arbitrary files).
- **T-065 — Internal-page isolation tests** *(T-036)* → AC: security test suite from invariant #2 passes.
- **T-066 — URL spoofing protections** *(T-033)* → AC: IDN/homograph, userinfo, long-URL, lookalike tests; display elision rules documented.
- **T-067 — Safe Browsing client (per S-006)** *(T-007, T-039)* → AC: privacy-preserving hash-prefix lookups; interstitial; allowlist; offline behavior defined; kill switch.
- **T-068 — Media/screen capture indicators** *(T-060)* → AC: tab and toolbar indicators; stop-sharing control.
- **T-069 — Geolocation/notification backends (per S-009)** *(T-060)* → AC: working location provider or documented disabled state; OS notification bridge.

### M7 — Privacy
- **T-070 — Content blocker engine** *(T-022, T-044)* → AC: `adblock` integrated via resource-request handler; EasyList/EasyPrivacy bundled; compile off-thread; per-site toggle; benchmark: <5% page-load regression on test set.
- **T-071 — Cosmetic filtering & scriptlets** *(T-070)* → AC: injection in isolated manner; tests on fixture pages.
- **T-072 — Filter list updates** *(T-070)* → AC: signed/hash-verified updates; schedule; failure fallback.
- **T-073 — Cookie controls** *(T-045)* → AC: block-third-party/partition/clear-on-exit/per-site rules via CookieManager; UI; tests.
- **T-074 — HTTPS-only mode** *(T-022, T-039)* → AC: upgrade attempts, fallback interstitial, per-site exceptions.
- **T-075 — DoH & proxy settings** *(T-038)* → AC: DoH provider selection applied through Chromium config; system/manual/PAC proxy UI.
- **T-076 — Tracking-param stripping + referrer policy + GPC** *(T-022)* → AC: configurable lists; GPC header; tests.
- **T-077 — Privacy dashboard** *(T-070, T-073)* → AC: counts of blocked trackers/cookies per page/session; UI in toolbar & page.
- **T-078 — Fingerprinting mitigations (opt-in)** *(T-022)* → AC: documented techniques with breakage notes; toggle; tests don't break top sites in crawl.
- **T-079 — Telemetry (opt-in) & crash upload consent** *(T-013)* → AC: off by default; schema doc; data minimization review.

### M8 — Passwords & Autofill
- **T-080 — Vault + crypto** *(T-041)* → AC: AEAD storage, key in OS keychain, optional master password, zeroize; unit/fuzz tests; export/import CSV safe handling.
- **T-081 — Form detection & capture** *(T-080, T-022)* → AC: render-side or injected scripts in isolated world detect login/signup/change forms on fixture sites; "save password" prompt; blocklist.
- **T-082 — Autofill UI + OS auth gate** *(T-081)* → AC: dropdown on focus, fills correct fields, requires OS auth (where available) for reveal/fill-all; phishing/origin checks.
- **T-083 — Password manager page** *(T-080, T-036)* → AC: search/edit/delete/export/import; weak/reused report.
- **T-084 — Breach check (k-anonymity)** *(T-080)* → AC: privacy-preserving hash-prefix API; opt-in.
- **T-085 — Address/payment autofill** *(T-081)* → AC: stored encrypted; no CVC persistence; form classification tests.
- **T-086 — Passkeys/WebAuthn (per S-008)** *(T-007)* → AC: working flows or documented limitation + fallback.

### M9 — Extensions & DevTools
- **T-090 — DevTools integration** *(T-023)* → AC: F12/context "Inspect", docked/undocked, per-tab; remote debugging disabled by default, enabled via flag with localhost-only + token.
- **T-091 — Automation harness (`kestrel-testkit`)** *(T-090)* → AC: CDP/WebDriver driving for e2e; headless/headful modes.
- **T-092 — Extensions support (per S-005)** *(T-007)* → AC: documented scope; install/enable/disable UI; permissions prompt; incognito rules; sample extension loads & works (content script, action popup, storage).
- **T-093 — `declarativeNetRequest`-style bridge** *(T-092, T-070)* → AC: rules from extensions merged with content blocker safely.
- **T-094 — Developer settings/flags page** *(T-036)* → AC: runtime feature flags UI, logging toggles, UA override.
- **T-095 — Task manager** *(T-023)* → AC: per-tab CPU/memory (via available APIs/OS) and "end process".

### M10 — Account & Sync
- **T-100 — Sync protocol design (doc + review)** *(T-041)* → AC: `docs/SYNC.md` with threat model, E2EE key hierarchy, conflict strategy, data types, versioning; security review sign-off.
- **T-101 — Sync server (axum + DB)** *(T-100)* → AC: auth (passkey/OAuth/email), device registry, encrypted blob storage, rate limits, tests, Dockerfile.
- **T-102 — Client sync engine** *(T-100, T-101)* → AC: incremental sync, tombstones, offline queue, retries; property tests for convergence.
- **T-103 — Data-type adapters** *(T-102)* → AC: bookmarks, history (opt-in), open tabs, passwords, autofill, prefs, extensions list.
- **T-104 — Sync UI & key recovery** *(T-102, T-038)* → AC: sign-in, per-type toggles, status/errors, recovery key flow.
- **T-105 — Send tab / remote tabs** *(T-102)* → AC: works across 2 devices in e2e.

### M11 — Media
- **T-110 — Media baseline validation** *(T-012)* → AC: playback matrix (VP8/9, AV1, Opus, Vorbis, FLAC; MSE; WebRTC) documented incl. gaps.
- **T-111 — Media controls & keys** *(T-023)* → AC: global media control UI; hardware keys; Media Session metadata.
- **T-112 — Autoplay policy + per-site audio** *(T-049)* → AC: settings + enforcement.
- **T-113 — Codec/DRM plan implementation (per S-007/D-010)** *(T-007)* → AC: only after licensing decision; custom CEF build pipeline documented.
- **T-114 — Hardware decode validation** *(T-110)* → AC: per-OS notes, GPU blocklist behavior, fallback.

### M12 — Accessibility & i18n
- **T-120 — Shell accessibility pass** *(M3)* → AC: all chrome controls have roles/names; full keyboard operation; screen-reader smoke tests documented for NVDA/VoiceOver/Orca.
- **T-121 — Web content accessibility enablement** *(T-012)* → AC: CEF accessibility enabled; verified with screen reader on test page.
- **T-122 — i18n framework** *(T-001)* → AC: Fluent/ICU strings, locale packs, RTL mirroring, pseudo-locale CI check for hardcoded strings.
- **T-123 — IME & spellcheck validation** *(T-012)* → AC: CJK IME composition works; spellcheck dictionaries/UI per S-002.
- **T-124 — High contrast / reduced motion / text scaling** *(T-120)* → AC: respects OS settings in shell and internal pages.

### M13 — Performance
- **T-130 — Startup optimization** *(M3)* → AC: baseline + target recorded; cold start budget set (e.g., < 1.2 s to first paint on reference HW); perf CI job.
- **T-131 — Tab discarding & resource saver** *(T-023, T-047)* → AC: policy (memory pressure/idle), restore fidelity, user exceptions; tests.
- **T-132 — Memory/CPU budget tests** *(T-130)* → AC: scripted scenarios with thresholds; regression alerts.
- **T-133 — Benchmarks dashboard** *(T-130)* → AC: Speedometer/JetStream/MotionMark runs automated; results stored.

### M14 — Packaging, Updates, Release
- **T-140 — Windows installer** *(T-011)* → AC: per-user + machine install, uninstall, default-browser registration, signed (CI secret).
- **T-141 — macOS bundle, signing, notarization** *(T-011)* → AC: correct helper bundles/entitlements; notarized DMG produced in CI.
- **T-142 — Linux packages** *(T-011)* → AC: `.deb`, `.rpm`, Flatpak/AppImage; `.desktop` + MIME associations; sandbox permissions documented.
- **T-143 — Updater client + server manifest** *(T-140..142)* → AC: signed manifests, delta/full update, rollback, channel support; tests with tampered payloads (must reject).
- **T-144 — CEF upgrade automation** *(T-002)* → AC: scheduled workflow opens upgrade PRs; runbook in docs.
- **T-145 — Crash reporting pipeline** *(T-013)* → AC: Crashpad uploads (consent), symbol upload in CI, triage doc.
- **T-146 — Licenses page & SBOM** *(T-035)* → AC: `kestrel://credits` generated from `cargo about`/CEF notices; SBOM artifact per release.
- **T-147 — Enterprise policies** *(T-044)* → AC: policy ingestion (registry/plist/JSON), managed prefs UI lock indicators, ADMX template.
- **T-148 — Release channels & staged rollout** *(T-143)* → AC: nightly/beta/stable; rollout percentage; kill switch.

### M15 — Hardening & v1.0
- **T-150 — Security audit pass** → AC: threat model updated; fuzz corpora run in CI nightly; pentest checklist complete; findings triaged.
- **T-151 — Compat crawl & fixes** → AC: top-1000 crawl pass rate ≥ target; known issues tracked.
- **T-152 — Cross-platform QA sign-off** → AC: manual test plan executed; `PLATFORM_MATRIX.md` all required rows ✅.
- **T-153 — Documentation** → AC: user docs, contributor docs, security policy (`SECURITY.md`), privacy policy draft.
- **T-154 — v1.0 release candidate** → AC: DoD satisfied (below).

### Definition of Done (v1.0)
- [ ] Runs stable on Windows, macOS, Linux with a current pinned CEF
- [ ] Multi-tab/window/profile/incognito, session restore, crash recovery
- [ ] Omnibox, bookmarks, history, downloads, find, zoom, print/PDF, reader mode (if scheduled)
- [ ] Permissions, certificate handling, sandbox + site isolation verified by CI
- [ ] Ad/tracker blocking, HTTPS-only, cookie controls, privacy dashboard
- [ ] Password manager/autofill; passkeys status documented
- [ ] DevTools; extensions per documented scope
- [ ] E2EE sync (if included in v1 scope — else flagged post-v1)
- [ ] Accessibility + i18n baseline; localization in agreed locales
- [ ] Signed installers, auto-update with signature checks, crash reporting
- [ ] Threat model, security policy, SBOM, licenses page published
- [ ] All tasks in M0–M14 `done` or explicitly deferred with rationale in DECISIONS.md

---

## 15. Known CEF/Chromium Pitfalls (Read Before Debugging)

- Strict thread model; calling CEF APIs off the right thread causes crashes/hangs.
- Reference counting & object lifetimes across FFI: keep handlers alive for the browser's lifetime; avoid cycles; drop on the right thread.
- Shutdown order: close all browsers → wait for `OnBeforeClose` → `CefShutdown`. Violations → hangs/crashes.
- macOS: needs `NSApplication` subclass behaviors, helper apps with exact names, framework loader; test from a real `.app` bundle.
- Linux: sandbox needs SUID `chrome-sandbox` or user namespaces; Wayland vs X11 differences; GTK/Ozone flags.
- Windows: DPI awareness manifest; sandbox bootstrap linkage; long paths.
- Off-screen rendering (if ever used): manual IME/drag-drop/accessibility; lower perf.
- Resources/locales/`icudtl.dat`/V8 snapshot files must sit where CEF expects.
- Standard prebuilt CEF lacks proprietary codecs.
- Many Chrome-only features (sync, Safe Browsing, some UI, some APIs) are **not** present in CEF.
- Pin versions; upgrading CEF can change handler signatures — treat as a project, not a bump.

---

## 16. Kickoff Prompts for Agents

### 16.1 First-Run Prompt (any agent)
```
You are working on the Kestrel browser repository. Read AGENTS.md completely, then docs/DECISIONS.md and docs/TASKS.md
(create them from AGENTS.md §13/§14 if missing). Select the next task per §13 "Picking Work". Before coding:
1) restate the task's acceptance criteria, 2) list files/crates you will touch, 3) list risks/unknown APIs to verify.
Then implement in small commits, run `cargo xtask lint` and `cargo xtask test`, update docs, and prepare a PR using the template.
Never guess CEF/crate APIs; read the source. Never weaken a security invariant (§9).
```

### 16.2 Architect Prompt
```
Act as Architect. Resolve spikes S-001..S-009 in order of dependency, record findings in docs/spikes and decisions in
docs/DECISIONS.md, then refine the backlog in §14 (split/merge tasks, fix dependencies, add missing tasks). Produce an updated
docs/TASKS.md and PLATFORM_MATRIX.md. Do not implement features beyond prototypes needed for spikes.
```

### 16.3 Security Reviewer Prompt
```
Act as Security Reviewer. For the given PR/diff, check against AGENTS.md §9. Examine: IPC surfaces, scheme handlers, URL parsing,
permission/cert/download flows, file/OS access, dependency additions, unsafe blocks. Output: Blockers / Required changes / Suggestions,
and update docs/THREAT_MODEL.md if a new attack surface was added.
```

### 16.4 QA Prompt
```
Act as QA. For the given milestone, write/extend tests per §10 (unit, integration, e2e, security, compat). Report flaky tests,
platform differences, and gaps vs acceptance criteria. Add regression tests for every bug fixed.
```

### 16.5 Release Engineer Prompt
```
Act as Release Engineer. Own packaging/signing/updater/CI. Implement or maintain T-140..T-148. Ensure reproducible builds, secret-safe
CI, staged rollouts, and a documented CEF upgrade runbook meeting §11.
```

---

## 17. Glossary
- **CEF:** Chromium Embedded Framework — C/C++ API to embed Chromium
- **Alloy / Chrome runtime style:** CEF modes with different UI/feature integration (see S-002)
- **Request context:** CEF object holding per-profile cookies/cache/settings
- **Site isolation:** Chromium security feature isolating sites in separate processes
- **Internal pages:** privileged `kestrel://` UI pages served from embedded assets
- **Frecency:** ranking blending frequency and recency of visits
- **MOTW:** Mark-of-the-Web (Windows download origin marker)
- **E2EE:** end-to-end encryption
- **ADR:** architecture decision record (`docs/DECISIONS.md` entries)

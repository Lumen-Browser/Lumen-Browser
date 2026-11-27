# Migration Plan: CEF → Direct Chromium Embedder Layer

## 1. Purpose & Motivation

Kestrel currently embeds Chromium via **CEF (`RuntimeStyle::ALLOY`)** in `crates/cef-glue`. Moving directly to the Chromium embedder layer (`src/chrome` / `src/content`) unlocks full product-grade capabilities without CEF limitations:

- **Native Docked DevTools:** Full `DevToolsWindow` inside `ContentsContainerView` (dock right/bottom/left/undock, device toolbar toggle, built-in close button).
- **Full Extensions (MV3):** Native `extensions::ExtensionService`, Web Store compatibility, action popups, and `declarativeNetRequest`.
- **Full Media & DRM:** Direct GN build control over proprietary codecs (H.264, AAC, HEVC) and Widevine CDM (see `docs/spikes/S-007-codecs-drm.md`).
- **Native Shell & Compositor Control:** Direct control over `views::Widget`, frameless DWM/AppKit integration, `WebContents`, and `URLLoaderThrottle` pipelines.

---

## 2. Architecture Boundary (What Stays vs. What Changes)

Because Kestrel's business logic is already decoupled from CEF via `kestrel_core::BrowserEngine`, **only `crates/cef-glue` needs to be replaced**:

| Layer | Crates | Migration Impact |
|---|---|---|
| **Domain & State** | `kestrel-core` | **Unchanged** — `BrowserEngine` trait, `BrowserStore`, `Command`, `Event` |
| **Storage & Data** | `kestrel-storage`, `kestrel-passwords`, `kestrel-downloads` | **Unchanged** — SQLite repos, AEAD vault, download policy |
| **Intelligence & Policy** | `kestrel-omnibox`, `kestrel-security`, `kestrel-privacy` | **Unchanged** — URL classifier, cert/permission/spoof/Safe Browsing policies, `adblock` |
| **Internal Web UI** | `kestrel-pages` | **Unchanged** — `kestrel://` HTML/CSS/JS + `IpcDispatcher` |
| **Engine Glue** | `crates/cef-glue` → **`crates/chromium-glue`** | **Replaced** — C++/Rust FFI bridge (`cxx` + static/shared lib built by GN/Ninja) |
| **App Entry & Build** | `crates/kestrel-app`, `xtask` | **Updated** — Initialize Chromium `ContentMain` / `ChromeMain` and GN/Ninja build steps |

---

## 3. Phased Migration Roadmap

### Phase A — Chromium Source & Build Pipeline (`xtask` + GN/Ninja)
- **Goal:** Establish a reproducible Chromium build alongside Cargo.
- **Tasks:**
  1. Install `depot_tools` and fetch pinned Chromium release tag (matching `xtask/cef-version.toml` milestone or latest stable).
  2. Configure `args.gn` profiles (`dev`, `release`, `release-codecs`) in `chromium/args/`:
     - `is_official_build = true` (release), `enable_nacl = false`, `symbol_level = 1`
     - Optional codec/DRM flags per `docs/spikes/S-007-codecs-drm.md` (`proprietary_codecs = true`, `ffmpeg_branding = "Chrome"`, `enable_widevine = true`).
  3. Build `libkestrel_chromium` (shared/static library target in Chromium `BUILD.gn`) exposing a clean C++/Rust boundary.
  4. Add `cargo xtask chromium-sync` and `cargo xtask chromium-build` commands.

### Phase B — `crates/chromium-glue` (`cxx` FFI Bridge)
- **Goal:** Implement `kestrel_core::BrowserEngine` backed directly by `content::WebContents` / `BrowserContext` instead of CEF.
- **Tasks:**
  1. Define the `cxx::bridge` interface between Rust (`chromium-glue`) and C++ (`kestrel_embedder`):
     - Lifecycle: `init_chromium`, `run_message_loop`, `quit_message_loop`
     - Tabs & Navigation: `create_tab`, `close_tab`, `navigate`, `go_back`, `go_forward`, `reload`, `stop`, `set_zoom`
     - Callbacks → `kestrel_core::Event`: `OnTitleUpdated`, `OnUrlCommitted`, `OnLoadingChanged`, `OnRenderProcessGone`, `OnDownloadStarted`
  2. Implement `content::BrowserContext` per `ProfileId` (persistent on disk) and off-the-record `BrowserContext` for Incognito (`ProfileKind::Incognito`).
  3. Register `kestrel://` via `content::URLDataSource` / `URLLoaderFactory` and forward `kestrel://chrome` + `kestrel://popover` IPC to `ShellAction`.

### Phase C — Native Window Shell & Docked DevTools
- **Goal:** Replace CEF Views (`WindowShell`) with Chromium `views::Widget` / `views::WebView` and native `DevToolsWindow`.
- **Tasks:**
  1. Host `kestrel://chrome` in a top `views::WebView` (`92px` fixed height) and tab `content::WebContents` in a flex `views::WebView` below it.
  2. Enable frameless native window controls:
     - **macOS:** `NSWindowStyleMaskFullSizeContentView` + native traffic lights positioned at `y = 21px` + `NonClientFrameView` drag region.
     - **Windows:** `WM_NCHITTEST` custom caption + native DWM snap/minimize/maximize/close.
     - **Linux:** CSD / server-side frame support.
  3. Wire **`DevToolsWindow::OpenDevToolsWindow`** directly on the tab's `WebContents` so Chrome's native docked DevTools (right/bottom/left/undock, device toolbar toggle, and `×` close button) works out of the box.

### Phase D — Security, Privacy & Extensions Parity
- **Goal:** Re-attach `kestrel-security` and `kestrel-privacy` into Chromium's network and permission hooks.
- **Tasks:**
  1. **Permissions:** Hook `permissions::PermissionManager` / `ContentBrowserClient` to `kestrel_security::evaluate_permission` and the `kestrel://popover` prompt UI.
  2. **Certificates & Auth:** Hook `ContentBrowserClient::AllowCertificateError` (enforcing `CertBypassStore`, never auto-bypassing, HSTS non-bypassable) and `CreateLoginDelegate` (HTTP auth).
  3. **Privacy & Adblock:** Hook `content::URLLoaderThrottle` (`WillStartRequest` / `WillRedirectRequest`) to `kestrel-privacy` (`adblock`, HTTPS-only upgrades, tracking parameter stripping, GPC header).
  4. **Extensions (MV3):** Enable `extensions::ExtensionSystem` on persistent `BrowserContext`s (disabled in Incognito per `AGENTS.md` §9.6).

### Phase E — Packaging, Signing & Security Updates
- **Goal:** Ship signed binaries with a repeatable Chromium security-patch cadence.
- **Tasks:**
  1. Package macOS `.app` / notarized `.dmg`, Windows installer (WiX/NSIS), and Linux `.deb` / `.rpm` / AppImage with Chromium's helper binaries, `icudtl.dat`, `.pak` resources, and sandbox helpers.
  2. Verify `AGENTS.md` §9.1 security invariants (sandbox + site isolation enabled in all release builds).
  3. Automate Chromium stable milestone / security patch tracking (`≤ 7 days` SLA target per `AGENTS.md` §11).

---

## 4. Resource & Infrastructure Requirements

- **Disk space:** ~60–100 GB per OS checkout + build artifacts (`out/Release`).
- **RAM / CPU:** ≥ 32 GB RAM recommended for linking `libcef`/`chrome` + Rust workspace; use `sccache` / `reclient` in CI.
- **Cutover Strategy:** Complete — `crates/cef-glue` and CEF dependencies have been removed; `kestrel-app` and `xtask` now target `crates/chromium-glue` + `libkestrel_chromium` exclusively.

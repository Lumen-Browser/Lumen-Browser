# Architecture Decision Records (ADRs)

Pinned decisions D-001 through D-011 are defined in [AGENTS.md](../AGENTS.md#3-pinned-decisions--open-spikes). New decisions and spike resolutions are appended below.

---

## D-012 — CEF Runtime Style (Spike S-002)
- **Date:** 2026-11-26
- **Status:** Accepted
- **Context:** CEF 156 supports both Chrome runtime style and Alloy runtime style (via `BrowserViewDelegate::chrome_toolbar_type` / `WindowInfo::runtime_style`). In recent CEF versions, Chrome style is the default unless Alloy is explicitly requested, while Alloy style provides minimal chrome-less embedding for custom Views/UI.
- **Decision:** Start M1 ("Hello Chromium") with **CEF Views + Alloy style** (`RuntimeStyle::ALLOY` / `BrowserView` without Chrome toolbar) for our minimal window, while keeping `S-002` open for evaluating Chrome style vs Alloy style when we reach extensions (S-005) and PDF viewer (T-055).
- **Consequences:** Clean window with no default Chrome toolbar; full control over shell UI in M3. Extensions/PDF support will be verified in S-005 / M5.

## D-013 — Core State Threading Model (AGENTS.md §6.3)
- **Date:** 2026-11-26
- **Status:** Accepted
- **Context:** CEF requires all browser/host/Views calls to run on the CEF UI thread.
- **Decision:** Core UI/browser state mutations run on the **CEF UI thread**, with heavy I/O, database, crypto, and network work offloaded to a `tokio` runtime pool and marshaled back via CEF task posting (`cef_glue::post_ui`).
- **Consequences:** Eliminates lock contention on the UI thread and prevents accidental cross-thread CEF calls.

## D-014 — Shell UI Architecture (Spike S-003)
- **Date:** 2026-11-26
- **Status:** Accepted
- **Context:** M3 requires a cross-platform tab strip, toolbar, omnibox, and theme support.
- **Decision:** Build the M3 shell chrome using **CEF Views** (`BoxLayout`, `LabelButton`, `Textfield`, `BrowserView`) and serve internal pages (`kestrel://newtab`, `kestrel://settings`, `kestrel://version`, etc.) as web UI via a custom `SchemeHandlerFactory`.
- **Consequences:** Single-process-overhead chrome, native IME/a11y, and clean separation between native shell controls and `kestrel://` web UIs.

## D-015 — Direct Chromium Embedder Migration (`chromium-glue` + `cxx`)
- **Date:** 2026-11-26
- **Status:** Accepted
- **Context:** `docs/CHROMIUM_MIGRATION.md` specifies migrating from CEF (`cef-glue`) to a direct Chromium embedder (`chromium-glue` + `chromium/kestrel_embedder`) to unlock native docked DevTools (`DevToolsWindow`), MV3 extensions (`ExtensionSystem`), direct GN codec/DRM control, and native `views::Widget` / `URLLoaderThrottle` hooks.
- **Decision:** Keep `kestrel-core`'s `BrowserEngine` trait unchanged, implement `chromium/kestrel_embedder` (`libkestrel_chromium`) behind a clean C ABI (`kestrel_chromium_api.h`) wrapped by `cxx::bridge` in `crates/chromium-glue`, and remove `crates/cef-glue` and CEF dependencies completely.
- **Consequences:** Avoids C++ `libc++` ABI clashes (`std::__Cr` vs host `std::__1`), preserves 100% of business logic crates (`kestrel-core`, `kestrel-storage`, `kestrel-pages`, `kestrel-security`, `kestrel-privacy`, `kestrel-ext`), and compiles cleanly on both headless CI and full Chromium component builds.

## D-016 — Full `chrome/`-Layer Chromium Browser with Vivaldi-Style WebUI Shell
- **Date:** 2026-11-27
- **Status:** Accepted
- **Context:** Full web ecosystem compatibility (including Google Sign-In on `accounts.google.com`, Safe Browsing, native Chrome Sync/Extensions/Media/Autofill, and official browser branding) requires Chromium's `chrome/` browser layer rather than a minimal `content/`-only embedder. At the same time, Kestrel must preserve its exact visual identity (colors, rounded tab strip, toolbar, popovers, and `kestrel://settings`).
- **Decision:** Adopt a **Vivaldi-style WebUI shell** on top of Chromium's `chrome/` layer (`chromium/chrome_shell/`), hosting Kestrel's HTML/CSS/JS UI (`crates/kestrel-pages`, exported via `cargo xtask export-webui`) inside a privileged `chrome://kestrel-chrome` `views::WebView` in `BrowserView`, wired to `Browser` / `TabStripModel` via `content::WebUIMessageHandler`.
- **Consequences:** Supersedes the non-forking constraint in `AGENTS.md` §1 for the `chrome/` target; keeps Kestrel's exact UI pixel-for-pixel while unlocking full `chrome/` capabilities. `adblock-rust` (`kestrel-privacy`) can be linked into `chrome/` via Chromium's `rust_static_library` / `cxx` GN support in Phase 2.


# Full-Featured Web Browser — Rust + Chromium Roadmap

A phase-by-phase plan for building a complete browser as a **Rust application on top of the Chromium engine**. Chromium supplies the web platform (HTML/CSS/JS/WASM, networking, media, graphics, sandboxing). You build everything that makes it *your browser*: the shell, tab model, data stores, privacy layer, sync, security policy, packaging, and updates.

---

## 0. Strategy & Key Decisions

### 0.1 What Chromium Gives You vs. What You Build

| Area | Provided by Chromium/CEF | You build in Rust |
|---|---|---|
| HTML/CSS/JS/WASM, DOM, Web APIs | ✅ | — |
| Networking (HTTP/1-3, TLS, cache, cookies, CORS, CSP) | ✅ | Policy, proxy UI, HTTPS-only logic, filtering |
| Rendering, GPU compositing, fonts, images | ✅ | — |
| Media codecs, WebRTC, Web Audio, MSE | ✅ (codec limits, see 0.4) | Media UI, controls, DRM licensing |
| Multi-process model, site isolation, sandbox | ✅ | Correct integration & hardening |
| PDF viewer, printing, spellcheck, IME | ✅ (varies by CEF mode) | Integration & UI |
| DevTools | ✅ | Launch/integration, custom panels |
| Tabs, windows, toolbar, omnibox, menus | ❌ | ✅ |
| Bookmarks, history, downloads manager, settings | ❌ | ✅ |
| Profiles, session restore, sync | ❌ | ✅ |
| Password manager, autofill | ❌ | ✅ |
| Ad/tracker blocking | ❌ | ✅ |
| Extensions | Partial (mode-dependent) | Integration or own API |
| Safe Browsing, translate, sign-in, geolocation backends | ❌ (need keys/own services) | ✅ |
| Packaging, auto-update, crash reporting backend | ❌ | ✅ |

### 0.2 Integration Options

| Option | Description | Verdict |
|---|---|---|
| **A. CEF (Chromium Embedded Framework) + Rust bindings** | Stable embedding API (C/C++), prebuilt binaries, Rust bindings (e.g., the `cef` crate from tauri-apps/cef-rs) | ✅ **Recommended** |
| B. Fork/embed Chromium `content` module directly | Full control, but a massive build (100+ GB disk, hours per build), constant rebase burden, mostly C++ | Only for large teams |
| C. Tauri with CEF runtime | Tauri app model + CEF instead of system webview (experimental; verify status) | Possible shortcut for shell/IPC |
| D. System WebView (WebView2/WKWebView/WebKitGTK) via `wry` | Not Chromium on macOS/Linux | ❌ Doesn't meet requirement |
| E. Headless Chromium + DevTools Protocol | Automation only, not a real browser shell | ❌ |

**Decision:** Go with **CEF + Rust**. Verify these before committing, since CEF evolves quickly:
- [ ] Current state of Rust bindings (`cef`, `cef-dll-sys`), maintenance activity, supported platforms
- [ ] Which CEF **runtime style** to use: *Chrome style* (more Chrome features such as extensions/PDF/permissions UI, Chrome UI elements) vs. *Alloy style* (lighter, fully custom UI). Check CEF docs for current status of each, since Alloy's long-term future has been under discussion
- [ ] Windowed rendering vs. **off-screen rendering (OSR)** — see 0.3

### 0.3 Shell UI Architecture Options

| Approach | Pros | Cons |
|---|---|---|
| **CEF Views framework** (cross-platform native toolkit inside CEF) | Easiest to start; real windowed rendering; IME/accessibility work well | Limited styling; fewer widgets |
| **Web-based chrome UI** (tabs/omnibox as HTML/CSS/JS in a privileged CEF browser, Rust backend over IPC) | Fully customizable, fast iteration, Vivaldi/Electron-style | Must lock down privileged pages; two renderer surfaces |
| **Native Rust toolkit** (winit/tao + child windows, or egui/iced/Slint) | Single language UI | Embedding native CEF child windows in Rust toolkits is awkward; accessibility weaker |
| **Off-screen rendering into a GPU texture** (wgpu) | Total compositing control | Slower, lose some features, must hand-implement IME/input/drag-drop/accessibility |

**Recommendation:** Start with **CEF Views** to reach a working browser quickly → move to **web-based chrome UI** when you want a custom design.

### 0.4 Legal, Licensing & Service Dependencies (Decide Early)
- [ ] **Proprietary codecs (H.264, AAC, HEVC):** standard prebuilt CEF builds exclude them; you need a custom CEF build with proprietary codecs enabled and must handle patent licensing
- [ ] **DRM (Widevine):** requires a license/agreement with Google to distribute the CDM; without it Netflix/Disney+ etc. won't play
- [ ] **Google API keys / services:** sign-in, sync, Safe Browsing, translate, geolocation, and spellcheck suggestions rely on Google services — obtain your own keys or build/choose alternatives
- [ ] **Licenses:** CEF/Chromium BSD-style plus third-party notices → ship an `about:credits` / licenses page
- [ ] **Branding:** don't use Chrome/Chromium trademarks or logos; pick a name, check trademarks
- [ ] **Privacy law:** GDPR/CCPA compliance for sync/telemetry
- [ ] **Security-update obligation:** you must track and ship new Chromium/CEF releases quickly (see Phase 17)

### 0.5 Recommended Rust Stack

| Need | Crate / Tool |
|---|---|
| CEF bindings | `cef` / `cef-dll-sys` (tauri-apps/cef-rs) |
| Async runtime | `tokio` |
| Windowing (if non-Views) | `winit`, `tao` |
| UI (if native) | `egui`, `iced`, `slint`, `dioxus` |
| Accessibility (native UI) | `accesskit` |
| Database | `rusqlite` (SQLite), `redb`/`sled` (KV) |
| Serialization | `serde`, `serde_json`, `bincode`, `postcard` |
| HTTP (sync, update, services) | `reqwest`, `hyper`, `axum` (server) |
| TLS | `rustls` |
| Crypto | `ring`, `RustCrypto` (`aes-gcm`, `chacha20poly1305`, `argon2`), `age` |
| OS keychain | `keyring` |
| Directories | `directories` |
| Ad blocking | `adblock` (Brave's adblock-rust) |
| URL / PSL | `url`, `psl` |
| i18n | `fluent`, `icu` (ICU4X) |
| Logging/tracing | `tracing`, `tracing-subscriber` |
| Crash reporting | Crashpad via CEF, `sentry` |
| Fuzzing | `cargo-fuzz`, `libfuzzer-sys` |
| Packaging | `cargo-packager`, `cargo-bundle`, `cargo-wix`, `cargo-dist` |
| Updates | `self_update`, Sparkle/WinSparkle, `cargo-packager-updater` |
| Automation/testing | `chromiumoxide`, `fantoccini`/WebDriver, `cargo-nextest` |

---

## Phase 1 — Project Setup & CEF Bring-Up

- [ ] Cargo workspace layout (`browser-app`, `browser-core`, `browser-ui`, `browser-storage`, `browser-sync`, `browser-privacy`, `xtask`)
- [ ] Download/pin a specific CEF version per platform (Windows, macOS, Linux); script it in `xtask`
- [ ] Build integration: link `libcef`, copy resources (`.pak`, locales, ICU data, V8 snapshots, GPU libs)
- [ ] CEF subprocess model: separate helper executable or same-binary with `--type=` handling
- [ ] macOS: app bundle with required Helper apps (Helper, GPU, Renderer, Plugin, Alerts), framework loading
- [ ] Windows: manifest, DPI awareness, optional sandbox bootstrap
- [ ] Linux: `chrome-sandbox` (SUID/namespace sandbox), Wayland/X11 handling, GTK/Ozone settings
- [ ] `CefInitialize`, message loop integration (multi-threaded message loop vs. external pump), `CefShutdown`
- [ ] Command-line switches management (feature flags, GPU, proxy, DoH, etc.)
- [ ] Logging & tracing, `--log-file`, CEF log severity, structured Rust logs
- [ ] CI for all 3 OSes (cache CEF downloads)

**Milestone 1:** Window opens, loads `https://example.com` and a modern site, shuts down cleanly on all platforms.

---

## Phase 2 — Browser Core: Tabs, Windows & Navigation Model

- [ ] `Browser`, `Window`, `Tab`, `Profile` Rust abstractions wrapping CEF browser instances
- [ ] CEF handlers implemented in Rust: `LifeSpanHandler`, `LoadHandler`, `DisplayHandler`, `RequestHandler`, `KeyboardHandler`, `ContextMenuHandler`, `DownloadHandler`, `FindHandler`, `FocusHandler`, `JSDialogHandler`, `DragHandler`, `PermissionHandler`, `RenderHandler` (if OSR)
- [ ] Tab lifecycle: create, close, reorder, duplicate, pin, mute, move between windows, drag out to new window
- [ ] Tab groups (named, colored, collapsible), vertical tabs option, tab search
- [ ] Popup handling (`window.open`), popup blocker, target=_blank, `noopener`
- [ ] Navigation: back/forward/reload/hard reload/stop, history navigation lists, `beforeunload` handling
- [ ] Loading state, title, favicon, URL, security state updates → UI model (reactive state store)
- [ ] Multiple windows, incognito windows
- [ ] Tab discarding/sleeping (destroy browser, keep snapshot/URL/scroll) and restore
- [ ] Session restore (tabs, windows, scroll, form data where feasible) with crash-recovery
- [ ] Recently closed tabs/windows
- [ ] Handling renderer crashes ("Aw, Snap" page + reload) and unresponsive pages (wait/kill)
- [ ] Full-screen, kiosk, Picture-in-Picture integration
- [ ] Split view / side-by-side tabs (optional)
- [ ] Zoom (per-site persistent), text-only zoom
- [ ] Find in page (CEF `Find`) with highlight, match count, options
- [ ] Printing & Save as PDF (CEF print APIs), print preview UI
- [ ] Browser-wide keyboard shortcut system (customizable)
- [ ] Drag-and-drop (links/files/text to tab strip, bookmarks bar, page)
- [ ] Clipboard integration, context-menu actions (copy link, open in new tab, save image, inspect, search selection)

**Milestone 2:** Multi-tab, multi-window browsing with reliable navigation and session restore.

---

## Phase 3 — Browser Shell UI

### 3.1 Chrome UI
- [ ] Tab strip (favicons, loading spinner, audio indicator, close buttons, overflow, hover cards)
- [ ] Toolbar: back/forward/reload/home, omnibox, extensions area, profile button, menu
- [ ] Bookmarks bar, status bubble (hover link URL)
- [ ] Side panel/sidebar (bookmarks, history, reading list, downloads, assistant, extension panels)
- [ ] Themes, light/dark/system, accent colors, UI density, custom wallpapers
- [ ] Toolbar customization
- [ ] Native menus, tray/dock integration, window controls (custom title bar where desired)
- [ ] DPI scaling & multi-monitor handling
- [ ] Onboarding, default-browser prompt, import wizard

### 3.2 Omnibox
- [ ] URL vs. search classification, scheme completion (`localhost`, IPs, `host:port`)
- [ ] Inline autocomplete, suggestions from history, bookmarks, open tabs, remote search suggestions, calculator/units, site search keywords (`@bookmarks`, `@history`, `@tabs`)
- [ ] Search engine management (add/edit/default, per-profile and private-window default)
- [ ] Security indicators (lock/warning), site info popup (cert, permissions, cookies)
- [ ] Copy URL, share, QR code, "paste and go"
- [ ] Rank by *frecency*; typed-count learning; deduplication

### 3.3 Internal Pages (served via custom scheme, e.g. `myb://`)
- [ ] Register custom scheme + scheme handler factory in Rust
- [ ] `myb://newtab`, `settings`, `history`, `bookmarks`, `downloads`, `extensions`, `flags`, `version`, `credits`, `crashes`, `net-internals`, `policy`, `tasks`
- [ ] Privileged IPC for internal pages only (strict origin check; no web content access)
- [ ] New Tab Page: top sites, shortcuts, search box, wallpapers, widgets (optional)
- [ ] Error pages: DNS failure, offline, connection refused, SSL errors, crashed tab, blocked content
- [ ] Interstitials: certificate errors, phishing/malware warnings, HTTPS-only fallback

### 3.4 Utility Features
- [ ] Reader mode (article extraction e.g. Readability-style + typography controls + TTS)
- [ ] Screenshot tool (visible/full-page/region) — via DevTools protocol or CEF capture
- [ ] Task manager (per-tab CPU/memory/network; end process)
- [ ] Translate page (local model or cloud)
- [ ] QR code generator/scanner, share menu
- [ ] Command palette (Ctrl+K), quick actions
- [ ] Mouse gestures (optional)
- [ ] Page capture (MHTML/offline archive)
- [ ] Resource saver / energy saver mode

**Milestone 3:** A polished, daily-usable shell with omnibox, internal pages, and theming.

---

## Phase 4 — Profiles, Storage & Data Management

- [ ] Profile directory layout; CEF `RequestContext` per profile (separate cookies, cache, storage)
- [ ] Multiple profiles + profile switcher + guest profile
- [ ] Incognito: in-memory `RequestContext` (empty cache path), no history, isolated cookies
- [ ] SQLite schema + migrations (`rusqlite`): history, visits, bookmarks, favicons, top sites, downloads, permissions, search engines, settings, autofill, logins
- [ ] KV store for preferences and lightweight state
- [ ] Settings/preferences system (typed, observable, enterprise-overridable, per-profile vs. global)
- [ ] Encryption at rest for sensitive data (OS keychain-backed key)
- [ ] Bookmarks: folders, bookmarks bar, import/export HTML, dedupe, favicon cache, search
- [ ] History: frecency, grouping by day/site, search, delete range, "clear browsing data" with time range & data types (cookies, cache, storage, passwords, autofill)
- [ ] Reading list
- [ ] Favicon fetching & caching
- [ ] Per-site settings store (permissions, zoom, JS/images/cookies allow-block, popups, autoplay)
- [ ] Import from Chrome/Edge/Firefox/Safari/Brave (bookmarks, history, passwords, cookies, search engines)
- [ ] Export/backup/restore profile
- [ ] Storage quota visibility & clearing tools
- [ ] Data-corruption recovery (DB integrity checks, backups, safe mode)

---

## Phase 5 — Downloads & File Handling

- [ ] `DownloadHandler`: intercept, choose destination, "ask where to save," default folder
- [ ] Download manager UI: progress, speed, pause/resume/cancel, retry, open, show in folder, clear
- [ ] Resume interrupted downloads (where CEF/server supports Range)
- [ ] Dangerous-file warnings (type blocklist, executable warnings), antivirus scan hook, Mark-of-the-Web (Windows) / quarantine attribute (macOS)
- [ ] Safe Browsing download checks (Phase 8)
- [ ] Duplicate file naming, long path handling, disk-full errors
- [ ] Save page as (HTML/MHTML/PDF), save image/video/audio/link target
- [ ] `file://` browsing/directory listing, drag-and-drop file open
- [ ] External protocol handling (`mailto:`, `tel:`, app links) with prompts
- [ ] File picker integration (native dialogs via CEF `DialogHandler`)
- [ ] PDF handling: open in built-in viewer or download (viewer availability depends on CEF mode)
- [ ] Download shelf/bubble and OS notifications on completion

---

## Phase 6 — Permissions, Dialogs & Site Settings

- [ ] Permission prompts: camera, microphone, geolocation, notifications, clipboard, MIDI, screen capture, sensors, USB/Serial/HID/Bluetooth (as supported), persistent storage, auto-download, popups, protocol handlers
- [ ] Permission persistence, per-origin management, expiry/auto-revoke for unused sites
- [ ] "Quiet" prompts for abusive sites
- [ ] JS dialogs (`alert/confirm/prompt/beforeunload`) with origin attribution and spam suppression
- [ ] HTTP auth dialogs (Basic/Digest/NTLM/Negotiate), client certificate selection
- [ ] Certificate error handling (`OnCertificateError`): interstitial, no silent bypass, "proceed" only with explicit user action & scoped expiry
- [ ] Media access: device selection, indicators (recording dot), tab audio/video capture indicators
- [ ] Notifications: bridge to OS notification center (verify CEF support level; implement in Rust if needed)
- [ ] Geolocation: provide own location service/API key (Chromium's default backend needs Google keys)
- [ ] WebAuthn/passkeys UI integration (platform authenticators; verify CEF support)
- [ ] Payment Request / Credential Management (verify support; implement fallbacks)
- [ ] Site info panel: permissions toggles, cookies, certificate viewer, clear site data

---

## Phase 7 — Privacy & Content Blocking

- [ ] **Ad/tracker blocking** using `adblock` crate: EasyList/EasyPrivacy/uBlock syntax, cosmetic filtering, scriptlet injection, per-site toggles, filter list updates
- [ ] Request interception via `ResourceRequestHandler` (block, redirect, modify headers) in Rust
- [ ] Cosmetic filtering/script injection via render-process handler & injected JS (isolated)
- [ ] Third-party cookie controls (block/partition/allow per site), cookie manager UI, `CookieManager` APIs
- [ ] Tracking-parameter stripping (`utm_*`, `fbclid`, `gclid`…), referrer trimming
- [ ] HTTPS-first/HTTPS-only mode with fallback prompt; mixed-content handling
- [ ] DNS-over-HTTPS via Chromium switches/features; provider selection UI
- [ ] Global Privacy Control / DNT headers
- [ ] Fingerprinting mitigations (limited by Chromium; consider UA/client-hints reduction, canvas/audio noise via injected scripts — document trade-offs & breakage)
- [ ] Private browsing hardening (no disk cache/storage, clear on close, disable extensions by default)
- [ ] Clear-on-exit rules, per-site data retention
- [ ] Privacy dashboard (blocked trackers/ads per page & over time)
- [ ] Proxy/VPN support, Tor mode (optional): system proxy, per-profile proxy, PAC support via Chromium proxy settings
- [ ] Cookie-banner handling (optional)
- [ ] Telemetry: opt-in, minimal, privacy-preserving; crash reports with consent
- [ ] WebRTC IP leak protection modes
- [ ] Block unwanted scheme/URL abuse (`javascript:` in omnibox policy, data URL navigation limits)

---

## Phase 8 — Security Hardening & Safe Browsing

### 8.1 Process & Sandbox
- [ ] Enable the Chromium sandbox on every platform (Windows: sandbox bootstrap/lib linkage; macOS: sandbox profile; Linux: SUID or user-namespace sandbox) — verify with Rust build/link specifics
- [ ] Keep **site isolation** and process-per-site enabled; do not use `--no-sandbox`, `--disable-web-security`, or `--single-process` in production
- [ ] Separate **trusted** (internal pages, shell) from **untrusted** (web) content; distinct request contexts and strict IPC allowlists
- [ ] Validate every IPC message in Rust (never trust renderer-originating data); least-privilege handlers

### 8.2 Web Security Policy Enforcement
- [ ] Verify Chromium defaults: SOP, CORS, CSP, SRI, COOP/COEP, mixed content, SameSite cookie defaults, storage partitioning
- [ ] Custom scheme security flags (`standard`, `secure`, `CORS-enabled`, `fetch-enabled`) set carefully
- [ ] Block dangerous navigations (`file://` from web, `chrome://`-like schemes, `javascript:` from web content)
- [ ] URL spoofing defenses: IDN homograph display, lookalike URLs, URL elision rules, long-URL truncation, `about:blank` spoofing
- [ ] Certificate handling: use Chromium's verifier; show EV/OV details, error pages, HSTS; no custom trust shortcuts
- [ ] Downloads & external-app launch safeguards

### 8.3 Safe Browsing
- [ ] Phishing/malware URL protection — **not included in CEF**: integrate Google Safe Browsing API (needs key + terms), or alternatives (e.g., local hash-prefix lists, Microsoft/other feeds), with privacy-preserving lookups
- [ ] Interstitial UI, bypass logging, allowlist management
- [ ] Download reputation checks

### 8.4 Application Security (Rust)
- [ ] `#![forbid(unsafe_code)]` in crates that don't touch FFI; isolate `unsafe` FFI to a thin audited layer
- [ ] Fuzz URL/omnibox parsing, scheme handlers, IPC deserialization, import parsers, filter-list parsing, update manifests (`cargo-fuzz`)
- [ ] Dependency auditing: `cargo-audit`, `cargo-deny`, `cargo-vet`, SBOM generation
- [ ] Secure storage of secrets via OS keystore (`keyring`)
- [ ] Update-channel signature verification (Phase 17)
- [ ] Threat model document, security review checklist for every new handler
- [ ] Vulnerability disclosure policy & security contact; bug bounty (later)

---

## Phase 9 — Passwords, Autofill & Identity

- [ ] Detect login/signup/change-password forms (heuristics + optional ML), capture credentials via injected scripts in an isolated world
- [ ] Encrypted credential vault (SQLite + AEAD, key in OS keychain; optional master password)
- [ ] Autofill UI (dropdown on field focus, biometric/OS-auth gate before fill), password generator, show/copy
- [ ] Password manager UI: search, edit, export/import (CSV), breach checking (k-anonymity API like HIBP), reuse/weak password reports
- [ ] Address & payment autofill (tokenize cards; CVC re-entry; never store CVC)
- [ ] One-time code (SMS/email/TOTP) assist (optional)
- [ ] Passkeys/WebAuthn: platform authenticator integration, security keys (FIDO2/CTAP2), cross-device flows
- [ ] Federated login & Credential Management API compatibility
- [ ] Anti-phishing: warn when autofilling on lookalike domains; origin-bound credentials
- [ ] Import from other password managers/browsers

---

## Phase 10 — Extensions

- [ ] Choose strategy:
  - **Use CEF's Chrome-runtime extension support** (verify scope: which APIs/UI are available, store installation, MV3)
  - **Or implement a limited WebExtensions-compatible layer yourself** (content scripts via injection, `tabs`/`storage`/`runtime`/`webRequest`-like APIs over Rust IPC)
- [ ] Install/uninstall/enable/disable UI, permissions prompts, per-site access toggles, toolbar pinning
- [ ] Extension store strategy (use Chrome Web Store? — check terms; or host own gallery)
- [ ] Signature verification, auto-update of extensions
- [ ] Unpacked/developer mode
- [ ] Extension isolation in incognito, enterprise force-install/blocklist
- [ ] `declarativeNetRequest`-style API bridged to your Rust content blocker
- [ ] Native messaging (optional)
- [ ] User scripts (Greasemonkey-style) (optional)

---

## Phase 11 — Developer Tools & Automation

- [ ] Open built-in Chromium DevTools via CEF (docked/undocked, inspect element, per-tab)
- [ ] Remote debugging port (secured, off by default), DevTools Protocol client in Rust (`chromiumoxide`)
- [ ] "Inspect" in context menu, shortcuts (F12), view source
- [ ] Custom browser panels (optional): privacy/blocking inspector, network blocking log, extension debugging
- [ ] WebDriver / automation mode (headless/headful), CLI flags for screenshots/PDF
- [ ] Developer settings page (flags, feature toggles, logging, proxy, user-agent override)
- [ ] `myb://net-internals`, `myb://tasks`, `myb://crashes`, GPU info page
- [ ] Tracing integration (`about:tracing`-like using Chromium tracing categories)
- [ ] Performance profiling hooks (frame time, startup breakdown)

---

## Phase 12 — Sync & Cloud Services

- [ ] Account system (email/OAuth/passkey), device registry, session management
- [ ] **End-to-end encrypted** sync: bookmarks, history, open tabs, passwords, autofill, settings, extensions, reading list, tab groups
- [ ] Key management: passphrase/recovery key, key rotation, per-device keys, zero-knowledge server design
- [ ] Sync protocol: change log/CRDT, tombstones, conflict resolution, incremental sync, offline queue, retry/backoff
- [ ] Rust backend (`axum` + Postgres/SQLite), rate limiting, abuse prevention, GDPR export/delete
- [ ] Cross-device features: send tab, remote tabs, handoff
- [ ] Sync settings UI (data type toggles), status & error reporting
- [ ] Server ops: deployment, monitoring, backups, scaling plan
- [ ] Privacy policy & data retention rules

---

## Phase 13 — Media, Codecs & DRM

- [ ] Verify baseline playback in stock CEF (VP8/VP9/AV1/Opus/Vorbis/FLAC; no H.264/AAC)
- [ ] Custom CEF build with **proprietary codecs** (`GN_DEFINES="proprietary_codecs=true ffmpeg_branding=Chrome"`, `automate-git.py` build pipeline, patent licensing via MPEG LA / Via LA)
- [ ] **Widevine CDM** integration (`enable_widevine=true`, Google Widevine license agreement, CDM component loading & manifest registration, VMP/signature verification)
- [ ] Hardware video decode (VA-API/VideoToolbox/D3D11VA) — verify GPU flags and blocklists
- [ ] Autoplay policy & per-site audio settings
- [ ] Global media controls UI, hardware media keys, Media Session integration, lock-screen metadata
- [ ] Picture-in-Picture & Document PiP integration
- [ ] Tab audio indicators, mute site/tab
- [ ] Casting (Chromecast/AirPlay) — implement protocols or integrate platform APIs (optional)
- [ ] WebRTC checks: camera/mic/screen capture across OSes, echo cancellation behavior
- [ ] Live captions (OS or on-device ASR) (optional)

---

## Phase 14 — Accessibility & Internationalization

### Accessibility
- [ ] Verify web content accessibility works with NVDA/JAWS/VoiceOver/Orca (Chromium provides the tree; ensure CEF accessibility is **enabled** and platform hooks work)
- [ ] **Shell UI accessibility** (tabs, omnibox, menus, dialogs): labels/roles/focus order; if using a Rust UI toolkit use `accesskit`; Views/native/web-based UI have better support
- [ ] Full keyboard navigation of browser chrome, focus indicators, caret browsing, access keys
- [ ] High contrast/forced colors, reduced motion, text scaling, minimum font size
- [ ] Screen-reader announcements for tab changes, downloads, permissions, errors
- [ ] WCAG 2.2 AA audit for all internal pages & shell

### Internationalization
- [ ] UI localization (`fluent`/ICU MessageFormat), plural rules, RTL layout mirroring
- [ ] Accept-Language configuration, content language preferences
- [ ] Spellcheck dictionaries & multi-language (Hunspell via CEF/Chromium; verify mode support)
- [ ] IME support (windowed mode is easiest; OSR requires manual handling)
- [ ] Locale-aware formatting in shell (dates, sizes, numbers)
- [ ] Localized installers, error pages, internal pages

---

## Phase 15 — Performance & Resource Management

- [ ] Startup: lazy init, warm spare renderer, defer non-critical services, measure cold/warm start
- [ ] Memory: tab discarding/sleeping policies, per-process limits, memory-pressure handling, background tab throttling
- [ ] Energy saver / resource saver modes
- [ ] GPU configuration: blocklist handling, fallbacks, driver issues, ANGLE/Vulkan/Metal choices via switches
- [ ] Network: preconnect/prefetch, DNS prefetch (Chromium features; expose settings), proxy performance
- [ ] Prerender/speculation rules (Chromium features; verify availability in CEF)
- [ ] Rust side: avoid blocking CEF UI thread; use `tokio` off-thread; careful thread-affinity (`CefPostTask`)
- [ ] Binary size & distribution size reduction (strip, locales pruning, LTO)
- [ ] Benchmarks: Speedometer, JetStream, MotionMark, startup, page-load suite, memory per tab; CI regression dashboards

---

## Phase 16 — Testing & Quality

- [ ] Unit tests (Rust) for data layers, omnibox ranking, URL logic, filters, sync, crypto
- [ ] Integration tests: spawn CEF, drive via DevTools Protocol/WebDriver (`chromiumoxide`, `fantoccini`), assert navigation/downloads/permissions
- [ ] UI tests/screenshots (per platform) with baseline diffing
- [ ] Compatibility crawl: top-N sites, screenshot diff, JS error/console monitoring, media playback checks
- [ ] Security tests: sandbox verification, privileged-page isolation tests, IPC fuzzing, dependency audits in CI
- [ ] Accessibility tests with real screen readers
- [ ] Cross-platform matrix (Win 10/11, macOS Intel/ARM, Ubuntu/Fedora/Arch, X11 + Wayland, various GPUs/DPI)
- [ ] Crash reporting pipeline: Crashpad (via CEF) + symbol server + triage dashboard
- [ ] Release channels (Nightly → Beta → Stable), feature flags, staged rollouts, kill switches
- [ ] Beta program & feedback tooling, in-app "report issue"
- [ ] Web compatibility reports & site-specific interventions list

---

## Phase 17 — Packaging, Updates & Distribution

### 17.1 Packaging
- [ ] Windows: MSI/EXE installer (WiX/NSIS via `cargo-wix`/`cargo-packager`), per-user & system install, uninstaller, registry entries for default browser & protocol/file associations
- [ ] macOS: signed `.app` with all helper bundles, DMG/PKG, notarization, hardened runtime entitlements for CEF (JIT, etc.)
- [ ] Linux: `.deb`, `.rpm`, Flatpak, AppImage, Snap; `.desktop` file, MIME associations, sandbox permissions handling
- [ ] Code signing certificates & secure CI signing pipeline
- [ ] Bundle size management (CEF is hundreds of MB uncompressed): compression, locale pruning, delta updates

### 17.2 Auto-Update (Critical)
- [ ] Signed update manifests, TLS-pinned or signature-verified downloads, rollback protection
- [ ] Delta/differential updates, background download, apply-on-restart, silent updates
- [ ] **Chromium/CEF security release tracking:** monitor Chromium stable releases & CVEs; target shipping updated CEF within days of upstream security fixes
- [ ] Update channels and staged rollout, emergency kill switch/forced update
- [ ] Update diagnostics UI (`myb://version`), failure recovery

### 17.3 Distribution & Operations
- [ ] Default-browser registration/prompt on each OS
- [ ] OS integration: notifications, share targets, jump lists/dock menu, system proxy & cert store, keychain, print system, URL scheme handlers, file associations
- [ ] Enterprise: GPO/ADMX, MDM profiles, managed bookmarks/policies, SSO
- [ ] Website, docs, release notes, changelog, support channels, privacy policy, EULA, open-source licenses
- [ ] Telemetry/crash/update backends and monitoring
- [ ] Open-source governance (license, contributing guide, code of conduct) if applicable
- [ ] Revenue/sustainability plan (search partnerships, donations, sponsorship)

---

## Phase 18 — Differentiating Features (Optional)

- [ ] AI features: page summarization, semantic history/tab search, on-device models, writing assistance (via local LLM runtimes in Rust)
- [ ] Workspaces, tab trees, vertical tabs, split screen, tab stacking
- [ ] Customizable UI (themes, CSS/JS mods for the web-based chrome UI)
- [ ] Built-in notes, RSS reader, mail, calendar widgets
- [ ] Web apps/PWA window mode & install flow
- [ ] Built-in VPN/proxy/Tor, privacy score, tracker stats
- [ ] Time-travel/archival integration (Wayback lookup on 404)
- [ ] Page annotations/highlights, saved collections
- [ ] Voice navigation and commands
- [ ] Gemini/Gopher/IPFS protocol handlers via custom schemes

---

## Appendix A — Engine-Provided Features (Verify, Don't Rebuild)

These ship with Chromium; your job is to **test, configure, and expose settings**, not reimplement.

- **Languages & markup:** HTML5 parsing, DOM, Shadow DOM, Custom Elements, forms/validation, SVG, MathML
- **CSS:** full cascade, Flexbox, Grid/subgrid, container queries, nesting, `@layer`, `:has()`, animations, transitions, scroll-driven animations, view transitions, variables, modern color spaces
- **JavaScript/WASM:** V8 (ES2024+, modules, async), WebAssembly (SIMD, threads, GC), `Intl`
- **Networking:** HTTP/1.1, HTTP/2, HTTP/3/QUIC, TLS 1.3, ECH, cache, cookies, CORS, CSP, HSTS, WebSocket, SSE, WebTransport, Fetch, Service Workers
- **Storage APIs:** localStorage, IndexedDB, Cache API, OPFS, File System Access
- **Graphics:** GPU raster, Canvas 2D, WebGL 1/2, WebGPU, OffscreenCanvas, color management
- **Media:** HTMLMediaElement, MSE, EME (with CDM), WebRTC, Web Audio, WebCodecs, MediaRecorder
- **Device & platform APIs:** Geolocation (with backend), Gamepad, WebXR, WebUSB/Serial/HID/Bluetooth (subject to CEF support), Clipboard, Notifications, Push (subject to backend), WebAuthn
- **Security model:** sandboxing, site isolation, SOP, mixed-content rules, Trusted Types, Permissions Policy
- **Tooling:** DevTools, Lighthouse-style audits (via DevTools), tracing

> **Caveat:** CEF may not expose every Chrome feature (e.g., some Chrome-only UI, sync, Safe Browsing, certain device APIs, push). Maintain a **"CEF gaps" tracker** and test each Web API/UX you promise.

---

## Appendix B — CEF Gotchas Checklist

- [ ] Strict **thread model** (UI/IO/renderer threads); never block UI thread; post tasks correctly
- [ ] Reference counting & object lifetimes across FFI; ensure handlers outlive browsers
- [ ] Proper shutdown order (close browsers → `CefShutdown`) to avoid hangs/crashes
- [ ] Per-platform message-loop integration (esp. macOS `NSApplication`, Linux GTK/X11 vs. Wayland)
- [ ] High-DPI and multi-monitor scaling bugs
- [ ] Focus/keyboard routing between your UI and CEF views
- [ ] Popup windows and DevTools windows ownership
- [ ] Off-screen rendering performance and IME limitations
- [ ] Sandbox + Rust build configuration differences per OS
- [ ] Resource files/locales must be shipped alongside binary exactly as expected
- [ ] CEF API changes between major versions (pin version, upgrade deliberately, keep upgrade runbook)
- [ ] Debug builds are large and slow; use release CEF builds even in dev where possible

---

## Suggested Timeline (Solo / Small Team Estimates)

| Phase | Focus | Rough Duration (solo) |
|---|---|---|
| 1 | Setup & CEF bring-up | 2–4 weeks |
| 2 | Tabs/windows/navigation core | 1–2 months |
| 3 | Shell UI, omnibox, internal pages | 2–3 months |
| 4 | Profiles & storage | 1–2 months |
| 5 | Downloads | 2–4 weeks |
| 6 | Permissions & dialogs | 1 month |
| 7 | Privacy & content blocking | 1–2 months |
| 8 | Security hardening & safe browsing | 1–3 months (ongoing) |
| 9 | Passwords & autofill | 1–2 months |
| 10 | Extensions | 1–3 months |
| 11 | DevTools & automation | 2–4 weeks |
| 12 | Sync & backend | 2–4 months |
| 13 | Media/DRM/codecs | 1–2 months (+ licensing time) |
| 14 | Accessibility & i18n | 1–2 months (ongoing) |
| 15 | Performance | ongoing |
| 16 | Testing & QA | ongoing |
| 17 | Packaging & updates | 1–2 months |
| 18 | Differentiators | ongoing |

> A solo developer can realistically reach a **usable daily-driver browser in ~6–10 months** with this approach (vs. many years for a custom engine). Long-term cost is dominated by **security updates, platform quirks, and keeping up with Chromium**.

---

## Recommended Build Order (Vertical Slices)

1. **Slice 1 — "Hello Chromium":** Rust app initializes CEF, opens a window, loads a URL
2. **Slice 2 — "Tabbed Browser":** tab model, back/forward/reload, address bar, titles/favicons
3. **Slice 3 — "Usable Browser":** history, bookmarks, downloads, find, zoom, context menus, settings page
4. **Slice 4 — "Private Browser":** profiles, incognito, cookie controls, ad/tracker blocking, HTTPS-only
5. **Slice 5 — "Safe Browser":** sandbox verified, permissions, cert errors, safe browsing, internal-page isolation
6. **Slice 6 — "Power Browser":** passwords/autofill, extensions, DevTools integration, session restore
7. **Slice 7 — "Connected Browser":** E2EE sync, send-tab, import tools
8. **Slice 8 — "Media-Ready Browser":** codecs/DRM, media controls, PiP
9. **Slice 9 — "Shippable Product":** installers, signing, auto-update, crash reporting, accessibility/i18n, QA matrix

---

## Key References

| Area | Resource |
|---|---|
| CEF | bitbucket.org/chromiumembedded/cef (docs, API reference, forum, `cefsimple`/`cefclient` samples), CEF builds index (cef-builds.spotifycdn.com) |
| Rust bindings | github.com/tauri-apps/cef-rs (and `cef` crate on crates.io) |
| Chromium | chromium.org (design docs, security architecture, sandbox docs, release schedule), chromiumdash.appspot.com |
| Web standards | WHATWG HTML/URL/Fetch, W3C CSS, ECMA-262, MDN |
| Ad blocking | github.com/brave/adblock-rust, EasyList, uBlock Origin wiki |
| Extensions | Chrome Extensions docs (MV3), MDN WebExtensions |
| Security | Chromium security FAQ, OWASP ASVS, Rust Security Advisory DB |
| Examples to study | Brave, Vivaldi, Opera, Electron, Tauri, Ladybird (for contrast) |

---

## Risk Checklist

- [ ] **Security-patch treadmill:** Chromium releases fixes frequently — automated pipeline to rebuild/test/ship CEF updates is mandatory
- [ ] **Rust ↔ CEF FFI maturity:** bindings may lag or lack APIs; budget time to extend/contribute upstream
- [ ] **CEF feature gaps** vs. full Chrome (extensions, sync, safe browsing, certain APIs)
- [ ] **Cross-platform packaging complexity** (macOS helpers, Linux sandbox)
- [ ] **Codec/DRM licensing** and Google service/API-key terms
- [ ] **Large distribution size** and update bandwidth
- [ ] **Shell accessibility** if using a Rust-native UI toolkit
- [ ] **Privileged internal pages** become attack surface — strict isolation and IPC validation
- [ ] **Legal/branding/privacy compliance**

---

## v1.0 Definition of Done

- [ ] Runs stable on Windows, macOS, and Linux with current Chromium via CEF
- [ ] Tabs, windows, profiles, incognito, session restore, crash recovery
- [ ] Omnibox, bookmarks, history, downloads, find, zoom, print, PDF, reader mode
- [ ] Permissions, certificate handling, sandbox + site isolation verified
- [ ] Ad/tracker blocking, HTTPS-only, cookie controls, privacy dashboard
- [ ] Password manager/autofill, passkeys support
- [ ] Extensions (or documented limited API) and DevTools
- [ ] E2EE sync across devices
- [ ] Video/audio playback incl. adaptive streaming (+ DRM/codecs if licensed)
- [ ] Accessibility (shell + web content) and localization in top languages
- [ ] Signed installers, auto-update with security-release SLA, crash reporting
- [ ] Documented threat model, disclosure policy, and test/QA matrix passing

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


# S-003: Shell UI Approach (CEF Views vs Web Chrome UI)

**Question:** Which shell UI architecture should Kestrel use for M3 (tab strip, toolbar, omnibox, themes)?

**Method:** Evaluated CEF Views (`Window`, `Panel`, `BoxLayout`, `LabelButton`, `Textfield`, `BrowserView`) in `cef v156.7.0+156.0.31` against web-based chrome UI and native Rust toolkits.

**Findings:**
- **CEF Views:** Cross-platform native-backed layout & widgets built directly into CEF (`LabelButton`, `Textfield`, `BoxLayout`, `BrowserView`). Zero extra renderer process for chrome, native IME/accessibility, and already wired in `cef-glue`.
- **Web-based chrome UI:** Maximum styling flexibility, but requires a second privileged `BrowserView` for the chrome strip and careful input/focus/IPC isolation.

**Recommendation:** Use **CEF Views** for the M3 shell UI (tab strip, navigation toolbar, omnibox `Textfield`, theme colors), while serving `kestrel://` internal pages (`newtab`, `settings`, `version`, etc.) as web UI over `SchemeHandlerFactory`. Re-evaluate web-based chrome UI post-v1 if custom animations/chromeless effects require it. Recorded as **D-014**.

**Follow-up tasks:** T-031, T-032, T-034, T-035, T-040a.

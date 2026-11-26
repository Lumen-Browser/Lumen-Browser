# S-001: `cef` Crate Capability & Gaps

**Question:** Is `cef` (`v156.7.0+156.0.31`) usable on Windows, macOS, and Linux? Which CEF version and APIs are exposed?

**Method:** Inspected `cef v156.7.0+156.0.31` and `download-cef v3.0.1` crate sources in `~/.cargo/registry/src/`.

**Findings:**
- Pre-generated bindings exist for `aarch64-apple-darwin`, `x86_64-apple-darwin`, `x86_64-pc-windows-msvc`, `aarch64-pc-windows-msvc`, `i686-pc-windows-msvc`, `x86_64-unknown-linux-gnu`, `aarch64-unknown-linux-gnu`, and `arm-unknown-linux-gnueabi`.
- Pinned CEF version: `156.0.31` (Chromium 156).
- Exposed handlers via `wrap_*!` macros: `ImplApp`, `ImplBrowserProcessHandler`, `ImplClient`, `ImplLifeSpanHandler`, `ImplLoadHandler`, `ImplDisplayHandler`, `ImplRequestHandler`, `ImplKeyboardHandler`, `ImplFocusHandler`, `ImplContextMenuHandler`, `ImplJsdialogHandler`, `ImplFindHandler`, `ImplDragHandler`, `ImplDownloadHandler`, `ImplPermissionHandler`, `ImplWindowDelegate`, `ImplBrowserViewDelegate`.
- Exposed utilities: `cef::build_util` (macOS `.app` bundling, Linux/Windows bundling), `cef::library_loader::LibraryLoader`, `cef::sandbox::Sandbox`, `cef::application_mac::CefAppProtocol`, `cef::wrapper` (message router, resource manager).

**Gaps / Risks:**
- macOS requires an `NSApplication` subclass implementing `CefAppProtocol` (`isHandlingSendEvent` / `setHandlingSendEvent:`) and running from a `.app` bundle with 5 helper apps.
- `cef-dll-sys` requires `CEF_PATH` at build/link time.

**Recommendation:** Use `cef v156.7.0+156.0.31` + `download-cef v3.0.1` managed by `xtask`.

**Follow-up tasks:** T-010, T-011, T-012.

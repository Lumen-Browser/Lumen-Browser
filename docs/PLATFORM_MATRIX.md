# Platform Matrix

Legend: ✅ Working & verified · 🚧 Implemented / unverified on OS · ❌ Not yet implemented

| Feature / Capability | ID | macOS (arm64/x64) | Windows (x64/arm64) | Linux (X11/Wayland) | Notes |
|---|---|---|---|---|---|
| Workspace build | T-001 | ✅ | 🚧 | 🚧 | Verified on macOS arm64; Win/Linux via CI |
| CEF binary fetch (`xtask setup`) | T-002 | ✅ | 🚧 | 🚧 | Uses `download-cef` 3.0.1 + SHA1 check |
| CEF init & clean shutdown | T-010 | ✅ | 🚧 | 🚧 | |
| Subprocess dispatch & helpers | T-011 | ✅ | 🚧 | 🚧 | macOS `.app` + 5 helper bundles |
| Single window loading HTTPS URL | T-012 | ✅ | 🚧 | 🚧 | Verified with `https://example.com/` |
| Structured tracing + CEF log | T-013 | ✅ | 🚧 | 🚧 | |
| Sandbox enforcement | F-SANDBOX | ✅ | 🚧 | 🚧 | See S-004; `xtask lint` checks §9.1 |
| Core domain model & store | T-020 | ✅ | ✅ | ✅ | Pure Rust (`kestrel-core`), 6 unit tests |
| `CefEngine` + handler adapters | T-021, T-022 | ✅ | 🚧 | 🚧 | LifeSpan, Load, Display, Request, Find, Focus, Keyboard, JSDialog |
| Multi-tab & multi-window | T-023, T-024 | ✅ | 🚧 | 🚧 | Views `BrowserView` switching + multi-URL CLI |
| Navigation, popups, find, zoom, PDF | T-025..T-029 | ✅ | 🚧 | 🚧 | Download/ContextMenu/Drag/Permission handlers deferred to M3/M5/M6 |
| Direct Chromium embedder (`chromium-glue`, `libkestrel_chromium`) | MIG-A..E | ✅ | 🚧 | 🚧 | Compiled & linked against Chromium 155 on macOS arm64; `cxx::bridge` + `kestrel-{privacy,ext,update}` verified |

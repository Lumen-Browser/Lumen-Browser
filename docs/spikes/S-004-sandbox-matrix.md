# S-004: Sandbox Matrix

**Question:** How is the Chromium/CEF sandbox configured and linked on macOS, Windows, and Linux with Rust?

**Method:** Inspected `cef::sandbox::Sandbox` (`cef v156.7.0+156.0.31`) and `Settings::no_sandbox`.

**Findings:**
- **macOS:** `cef::sandbox::Sandbox` dynamically loads `libcef_sandbox.dylib` from `Chromium Embedded Framework.framework/Libraries/libcef_sandbox.dylib` inside the helper `.app` bundle and calls `cef_sandbox_initialize` before `cef::execute_process`.
- **Windows:** `Settings::no_sandbox = 0`; requires `windows_sandbox_info` (or `cef_sandbox.lib` bootstrap) in release builds.
- **Linux:** `Settings::no_sandbox = 0`; uses unprivileged user namespaces on modern kernels or SUID `chrome-sandbox`.

**Gaps / Risks:**
- Linux CI runners (Ubuntu 24.04 AppArmor) may restrict unprivileged userns; headless tests may need kernel/AppArmor config in CI.
- Must never pass `--no-sandbox` in application code (`xtask lint` enforces §9.1).

**Recommendation:** Enable `cef::sandbox::Sandbox` in `kestrel-helper` on macOS and keep `no_sandbox = 0` everywhere.

**Follow-up tasks:** T-011, T-064.

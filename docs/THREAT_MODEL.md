# Threat Model — Kestrel Browser

Maintained per `AGENTS.md` §9.12. Updated whenever a new privileged surface is added.

## Current Trust Boundaries (Direct Chromium Embedder Migration)
- **Browser Process (`kestrel`):** Trusted host process owning `BrowserStore`, `kestrel-storage`, `kestrel-privacy`, `kestrel-security`, `kestrel-ext`, `cxx::bridge` (`chromium-glue`), and `ContentMain` (`KestrelContentBrowserClient`).
- **Renderer / GPU / Utility Subprocesses:** Untrusted/sandboxed Chromium processes executing web content (`enable_sandbox = true`, `enable_site_isolation = true` enforced).
- **Security Invariants Enforced:**
  - Sandbox & site isolation are **never** disabled (`xtask lint` checks `crates/` and `chromium/` against §9.1 forbidden flags).
  - `kestrel://` `URLDataSource` strictly rejects non-`kestrel://` schemes (`ShouldServiceRequest`) and enforces `INTERNAL_CSP`; privileged IPC is origin-allowlisted and rate-limited (`IpcDispatcher`).
  - Certificate errors never auto-bypass (`AllowCertificateError` delegates to `CertBypassStore`, and `strict_enforcement` / HSTS is non-bypassable).
  - Extensions (`ExtensionSystem` / `kestrel-ext`) are disabled in Incognito (`IsOffTheRecord()`).
  - Signed updates (`kestrel-update`) enforce HTTPS URLs, Ed25519 signatures, and semver downgrade protection.
  - Remote debugging is disabled by default.

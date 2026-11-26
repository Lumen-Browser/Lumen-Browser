# Threat Model — Kestrel Browser

Maintained per `AGENTS.md` §9.12. Updated whenever a new privileged surface is added.

## Current Trust Boundaries (Phase 1)
- **Browser Process (`kestrel`):** Trusted, unsandboxed host process owning UI loop, CLI flags, and future storage/IPC.
- **Renderer / GPU / Utility Subprocesses (`kestrel-helper`):** Untrusted/sandboxed Chromium processes executing web content.
- **Security Invariants Enforced in Phase 1:**
  - Sandbox is **never** disabled (`no_sandbox = 0`, forbidden flags checked by `cargo xtask lint`).
  - No custom `kestrel://` scheme or privileged IPC is exposed yet (added in M3).
  - Remote debugging is disabled by default.

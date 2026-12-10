# Security Policy

Security is critical to **Lumen Browser**. We appreciate the community's help in keeping users safe.

## Reporting a Vulnerability

**Please do NOT open public GitHub issues for security vulnerabilities** (such as sandbox escapes, privileged IPC flaws, XSS, certificate bypasses, or memory safety bugs).

Instead, please report them privately using **GitHub Private Vulnerability Reporting**:

1. Go to the repository's **Security** tab on GitHub.
2. Click **Report a vulnerability** (enabled under *Settings → Code security → Private vulnerability reporting*).
3. Provide a clear description, reproduction steps or proof-of-concept, and any affected platforms/versions.

We will acknowledge your report as soon as possible and work with you to understand and resolve the issue before any public disclosure.

## Security Invariants

Lumen Browser enforces strict security boundaries:

- **Chromium Sandbox & Site Isolation:** Always enabled in release builds across all platforms.
- **Privileged IPC Isolation:** Only internal `kestrel://` origins may invoke privileged IPC; web origins (`http://`, `https://`, `file://`) have zero access.
- **Certificate Errors:** Never auto-bypassed.
- **Private Spaces / Incognito:** Isolated request contexts with zero disk persistence.

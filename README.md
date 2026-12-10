# Lumen Browser

A fast, privacy-focused, cross-platform desktop web browser built with **Rust** and **Chromium**.

- **Chromium** powers the web platform (Blink, V8, networking, sandboxing).
- **Rust** powers the browser product: core domain model, storage, ad & tracker blocking, security policies, password vault, self-hosted E2EE sync, and build automation (`xtask`).

---

## Screenshots & Demo

> *Screenshots and demo GIFs coming soon.*
>
> <!-- Example:
> ![Lumen Browser](docs/assets/lumen-preview.png)
> -->

---

## Key Features

- **Vertical & Horizontal Tabs** — Collapsible/auto-hide vertical sidebar, tab groups, and drag-to-reorder.
- **Lumen Spaces** — Isolated workspaces (e.g., Personal, Work) with per-space themes and optional biometric/password lock.
- **Built-in Ad & Tracker Blocking** — Powered by `adblock-rust` with per-site shields, EasyList/EasyPrivacy/uBlock filter lists, and tracking-parameter stripping.
- **Self-Hosted E2EE Sync** — End-to-end encrypted sync (`ChaCha20-Poly1305`) for bookmarks, history, preferences, themes, and spaces.
- **Link Preview & Color Picker** — Quick hover/preview overlays and dynamic theming.

---

## Tech Stack

| Layer | Technology |
| :--- | :--- |
| **Web Engine** | Chromium (Blink, V8, Network Service, Sandbox) |
| **Browser Core & Services** | Rust (`tokio`, `rusqlite`, `ring`, `argon2`, `adblock`, `axum`) |
| **FFI Bridge** | `cxx` / `cxx-build` (`chromium-glue`, `adblock_ffi`) |
| **Build & Automation** | `cargo xtask`, `gn`, `autoninja`, `depot_tools` |

---

## Quick Start (Local Dev Build)

### 1. Clone the repository

```bash
git clone https://github.com/Lumen-Browser/Lumen-Browser.git
cd Lumen-Browser
```

### 2. Install prerequisites

- **Rust** (stable toolchain pinned by `rust-toolchain.toml` via [rustup](https://rustup.rs/))
- **Git & Python 3**
- **macOS:** Full Xcode (`xcode-select -p` → `/Applications/Xcode.app/Contents/Developer`)
- **Windows:** Visual Studio 2022 ("Desktop development with C++") + Windows 10/11 SDK
- **Linux:** `clang`, `lld`, `pkg-config`, `ninja-build`, `libgtk-3-dev`, `libnss3-dev`

### 3. Run Rust checks & tests (fast, no Chromium build required)

```bash
cargo fmt --check
cargo clippy --workspace --all-targets -- -D warnings
cargo test -p kestrel-core -p kestrel-omnibox -p kestrel-privacy -p kestrel-security
```

### 4. Build & run the full browser (with Chromium)

```bash
# Sync Chromium source (or point to an existing checkout with --src) and build libkestrel_chromium
cargo xtask setup --profile dev

# Build, stage resources, and launch Lumen Browser
cargo xtask run
```

---

## Contributing & Documentation

We welcome contributions! Please read these before opening a PR:

- [ARCHITECTURE.md](ARCHITECTURE.md) — Codebase map and where everything lives
- [CONTRIBUTING.md](CONTRIBUTING.md) — Fork/PR workflow, code style, commit conventions, and testing
- [SECURITY.md](SECURITY.md) — How to report security vulnerabilities privately
- [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md) — Community standards

Licensed under the terms in [LICENSE](LICENSE).

# Lumen Browser

A fast, privacy-focused desktop web browser built on **Chromium** with a custom **C++/Rust** shell (`chrome_shell` + `lumen_adblock_ffi`).

---

## Features

- **Vertical & Horizontal Tabs** — Switchable tab strip with collapsible/auto-hide vertical sidebar, tab groups, and drag-to-reorder or drag-to-group.
- **Lumen Spaces** — Per-profile workspaces (e.g., Personal, Work) with isolated tabs, tab groups, themes, and optional biometric/password lock.
- **Built-in Ad & Tracker Blocking** — Powered by `adblock-rust` (`lumen_adblock_ffi`) with per-site shields, EasyList/EasyPrivacy/uBlock filter lists, cosmetic CSS/scriptlet injection, and tracking-parameter stripping.
- **Tab Resource Usage** — Live per-tab **RAM** and **CPU (%)** metrics in the tab hover card, plus Memory Saver enabled by default for inactive tabs.
- **Downloads & Media** — Floating download progress button in vertical tabs mode, Picture-in-Picture, and full media codec support.
- **In-App Updater** — Checks [GitHub Releases](https://github.com/Lumen-Browser/Lumen-Browser/releases) from **Settings → About Lumen**.
- **Lumen Sync** — Self-hosted end-to-end encrypted sync client (`ChaCha20-Poly1305`) for bookmarks, history, preferences, themes, and spaces.

---

## Repository Structure

```
Lumen-Browser/
├── chromium/
│   ├── chrome_shell/          # Custom C++/ObjC++ browser shell (Spaces, Sync, Adblock, Updater, UI)
│   ├── adblock_ffi/           # Rust FFI crate wrapping adblock-rust
│   ├── adblock_lists/         # Bundled filter lists (EasyList, EasyPrivacy, uBlock)
│   ├── args/                  # Reference GN build args (dev, release, release-codecs)
│   └── lumen-chromium.patch   # Patch applied on top of upstream Chromium
├── crates/                    # Rust workspace crates
├── packaging/                 # macOS, Windows, and Linux packaging assets
├── scripts/
│   └── setup_chromium.py      # Builds adblock_ffi, symlinks chrome_shell, and applies lumen-chromium.patch
└── AGENTS.md                  # Architecture, coding standards, and project conventions
```

---

## Building from Source

### Prerequisites

- **Rust** (stable toolchain via `rustup`)
- **depot_tools** (`gn`, `autoninja`, `gclient`)
- A **Chromium** checkout at `third_party/chromium/src`
- On macOS: Xcode / Command Line Tools

### Setup & Build

```bash
# 1. Build lumen_adblock_ffi, link chrome_shell, and apply lumen-chromium.patch
python3 scripts/setup_chromium.py

# 2. Configure GN (example for macOS arm64 Release)
cd third_party/chromium/src
gn gen out/Release --args='target_cpu="arm64" is_debug=false is_official_build=true is_component_build=false use_thin_lto=true proprietary_codecs=true ffmpeg_branding="Chrome" symbol_level=0 use_siso=false'

# 3. Build Lumen
autoninja -C out/Release chrome
```

### macOS App Bundle Note

When copying `out/Release/Lumen.app` to `/Applications/Lumen.app` locally, ensure `Lumen Framework` has `@loader_path/Libraries` in its `LC_RPATH` and is signed:

```bash
/usr/bin/install_name_tool -add_rpath @loader_path/Libraries "/Applications/Lumen.app/Contents/Frameworks/Lumen Framework.framework/Versions/160.0.8189.0/Lumen Framework"
/usr/bin/codesign --force --deep --sign - "/Applications/Lumen.app"
```

---

## Documentation & License

- See [AGENTS.md](AGENTS.md) for architecture and contributor guidelines.
- Licensed under the terms in [LICENSE](LICENSE).

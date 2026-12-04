# Building, Distributing & Updating Lumen Browser

Lumen Browser uses **GitHub Releases** (`Sidharth-Prabhu/Lumen-Browser`) as its update source of truth.

---

## 1. Update System Architecture

- **Current Version:** Defined by `kLumenVersion` in [`chromium/chrome_shell/lumen_update_service.h`](../chromium/chrome_shell/lumen_update_service.h) (currently `0.1.0`).
- **Update Checker (`LumenUpdateService`):**
  - Queries `https://api.github.com/repos/Sidharth-Prabhu/Lumen-Browser/releases/latest` 8 seconds after startup, every 6 hours, and on demand from Settings.
  - Compares semantic versions (`major.minor.patch`) against `kLumenVersion` and skips `draft` and `prerelease` GitHub releases.
  - Automatically selects the best matching release asset for the current OS and CPU architecture, or falls back to the GitHub Release page.
- **UI Entry Points:**
  - **Tab Strip (`LumenUpdateButton`):** Hidden when up to date; displays an outlined `Update vX.Y.Z` button in the vertical tab strip when a newer release is available. Clicking it opens an update bubble with release notes and **Download** / **Notes** / **Later** actions.
  - **Settings → About Lumen:** Displays the current Lumen version, live GitHub update status, a **Check for updates** button, and an **Update to vX.Y.Z** action when an update is available.

---

## 2. Building & Packaging for All Platforms

On every platform, run the setup helper from the repository root first to build `chromium/adblock_ffi`, stage the native library into `chromium/chrome_shell/prebuilt/<os>/`, link `chrome/browser/ui/kestrel_shell`, and apply `chromium/lumen-chromium.patch`:

```bash
python3 scripts/setup_chromium.py
```

*(On Windows, use `python scripts\setup_chromium.py`.)*

### macOS (Apple Silicon & Intel)

1. Configure and build an official release in `third_party/chromium/src`:
   ```bash
   gn gen out/Release --args='target_cpu="arm64" is_debug=false dcheck_always_on=false is_component_build=false is_official_build=true chrome_pgo_phase=0 use_thin_lto=false symbol_level=0'
   autoninja -C out/Release chrome
   ```
   *(Use `target_cpu="x64"` for Intel Macs.)*
2. Sign and notarize `out/Release/Lumen.app` with your Apple Developer ID certificate (`codesign --deep --options runtime`, `xcrun notarytool submit`).
3. Package into a `.dmg`:
   ```bash
   hdiutil create -volname "Lumen" -srcfolder out/Release/Lumen.app -ov -format UDZO Lumen-v0.1.1-mac-arm64.dmg
   ```

### Windows (x64)

Prerequisites: Visual Studio 2022 (Desktop C++ workload + Windows 10/11 SDK), `depot_tools`, and Rust (`x86_64-pc-windows-msvc`).

1. Configure and build an official release + installer in `third_party\chromium\src`:
   ```bat
   gn gen out\Release --args="target_cpu=\"x64\" is_debug=false dcheck_always_on=false is_component_build=false is_official_build=true symbol_level=0"
   autoninja -C out\Release chrome mini_installer
   ```
2. Sign the installer/binaries with Authenticode (`signtool.exe`).
3. Name the installer/archive `Lumen-v0.1.1-win-x64-setup.exe` (or `.msi` / `.zip`).

### Linux (x64)

1. Configure and build an official release in `third_party/chromium/src`:
   ```bash
   gn gen out/Release --args='target_cpu="x64" is_debug=false dcheck_always_on=false is_component_build=false is_official_build=true symbol_level=0'
   autoninja -C out/Release chrome
   ```
2. Package into `.AppImage`, `.deb` (`autoninja -C out/Release chrome/installer/linux:stable_deb`), or `.tar.gz`, e.g. `Lumen-v0.1.1-linux-x64.AppImage`.

---

## 3. Release Asset Naming Conventions

`LumenUpdateService` scores and auto-selects release assets by filename:

| Platform / Arch | Recommended Filename Pattern |
|---|---|
| macOS (Apple Silicon) | `Lumen-vX.Y.Z-mac-arm64.dmg` (or `.zip`) |
| macOS (Intel) | `Lumen-vX.Y.Z-mac-x64.dmg` (or `.zip`) |
| Windows (x64) | `Lumen-vX.Y.Z-win-x64-setup.exe` (or `.msi` / `.zip`) |
| Linux (x64) | `Lumen-vX.Y.Z-linux-x64.AppImage` (or `.deb` / `.tar.gz`) |

Checksum files (`.sha256`, `.sig`, `.asc`, `.txt`) are automatically ignored by the asset selector so users always download the installer/archive.

---

## 4. Strong Update Cycle

1. **Bump Version:** Update `kLumenVersion` in [`chromium/chrome_shell/lumen_update_service.h`](../chromium/chrome_shell/lumen_update_service.h) (e.g., `"0.1.0"` → `"0.1.1"`).
2. **Commit & Tag:**
   ```bash
   git add -A
   git commit -m "chore(release): bump version to v0.1.1"
   git tag v0.1.1
   git push origin main --tags
   ```
3. **GitHub Release Workflow:** Pushing a `v*.*.*` tag triggers [`.github/workflows/release.yml`](../.github/workflows/release.yml), which creates the GitHub Release and generates release notes.
4. **Upload Signed Assets & Checksums:** Attach the signed platform installers and a `SHA256SUMS.txt` file to the GitHub Release.
5. **Pre-releases & Rollout:** Mark test builds as **Pre-release** on GitHub until verified; `LumenUpdateService` only prompts users for full releases.
6. **Chromium Security Cadence:** Monitor [`.github/workflows/chromium-security-watch.yml`](../.github/workflows/chromium-security-watch.yml) and cut a patch release (`v0.1.x`) within 7 days of upstream Chromium security advisories.

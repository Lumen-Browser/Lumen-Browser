# Chromium Engine Upgrade Runbook (For Agents)

Use this guide whenever upgrading `third_party/chromium/src` to a new Chromium release tag **without losing any Lumen Browser customizations**.

> **Prerequisite:** Read [`docs/LUMEN_CHROMIUM_CHANGES.md`](LUMEN_CHROMIUM_CHANGES.md) first so you know every file and feature Lumen modifies.

---

## 1. Pre-Upgrade Snapshot
Before touching `third_party/chromium/src`, export the current diff as a backup patch:
```bash
git -C third_party/chromium/src diff > chromium/lumen-chromium.patch.bak
```
Verify `chromium/chrome_shell/` is symlinked (not copied) at `third_party/chromium/src/chrome/browser/ui/kestrel_shell`:
```bash
ls -ld third_party/chromium/src/chrome/browser/ui/kestrel_shell
```

---

## 2. Fetch & Sync the New Chromium Tag
1. Fetch the target tag (shallow clone to keep disk usage minimal):
   ```bash
   cd third_party/chromium/src
   git fetch origin tag <NEW_TAG> --depth=1
   ```
2. Stash or reset local changes in `third_party/chromium/src`, check out `<NEW_TAG>`, and sync dependencies:
   ```bash
   git checkout -f <NEW_TAG>
   cd ..
   PATH="/Users/sidharth/development/Lumen-Browser/third_party/depot_tools:$PATH" gclient sync --with_branch_heads --with_tags --no-history
   ```
3. Run hooks:
   ```bash
   PATH="/Users/sidharth/development/Lumen-Browser/third_party/depot_tools:$PATH" gclient runhooks
   ```

---

## 3. Re-Apply Lumen Customizations
1. Ensure the `kestrel_shell` symlink still points to `Lumen-Browser/chromium/chrome_shell`:
   ```bash
   ln -sfn /Users/sidharth/development/Lumen-Browser/chromium/chrome_shell third_party/chromium/src/chrome/browser/ui/kestrel_shell
   ```
2. Apply `chromium/lumen-chromium.patch` (use `--3way` or `reject` and resolve any upstream conflicts manually):
   ```bash
   git -C third_party/chromium/src apply --reject --whitespace=fix ../../chromium/lumen-chromium.patch
   ```
3. Check for any `.rej` files (`find third_party/chromium/src -name "*.rej"`). For each conflict, port the change using [`docs/LUMEN_CHROMIUM_CHANGES.md`](LUMEN_CHROMIUM_CHANGES.md) as the specification.

---

## 4. Known Build Gotchas to Check After Upgrading
- **macOS SDK / `ld64.lld` `.tbd` compatibility:** If `ld64.lld` fails with `unknown target arm64e.x1-macos` on Xcode 27+ SDKs, symlink `MacOSX26.5.sdk` into `out/<Dir>/sdk/xcode_links/MacOSX26.5.sdk` and set `mac_sdk_path = "//out/<Dir>/sdk/xcode_links/MacOSX26.5.sdk"` in `args.gn`.
- **`v8/tools/metagen/compile_flags.py`:** If `//v8:run_metagen` fails looking for `sdk/xcode_links` in its temp dir, ensure `compile_flags.py` copies both `xcode_links` and `sdk/xcode_links`.
- **Settings CSS lint (`stylelint`):** Chromium's `lint_css` requires short hex colors (`#fff`, not `#ffffff`).
- **Non-syncable prefs:** `prefs::kLumenDynamicTheme` must be registered without `SYNCABLE_PREF` unless added to `chrome_syncable_prefs_database.cc`.
- **API drift in `chromium/chrome_shell/`:** Verify `BrowserWindowInterface*`, `TabStripModel`, `ThemeService::SetUserColor`, and `FaviconDriverObserver::OnFaviconUpdated` signatures against the new Chromium headers.

---

## 5. Build, Verify & Update Patch
1. Regenerate GN and build `out/Default` (fast component build for verification):
   ```bash
   cd third_party/chromium/src
   PATH="/Users/sidharth/development/Lumen-Browser/third_party/depot_tools:$PATH" gn gen out/Default
   PATH="/Users/sidharth/development/Lumen-Browser/third_party/depot_tools:$PATH" autoninja -C out/Default chrome
   ```
2. Verify all Lumen features in `out/Default/Lumen.app`:
   - Branding displays **Lumen** (`Lumen.app`, menu bar, `lumen://settings/help`).
   - `lumen://settings` renders with the clean adaptive Light/Dark UI and **Dynamic Theme** toggle under Appearance.
   - Dynamic Theme updates the top bar and tab strip when switching sites.
   - Pill-shaped tabs (20% narrower) with hover hit-testing, infinity (`∞`) loading spinner, and hidden favicon during loading.
3. Build production `out/Release/Lumen.app`:
   ```bash
   PATH="/Users/sidharth/development/Lumen-Browser/third_party/depot_tools:$PATH" autoninja -C out/Release chrome
   ```
4. Refresh `chromium/lumen-chromium.patch` and commit to `Lumen-Browser`:
   ```bash
   git -C third_party/chromium/src diff > chromium/lumen-chromium.patch
   ```

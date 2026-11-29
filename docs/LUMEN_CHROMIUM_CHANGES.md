# Lumen Browser — Chromium Customizations & Production Build Reference

This document records all customizations applied on top of Chromium (`third_party/chromium/src`) and in `chromium/chrome_shell/`, along with production build requirements.

---

## 1. Branding & Identity
- **`chrome/app/theme/chromium/BRANDING`**:
  - `COMPANY_FULLNAME=Lumen`, `COMPANY_SHORTNAME=Lumen`
  - `PRODUCT_FULLNAME=Lumen`, `PRODUCT_SHORTNAME=Lumen`
  - `PRODUCT_INSTALLER_FULLNAME=Lumen Installer`, `PRODUCT_INSTALLER_SHORTNAME=Lumen Installer`
  - `MAC_BUNDLE_ID=org.lumenbrowser.Lumen`
- **`chrome/app/chromium_strings.grd`**:
  - User-facing `Chromium` strings replaced with `Lumen` (preserving `ChromiumOS` and XML attributes).

---

## 2. Custom `lumen://` Internal Scheme
- **`chrome/common/chrome_content_client.cc`**:
  - Added `"lumen"` to `kChromeStandardURLSchemes`.
- **`chrome/browser/chrome_content_browser_client.cc`**:
  - Registered `HandleLumenURL` / `HandleLumenURLReverse` in `BrowserURLHandlerCreated` to rewrite `lumen://` ↔ `chrome://`.
- **`components/omnibox/browser/location_bar_model_impl.cc`**:
  - In `LocationBarModelImpl::GetFormattedURL`, rewrites `chrome://` scheme to `lumen://` for display in the address bar (steady-state and focused).

---

## 3. Tab Strip, Tabs & Loading Indicator
- **`chrome/browser/ui/views/tabs/common/horizontal_tab_style_views.cc`**:
  - `HorizontalTabStyleViews::GetPath` renders `kHighlight`, `kBorder`, and `kActiveTab` as floating pill-shaped tabs (`pill_radius = tab_height / 2.0f`) while keeping `kHitTest` bottom corner radii at `0.0f` for reliable hover/click hit-testing.
- **`chrome/browser/ui/tabs/tab_style.cc`**:
  - Reduced `kTabWidth` by 20% (`232` → `186` DIP).
- **`chrome/browser/ui/views/tabs/tab/tab_icon.cc`**:
  - `TabIcon::OnPaint` skips painting the favicon and attention indicator while `GetShowingLoadingAnimation()` is true.
- **`ui/gfx/paint_throbber.cc`**:
  - `PaintThrobberSpinningWithState` draws an animated infinity (`∞`) loading spinner using `SkPathBuilder` + `SkPathMeasure` across the browser UI.

---

## 4. Settings UI & Dynamic Theme (`lumen://settings`)
- **Adaptive Light/Dark Settings Layout** (`chrome/browser/resources/settings/`):
  - `settings_vars.css`: Flat cardless variables (`--cr-card-shadow: none`, `--cr-separator-line`), indigo toggles/links (`#3b49df` light / `#6366f1` & `#818cf8` dark), pill select backgrounds.
  - `settings_ui/settings_ui.css`: Clean `#fff` (light) / `#16171b` (dark) background, `224px` sidebar width, subtle bottom border on `cr-toolbar`.
  - `settings_menu/settings_menu.css`: Rounded (`8px`) sidebar items with soft active pill (`#f6f7f9` light / `#25272e` dark).
  - `settings_page/settings_section.css`: Borderless transparent section containers and `18px` semi-bold section titles.
- **Dynamic Theme** (`lumen.dynamic_theme`):
  - `chrome/common/pref_names.h`: `prefs::kLumenDynamicTheme = "lumen.dynamic_theme"`.
  - `chrome/browser/ui/browser_ui_prefs.cc`: Registered as a local (non-syncable) boolean pref (`RegisterBooleanPref(prefs::kLumenDynamicTheme, false)`). **Do not** pass `pref_registration_flags` (`SYNCABLE_PREF`) unless also added to `chrome_syncable_prefs_database.cc`.
  - `chrome/browser/extensions/api/settings_private/prefs_util.cc`: Allowlisted `prefs::kLumenDynamicTheme` as `settings_api::PrefType::kBoolean`.
  - `chrome/browser/resources/settings/appearance_page/appearance_page.html.ts`: Added `<settings-toggle-button id="dynamicThemeToggle" pref-key="lumen.dynamic_theme" ...>` below `#themeRow`.
  - `chromium/chrome_shell/lumen_dynamic_theme_controller.h/.cc`: Observes `TabStripModel`, `WebContents` (`DidChangeThemeColor`, `DidFinishNavigation`, `DocumentOnLoadCompletedInPrimaryMainFrame`), `favicon::FaviconDriverObserver::OnFaviconUpdated`, and `prefs::kLumenDynamicTheme`. Extracts `<meta name="theme-color">` or falls back to the dominant vibrant favicon color, applying it via `ThemeService::SetUserColor(...)`.
  - `chrome/browser/ui/views/frame/browser_view.h/.cc` & `BUILD.gn`: Instantiates `lumen::LumenDynamicThemeController` per `BrowserView` and depends on `//chrome/browser/ui/kestrel_shell:chrome_shell`.

---

## 5. Production Build & Packaging Checklist
1. **Use the Release GN configuration (`out/Release/args.gn`)** — never ship `out/Default` (which has `dcheck_always_on = true` and `is_component_build = true`, severely degrading Speedometer/runtime performance):
   ```gn
   target_cpu = "arm64"
   is_debug = false
   dcheck_always_on = false
   is_component_build = false
   is_official_build = true
   chrome_pgo_phase = 0
   use_thin_lto = false
   symbol_level = 0
   use_siso = false
   mac_sdk_path = "//out/Release/sdk/xcode_links/MacOSX26.5.sdk"
   ```
2. **Build production `Lumen.app`:**
   ```bash
   PATH="/Users/sidharth/development/Lumen-Browser/third_party/depot_tools:$PATH" autoninja -C /Users/sidharth/development/Lumen-Browser/third_party/chromium/src/out/Release chrome
   ```
3. **Code signing & notarization (macOS):**
   - Sign and notarize `out/Release/Lumen.app` using `packaging/macos/sign-and-notarize.sh` with Developer ID credentials from `.env` (never commit `.env` or certificates).
4. **Patch tracking:**
   - Keep `chromium/lumen-chromium.patch` up to date whenever editing files inside `third_party/chromium/src`:
     ```bash
     git -C third_party/chromium/src diff > chromium/lumen-chromium.patch
     ```

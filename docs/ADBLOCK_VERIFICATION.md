# Lumen Adblocker — Cross-Verification Checklist

> **Purpose:** Use this checklist during development to cross-verify that every planned feature, edge case, and UI control is implemented and tested.

---

## Phase 1: Core Engine & Filter List Infrastructure
- [x] `LumenAdblockEngine` implemented in C++ (`chromium/chrome_shell/lumen_adblock_engine.h/.cc`) and compiles cleanly into `Lumen.app`
- [x] Baseline Moderate (EasyList + EasyPrivacy + Peter Lowe's patterns) and Strict (Annoyances, CMP/Cookie Banners, Telemetry, Scriptlets) rulesets bundled in `LumenAdblockEngine`
- [x] `LumenAdblockService` (`lumen_adblock_service.h/.cc`) compiles custom filters asynchronously on `base::ThreadPool` without blocking UI/IO
- [x] Pref `lumen.adblock.level` registered (`0 = No Restriction`, `1 = Moderate`, `2 = Strict`, default `1`)
- [x] Pref `lumen.adblock.site_exceptions` registered and persisted across browser restarts
- [x] Pref `lumen.adblock.custom_filters` registered and compiled into the engine
- [x] Pref `lumen.adblock.stats` tracks `total_blocked`, `ads_blocked`, `trackers_blocked`, and `params_stripped`

## Phase 2: Network Request Interception
- [x] `LumenAdblockURLLoaderThrottle` attached in `ChromeContentBrowserClient::CreateURLLoaderThrottles()`
- [x] **No Restriction (`0`):** Bypasses network blocking, parameter stripping, and `Sec-GPC` injection
- [x] **Moderate (`1`):** Blocks Moderate ad/tracker rules + strips tracking query parameters (`utm_*`, `fbclid`, `gclid`, `msclkid`, `igshid`, etc.)
- [x] **Strict (`2`):** Blocks Moderate + Strict annoyance/CNAME/telemetry rules + strips tracking params + injects `Sec-GPC: 1` header
- [x] Per-site allowlist (`site_exceptions`) bypasses network blocking for that origin
- [x] `LumenAdblockTabHelper` updates per-tab blocked counts and blocked domain list on UI thread

## Phase 3: Cosmetic Filtering & Scriptlets
- [x] Cosmetic CSS injected on `DOMContentLoaded` via isolated world (`world_id=1`, bypassing page CSP)
- [x] **No Restriction (`0`):** No cosmetic CSS or scriptlets injected
- [x] **Moderate (`1`):** Standard element-hiding CSS injected
- [x] **Strict (`2`):** Aggressive cosmetic hiding (cookie banners, annoyances, sponsored cards) + scriptlets injected
- [x] Core scriptlets supported: `abort-on-property-read`, `abort-on-property-write`, `set-constant`, `nowebrtc`, `window.open-defuser`
- [x] Internal/non-HTTP(S) origins (`lumen://`, `chrome://`, `chrome-extension://`, `devtools://`) are never modified

## Phase 4: Browser UI — Shields, Settings & Stats
- [x] **Lumen Shields** (`kActionLumenShields`) registered in `chrome_action_id.h`, `browser_actions.cc`, `toolbar_pref_names.cc` (pinned by default), and **Your Lumen** in Customize Lumen -> Toolbar
- [x] `LumenShieldsBubbleView` displays site host, **Shields UP / DOWN** toggle, live per-tab blocked counts, 3-way level selector (**Off / Moderate / Strict**), and scrollable blocked domains list
- [x] `lumen://settings/privacy` (`privacy_page.html.ts/.ts`) includes **Lumen Adblocker** 3-level selector, global stats summary, custom filter rules editor, and site exceptions manager

## Phase 5: Security, Incognito & Verification
- [x] Incognito mode respects protection level and keeps site exceptions in memory without persisting stats or exceptions to disk
- [x] Built `Lumen.app` cleanly (`autoninja -C third_party/chromium/src/out/Default chrome`, `[309/309]`)
- [x] Verified `--no-first-run` launch of `lumen://settings/privacy` across all 3 levels (`0`, `1`, `2`): `ALIVE_AFTER_4S=1`, `NO_CRASH_IN_LOG`
- [x] Regenerated `chromium/lumen-chromium.patch` (`6418` lines)

# Lumen Adblocker — Implementation Plan

> **Goal:** Build a full-fledged, Brave/Vivaldi-grade ad, tracker, and annoyance blocker directly in Lumen Browser with three user-selectable protection levels: **No Restriction**, **Moderate**, and **Strict**.

---

## Protection Levels

| Level | Pref Value | Network Blocking | Cosmetic Filtering | Scriptlets / Anti-Adblock | Privacy Headers / Params |
|---|---|---|---|---|---|
| **No Restriction** | `0` (`off`) | Disabled | Disabled | Disabled | Disabled |
| **Moderate** (Default) | `1` (`moderate`) | EasyList + EasyPrivacy + Peter Lowe's | Standard element hiding (non-aggressive) | Essential anti-breakage scriptlets | Strip known tracking query params (`utm_*`, `fbclid`, `gclid`, etc.) |
| **Strict** | `2` (`strict`) | Moderate + Fanboy Annoyances + Regional + CNAME/First-party tracker rules | Aggressive cosmetic filtering + generic hiding | Full Brave-style scriptlet injection (`abort-on-property-read`, `set-constant`, etc.) | Strip tracking params + block 3P beacons/pings + GPC header (`Sec-GPC: 1`) |

---

## Phase 1: Core Engine & Filter List Infrastructure
**Objective:** Integrate a fast, native filter-matching engine and local/remote filter list management without blocking Chromium's IO/UI threads.

- **1.1 Engine Selection & Integration**
  - Integrate `adblock-rust` (via C/CXX FFI or staticlib in `third_party/adblock_rust/`) OR Chromium-native `subresource_filter` + custom CSS/scriptlet engine.
  - Recommended: **`adblock-rust`** (Brave's battle-tested engine) wrapped behind a clean C++ `LumenAdblockEngine` service (`chrome/browser/lumen/adblock/`).
- **1.2 Filter List Catalog & Storage**
  - Bundle baseline lists in `resources/adblock/` (EasyList, EasyPrivacy, Peter Lowe's, Fanboy Annoyances, uBlock resources/scriptlets) for instant offline/first-run protection.
  - Implement `LumenFilterListUpdater` to fetch signed/checksummed list updates periodically on a background `base::ThreadPool` task runner and persist compiled `.dat` engine snapshots in `<Profile>/LumenAdblock/`.
- **1.3 Preferences & Per-Site Overrides**
  - Register `lumen.adblock.level` (`int`: `0 = No Restriction`, `1 = Moderate`, `2 = Strict`, default `1`) in `browser_prefs.cc`.
  - Register `lumen.adblock.site_exceptions` (dictionary of `origin -> { enabled: bool, level_override?: int }`) for per-site shields/allowlisting.
  - Register `lumen.adblock.custom_filters` (list of user-authored ABP/uBO rules) and `lumen.adblock.stats` (total ads blocked, trackers blocked, data/time saved).

---

## Phase 2: Network Request Interception (`URLLoaderThrottle` / `NetworkDelegate`)
**Objective:** Block ad, tracker, CNAME-cloaked, and ping/beacon requests before they hit the network.

- **2.1 Request Interception Hook**
  - Implement `LumenAdblockURLLoaderThrottle` (`blink::URLLoaderThrottle`) attached in `ChromeContentBrowserClient::CreateURLLoaderThrottles()`.
  - Evaluate `(request_url, source_origin/initiator, resource_type)` against `LumenAdblockEngine` on a lock-free / `base::SequenceBound` matcher.
  - Return `net::ERR_BLOCKED_BY_CLIENT` (or empty 200 response for scripts/images when needed to prevent page breakage, matching `adblock-rust` redirect resources).
- **2.2 Redirect Resources (Anti-Breakage)**
  - Bundle uBO/Brave redirectable resources (`noop.js`, `noop.css`, `1x1.gif`, `google-analytics_analytics.js` shim) so blocked scripts/pixels resolve cleanly instead of triggering anti-adblockers.
- **2.3 Tracking Parameter Stripping & GPC**
  - In `WillStartRequest` / `WillRedirectRequest`, strip tracking query parameters (`utm_*`, `fbclid`, `gclid`, `mc_cid`, `igshid`, etc.) in Moderate & Strict modes.
  - Inject `Sec-GPC: 1` header in Strict mode.
- **2.4 Telemetry & Counters**
  - Increment per-tab (`LumenAdblockTabHelper`) and global (`lumen.adblock.stats`) blocked counts on the UI thread via `PostTask`.

---

## Phase 3: Cosmetic Filtering & Scriptlet Injection (Renderer)
**Objective:** Hide leftover ad containers, sponsored cards, cookie banners (Strict), and neutralize anti-adblock scripts.

- **3.1 Cosmetic CSS Injection**
  - On `DidCommitNavigation` / `ReadyToCommitNavigation`, query `LumenAdblockEngine` for `(url, domain)` cosmetic rules:
    - **Element hiding selectors** (`##.ad-banner`) -> inject via `WebContents` / `RenderFrame` stylesheet (`InsertStyleSheet` or `ContentRendererClient` style injection) before first paint to prevent flash of ads.
    - **Procedural / `:has()` / `:has-text()` selectors** -> apply via lightweight isolated-world content script in Strict mode.
- **3.2 Scriptlet Injection**
  - Inject Brave/uBO-compatible scriptlets (`##+js(...)`) into the **main world** at `document_start` via `RenderFrameObserver::DidCreateScriptContext` (when level is Moderate/Strict and site is not allowlisted).
  - Support core scriptlets: `abort-on-property-read`, `abort-on-property-write`, `set-constant`, `nowebrtc`, `json-prune`, `window.open-defuser`.

---

## Phase 4: Browser UI — Address Bar Shield, Settings & Stats
**Objective:** Give users effortless control over global level, per-site toggle, and live blocking stats.

- **4.1 Address Bar Shield Icon & Popup**
  - Add `LumenShieldIconView` (`PageActionIconView` or `PinnedActionToolbarButton`) in the address bar / sidebar toolbar.
  - Clicking opens a compact **Lumen Shields** bubble showing:
    - Site toggle (**Shields UP / DOWN** for current origin)
    - Live count of **Ads & Trackers Blocked** on the current tab
    - Quick 3-way selector: **No Restriction / Moderate / Strict**
    - Expandable list of blocked request domains (for power-user debugging)
- **4.2 Settings Page (`lumen://settings/privacy`)**
  - Add a **Lumen Adblocker** section in Privacy & Security settings with:
    - 3-level radio/segmented selector (**No Restriction**, **Moderate**, **Strict**) with clear descriptions
    - Custom filter list URLs & user custom rules editor
    - Site exceptions list (add/remove allowlisted domains)
    - Global stats summary (Total blocked, estimated bandwidth saved)

---

## Phase 5: Hardening, Compatibility & Performance
**Objective:** Ensure zero regressions, fast startup, and high site compatibility.

- **5.1 Performance Budgets**
  - Engine lookup `< 0.1ms` per request; zero synchronous disk I/O on UI or IO threads.
  - Pre-compiled binary engine cache on disk for `< 50ms` cold-start load.
- **5.2 Security & Isolation**
  - Never inject scriptlets or cosmetic CSS into `lumen://`, `chrome://`, `chrome-extension://`, or `devtools://` origins.
  - Incognito profiles respect the user's protection level but **never** persist per-site stats or incognito site-exception edits to disk.
- **5.3 Automated Testing**
  - Unit tests for rule matching, level switching (`0/1/2`), site exceptions, and URL parameter stripping.
  - Integration/browser tests with local test server verifying: network blocking, cosmetic hiding, scriptlet execution, Shields UP/DOWN persistence, and zero leaks in Incognito.

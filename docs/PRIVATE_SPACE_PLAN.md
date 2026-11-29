# Private Space — Implementation Plan (Zero New Dependencies)

> **Goal:** Introduce a dedicated, customizable **Private Space** for frequently accessed websites with isolated persistent storage, preloading/caching, quick access, and storage/cache management — built **entirely using Chromium's existing libraries and subsystems** (no new external dependencies).

---

## Placement in Browser UI
- **Horizontal Tab Mode:** A **Private Space** toolbar button placed **next to the account icon** (`AvatarToolbarButton`) in `ToolbarView` (`chrome/browser/ui/views/toolbar/toolbar_view.cc`).
- **Vertical Tab Mode:** The same **Private Space** button placed at the **bottom of the vertical tabs bar** inside `VerticalTabStripBottomContainer` (`chrome/browser/ui/views/tabs/vertical/vertical_tab_strip_bottom_container.cc`).

---

## Existing Chromium Libraries Reused (No New Imports)
- **Storage Isolation:** `content::StoragePartition` / `content::StoragePartitionConfig` (or a dedicated `Profile` with `kPrivateSpaceProfilePrefix`) — isolates cookies, `localStorage`, IndexedDB, Service Workers, and HTTP disk cache from regular browsing.
- **Preferences & Persistence:** `PrefService` + `PrefRegistrySimple` (`chrome/common/pref_names.h`) storing the user's Private Space site list (title, URL, order, preload toggle) as a JSON `base::ListValue`.
- **Preloading & Caching:** `content::WebContents` / `content::NavigationController` + `NoStatePrefetch` / hidden background `WebContents` bound to the Private Space `StoragePartition` so pages warm the isolated HTTP cache.
- **Storage & Clearing:** `content::BrowsingDataRemover` (`Profile::GetBrowsingDataRemover()`) and `storage::QuotaManager` (`StoragePartition::GetQuotaManager()`) for per-space usage reporting and one-click cache/data clearing.
- **UI & Views:** `views::ToolbarButton` / `views::BubbleDialogDelegate` or `SidePanelCoordinator` + `content::WebUIController` (`lumen://private-space`).

---

## Phase 1 — Isolated Storage & Preferences
1. **Register Prefs** in `chrome/common/pref_names.h` & `chrome/browser/ui/browser_ui_prefs.cc`:
   - `prefs::kLumenPrivateSpaceSites` (`ListPref`: `{ id, title, url, preload }`)
   - `prefs::kLumenPrivateSpacePreloadEnabled` (`BooleanPref`, default `true`)
2. **Isolated `StoragePartition` Helper** (`chromium/chrome_shell/lumen_private_space_service.h/.cc`):
   - Define a dedicated `content::StoragePartitionConfig::Create(browser_context, "lumen_private_space", /*partition_name=*/"default", /*in_memory=*/false)`.
   - All `WebContents` opened from Private Space use a `content::SiteInstance::CreateForURL(context, url)` backed by that isolated `StoragePartitionConfig`, ensuring cookies, localStorage, IndexedDB, and cache never leak into or read from regular browsing sessions.
   - Ensure Private Space navigations do not write to regular browsing history (`NavigateParams::should_replace_current_entry` / `ui::PAGE_TRANSITION_AUTO_BOOKMARK` or `OffTheRecord`-style history suppression via `HistoryTabHelper` check).

---

## Phase 2 — UI Entry Points (Horizontal & Vertical Modes)
1. **Create `PrivateSpaceToolbarButton`** (`views::ToolbarButton` subclass with a lock/space vector icon from `chrome/app/vector_icons/`):
   - Clicking opens the Private Space panel/popover (or `lumen://private-space`).
2. **Horizontal Tab Mode (`ToolbarView`):**
   - In `chrome/browser/ui/views/toolbar/toolbar_view.cc`, add `private_space_button_` immediately adjacent to `avatar_` (`AvatarToolbarButton`).
   - Hide `private_space_button_` automatically when vertical tabs mode is active (`VerticalTabStripStateController::IsVerticalTabsEnabled()`).
3. **Vertical Tab Mode (`VerticalTabStripBottomContainer`):**
   - In `chrome/browser/ui/views/tabs/vertical/vertical_tab_strip_bottom_container.cc`, add `private_space_button_` at the bottom of the vertical tabs bar, visible when vertical tabs mode is active.

---

## Phase 3 — Private Space UI (Add, Organize & Quick Launch)
1. **Register `lumen://private-space` WebUI** (extending `chromium/chrome_shell/` via `content::WebUIController` + `content::WebUIMessageHandler`, matching `KestrelChromeUI`):
   - **Quick-launch grid/list** of saved websites (favicon, title, domain, preload badge).
   - **Add Website** form (URL + optional custom label) and **Organize** controls (reorder up/down or drag-and-drop, edit, remove).
   - **Open in Private Space Tab** action: launches the URL in a new tab bound to the Private Space `StoragePartition` (no need to type URLs repeatedly).
2. **Visual Integration:**
   - Inherits Lumen's adaptive Light/Dark styling and Subtle Noise overlay (`BubbleFrameView` / WebUI).

---

## Phase 4 — Preloading & Caching Selected Websites
1. **Background Preloader** inside `LumenPrivateSpaceService`:
   - On browser startup (after idle delay) and whenever a site with `preload = true` is added:
     - Spin up a lightweight offscreen `content::WebContents` (with `StoragePartitionConfig` set to `"lumen_private_space"`, muted audio, no focus) to load/warm the site's resources into the isolated HTTP disk cache.
     - Cap concurrent preloads (e.g., max 2 at a time) and release the offscreen `WebContents` after `DocumentOnLoadCompletedInPrimaryMainFrame()` to keep RAM low.
2. **Fast Subsequent Access:**
   - When the user clicks a site in Private Space, the tab opens against the same isolated `StoragePartition`, hitting the pre-warmed cache immediately.

---

## Phase 5 — Storage Management & Cache Clearing
1. **Storage Usage Readout:**
   - Query `StoragePartition::GetQuotaManager()->GetUsageAndQuota(...)` (or `BrowsingDataModel`) for `"lumen_private_space"` and return formatted MB/KB usage to the Private Space UI.
2. **Clear Controls:**
   - **"Clear Cached Data"**: calls `BrowsingDataRemover::Remove(..., DATA_TYPE_CACHE, ...)` scoped to the Private Space `StoragePartition` (keeps cookies/logins intact while freeing disk cache).
   - **"Clear All Private Space Data"**: calls `BrowsingDataRemover::Remove(..., DATA_TYPE_CACHE | DATA_TYPE_COOKIES | DATA_TYPE_DOM_STORAGE, ...)` scoped to the Private Space `StoragePartition` without affecting regular browsing sessions.

---

## Verification Checklist
- [ ] Private Space button appears next to the account icon in horizontal tab mode and at the bottom of the vertical tabs bar in vertical tab mode.
- [ ] Sites added/reordered persist in `PrefService` across restarts.
- [ ] Logging into a site in regular browsing does **not** log in inside Private Space (and vice versa).
- [ ] Preloaded sites load from the isolated cache on click.
- [ ] Clearing cache / site data in Private Space clears only Private Space storage and leaves regular browsing untouched.

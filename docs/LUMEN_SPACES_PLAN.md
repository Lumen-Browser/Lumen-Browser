# Lumen Spaces — Implementation Plan

> **Goal:** Bring Arc-style **Spaces** to Lumen Browser. Each user profile can create multiple named spaces (e.g. *Work*, *School*, *Personal*), browse within them, switch seamlessly between them, persist all tabs/groups across space switches and browser restarts, and customize per-space themes and settings.

---

## Architecture Overview

Lumen Spaces will live in `chrome/browser/ui/kestrel_shell/` alongside `LumenColorPickerService`, `LumenDynamicThemeController`, `LumenPrivateSpaceService`, and `LumenAdblockService`.

```
Profile (KeyedService: LumenSpacesService)
 ├── LumenSpace ("Personal", emoji: 🏠, theme, settings, tabs[], groups[])
 ├── LumenSpace ("Work",     emoji: 💼, theme, settings, tabs[], groups[])
 └── LumenSpace ("School",   emoji: 🎓, theme, settings, tabs[], groups[])
        │
        ▼
LumenSpacesCoordinator (per-BrowserWindowInterface / BrowserView)
 ├── Tracks active space_id for this window
 ├── Listens to TabStripModelObserver (debounced auto-save)
 ├── Applies per-space Theme & Settings on switch
 └── Drives Space Switcher UI (Vertical sidebar + Horizontal strip)
```

### Key Design Decisions
1. **Per-Profile Storage, Per-Window Active Space:** Spaces are owned by the `Profile` (`LumenSpacesService`), while each `Browser` window tracks which space it currently displays.
2. **Atomic Persistence (`LumenSpaces.json`):** Rather than overloading Chrome's `SessionService` (which only tracks currently open tabs in `TabStripModel`), `LumenSpacesService` persists all spaces and their tab/group snapshots atomically via `base::ImportantFileWriter` to `<ProfilePath>/LumenSpaces.json`.
3. **Fast Space Switching with Lazy/Discarded Tab Restore:** When switching away from Space A to Space B, Space A's tabs and groups are snapshotted, closed from `TabStripModel` (or swapped), and Space B's tabs/groups are restored. Non-active tabs in Space B can be created as discarded/lazy tabs (`NavigateParams::disposition` / `CreateDiscardedTab` or `TabLoader`) so switching stays instant even with many tabs, loading immediately when selected (or eagerly if configured).
4. **Incognito & Private Space Exclusion:** Incognito profiles and `LumenPrivateSpaceService` windows do not load or mutate persistent Spaces.

---

## Phase 1: Core Data Model & Persistence (`LumenSpacesService`)

**Deliverables:**
- `chrome/browser/ui/kestrel_shell/lumen_spaces_types.h`
- `chrome/browser/ui/kestrel_shell/lumen_spaces_service.h` / `.cc`
- `chrome/browser/ui/kestrel_shell/lumen_spaces_service_factory.h` / `.cc`
- `chrome/browser/ui/kestrel_shell/BUILD.gn` updates

**Data Structures:**
- `LumenSpaceTab`:
  - `std::string url` (last committed or pending URL)
  - `std::u16string title`
  - `std::string favicon_url`
  - `bool is_pinned`
  - `std::optional<std::string> group_id` (local snapshot group key)
  - `bool is_active`
- `LumenSpaceTabGroup`:
  - `std::string id`
  - `std::u16string title`
  - `std::u16string emoji`
  - `tab_groups::TabGroupColorId color`
  - `bool is_collapsed`
- `LumenSpaceTheme`:
  - `std::optional<SkColor> seed_color` (integrates with `LumenColorPickerService`)
  - `bool dynamic_theme_enabled` (integrates with `LumenDynamicThemeController`)
  - `bool noise_enabled` (integrates with `LumenNoiseOverlay`)
  - `enum class ColorScheme { kSystem, kLight, kDark }`
- `LumenSpaceSettings`:
  - `bool shields_enabled = true` (integrates with `LumenAdblockService`)
  - `double default_zoom_level = 0.0`
  - `std::string default_search_engine_keyword` (empty = profile default)
  - `bool mute_all_tabs = false`
- `LumenSpace`:
  - `std::string id` (UUID v4)
  - `std::u16string name`
  - `std::u16string emoji`
  - `bool is_default = false`
  - `std::vector<LumenSpaceTabGroup> groups`
  - `std::vector<LumenSpaceTab> tabs`
  - `int active_tab_index = 0`
  - `LumenSpaceTheme theme`
  - `LumenSpaceSettings settings`
  - `base::Time last_accessed`

**Persistence & Reliability:**
- On profile startup, `LumenSpacesService` reads `<ProfilePath>/LumenSpaces.json` on a `ThreadPool` background task (`base::MayBlock()`). If missing, initializes a default `"Personal"` (`🏠`) space.
- All mutations (`CreateSpace`, `RenameSpace`, `DeleteSpace`, `ReorderSpaces`, `UpdateSpaceTabs`, `UpdateSpaceTheme`, `UpdateSpaceSettings`) mark dirty and schedule a debounced (`300ms`) atomic write via `base::ImportantFileWriter` + immediate flush on `Shutdown()`.

---

## Phase 2: Window Coordinator, Tab Snapshotting & Space Switching

**Deliverables:**
- `chrome/browser/ui/kestrel_shell/lumen_spaces_coordinator.h` / `.cc`
- Integration in `BrowserWindowFeatures` (`chrome/browser/ui/browser_window/internal/browser_window_features.cc`)

**How Switching Works:**
1. **Snapshot Outgoing Space:**
   - Read all tabs in `TabStripModel` (`0 .. count() - 1`) into `std::vector<LumenSpaceTab>` and all `TabGroup`s into `std::vector<LumenSpaceTabGroup>` (preserving `title`, `emoji`, `color`, `is_collapsed`, `is_pinned`, and `active_index`).
   - Save snapshot to `LumenSpacesService` before modifying `TabStripModel`.
2. **Swap Tabs Safely (No Browser Close on Empty Strip):**
   - Temporarily set `is_switching_spaces_ = true` on `LumenSpacesCoordinator` so `TabStripModelObserver` ignores transient add/remove events during the swap.
   - Insert the incoming space's tabs (creating one `New Tab` if the incoming space is empty).
   - Recreate `TabGroup`s and apply `TabGroupVisualData(title, color, is_collapsed, emoji)`.
   - Close all tabs belonging to the outgoing space (`CloseWebContentsAt` with `CLOSE_NONE`).
   - Activate `incoming_space.active_tab_index`.
   - Reset `is_switching_spaces_ = false`.
3. **Browser Close & Restart Recovery:**
   - `LumenSpacesCoordinator` observes `TabStripModelObserver` (`OnTabStripModelChanged`, `OnTabGroupChanged`) and `WebContentsObserver::DidFinishNavigation` (debounced) to keep the active space's snapshot continuously up to date.
   - On `Browser::OnWindowClosing` / profile shutdown, flush active space snapshot synchronously so reopening Lumen restores the last active space and keeps all other spaces intact.
4. **Move Tab to Another Space:**
   - Add `"Move tab to space > [Space list]"` in the tab context menu (`TabMenuModel`).
   - Appends the tab's `LumenSpaceTab` snapshot to the target space in `LumenSpacesService` and closes it from the current `TabStripModel` (creating a `New Tab` if it was the last tab).

---

## Phase 3: Per-Space Themes & Settings

**Deliverables:**
- Updates to `LumenColorPickerService`, `LumenDynamicThemeController`, `LumenAdblockService`, and `BrowserView`

**Per-Space Theme Application:**
- On space switch (or theme edit in Space Settings):
  - If `space.theme.seed_color` is set, apply it via `LumenColorPickerService` / `ThemeService::SetUserColorAndBrowserColorVariant(...)` (and `LumenDynamicThemeController` if `dynamic_theme_enabled` is true).
  - Apply `ColorScheme` override (`kSystem` / `kLight` / `kDark`) via `ThemeService::SetBrowserColorScheme(...)`.
  - Toggle `LumenNoiseOverlay` visibility based on `space.theme.noise_enabled`.
- When the user picks a color using `LumenColorPickerController` while in a space, persist that color into the active `LumenSpace::theme` so switching away and back preserves it.

**Per-Space Settings Application:**
- **Shields / Adblock:** Expose active space's `shields_enabled` flag to `LumenAdblockThrottle` / `LumenAdblockTabHelper` (per-tab or per-window override) so e.g. *Work* can disable Shields on internal tools while *Personal* keeps Shields enabled.
- **Audio Mute:** When `mute_all_tabs` is enabled on a space, mute its `WebContents` on restore/creation.
- **Default Zoom:** Apply `default_zoom_level` via `zoom::ZoomController` when tabs in that space navigate.

---

## Phase 4: Space Switcher & Management UI

**Deliverables:**
- `chrome/browser/ui/kestrel_shell/lumen_spaces_bar_view.h` / `.cc`
- `chrome/browser/ui/kestrel_shell/lumen_space_editor_bubble.h` / `.cc`
- Integration in `VerticalTabStripBottomContainer` (`chrome/browser/ui/views/tabs/vertical/vertical_tab_strip_bottom_container.cc`) and `ToolbarView` / horizontal tab strip

**UI Components:**
1. **Vertical Sidebar Space Switcher (`LumenSpacesBarView`):**
   - Rendered in `VerticalTabStripBottomContainer` right above the bottom action tray (matching Arc's bottom space icon row).
   - Shows each space's emoji/icon in a compact pill (`28x28`, active space highlighted with a tinted rounded background matching the space's theme color) + a `+` button to create a new space.
   - Hovering shows a tooltip with the space name and tab count; right-clicking opens a context menu (*Edit Space...*, *Space Settings...*, *Delete Space*).
   - Clicking a space icon switches immediately to that space.
2. **Horizontal Tab Mode Space Pill:**
   - Compact Space badge button in `ToolbarView` / `TabStripRegionView` showing `[emoji] [Space Name] ⌄`, opening a dropdown menu of all spaces + *"New Space..."* and *"Manage Spaces..."*.
3. **Create / Edit Space Bubble (`LumenSpaceEditorBubble`):**
   - Textfield for Space Name (*Work*, *School*, *Personal*, etc.).
   - Curated Emoji Picker grid (reusing the same 2-row pattern as `TabGroupEditorBubbleView`).
   - Theme Color swatches + Light/Dark/System toggle + Dynamic Theme & Noise toggles.
   - Per-space Settings section (Shields toggle, Mute tabs toggle, Default zoom).
4. **Keyboard Shortcuts & Gestures:**
   - `Cmd+Ctrl+Left` / `Cmd+Ctrl+Right` (or `Ctrl+Tab` / `Alt+1..9` configurable) to cycle/jump between spaces.
   - Optional horizontal two-finger trackpad swipe over the vertical sidebar to switch spaces.

---

## Phase 5: Edge Cases, Testing & Verification

**Edge Cases to Handle:**
- **Deleting the active space:** Prevent deleting the last remaining space; when deleting the active space, switch to the previous/default space first before removing it.
- **Multi-window:** If Space A is open in Window 1 and the user switches Window 2 to Space A (or vice versa), warn or mirror cleanly, and ensure `LumenSpacesService` doesn't overwrite a space with an empty window's tabs.
- **Crash / Force-Quit Safety:** Debounced writes + `ImportantFileWriter` atomic rename prevent `LumenSpaces.json` corruption.
- **Pinned Tabs & Tab Groups:** Preserved per-space (including group titles, emojis, colors, and collapsed state).

**Verification Plan:**
1. **Unit Tests:**
   - `LumenSpacesService` JSON serialization/deserialization round-trip (`LumenSpace`, `LumenSpaceTab`, `LumenSpaceTabGroup`, `LumenSpaceTheme`, `LumenSpaceSettings`).
   - Space CRUD (create, rename, reorder, delete last-space guard).
2. **Browser / Interactive UI Tests:**
   - Create two spaces (*Work* and *Personal*), open distinct URLs + a tab group with emoji in each, switch back and forth, and verify `TabStripModel` contents and themes match.
   - Restart browser and verify all spaces, tabs, groups, themes, and settings reload cleanly.
   - Verify `"Move tab to space"` transfers a tab without losing its URL.
3. **Manual E2E Checklist:**
   - Verify vertical sidebar Space Switcher alignment & Mona Sans typography.
   - Verify horizontal mode Space badge dropdown.
   - Verify per-space Shields & theme overrides.

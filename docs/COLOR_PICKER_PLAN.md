# Built-in Color Picker — Implementation Plan

This plan outlines how to build a native, zero-dependency **Color Picker** tool in Lumen Browser using Chromium's existing EyeDropper, color math, clipboard, and Views bubble subsystems.

---

## 1. Existing Chromium Subsystems to Reuse (No New Dependencies)

| Capability | Existing Chromium API / Subsystem |
|---|---|
| **Screen / Website Pixel Sampling** | `ShowEyeDropper(content::RenderFrameHost*, content::EyeDropperListener*)` (`chrome/browser/ui/views/eye_dropper/eye_dropper.h`) backed by `components/eye_dropper/` (`eye_dropper_view_mac.mm` on macOS, `eye_dropper_aura.cc` on Linux/Windows) |
| **Color Selection Callbacks** | `content::EyeDropperListener` (`ColorSelected(SkColor)` and `ColorSelectionCanceled()`) |
| **Color Conversion (HEX / RGB / HSL)** | `SkColorGetR/G/B` (`third_party/skia/include/core/SkColor.h`) and `color_utils::SkColorToHSL` (`ui/gfx/color_utils.h`) |
| **One-Click Clipboard Copy** | `ui::ScopedClipboardWriter(ui::ClipboardBuffer::kCopyPaste)` (`ui/base/clipboard/scoped_clipboard_writer.h`) |
| **Recent Color History Persistence** | `PrefService` (`prefs::kLumenColorPickerHistory` list pref in `chrome/common/pref_names.h` + `browser_ui_prefs.cc`) |
| **Native Dialog UI** | `views::BubbleDialogDelegate` (`ui/views/bubble/bubble_dialog_delegate_view.h`), `views::MdTextButton`, `views::Label` |
| **Menu / Shortcut Integration** | `chrome/app/chrome_command_ids.h`, `browser_command_controller.cc`, `app_menu_model.cc`, `ToolbarView`, `VerticalTabStripBottomContainer` |

---

## 2. Implementation Phases

### Phase 1: Color Formatting & Recent History Service (`chromium/chrome_shell/`)
Create `lumen_color_picker_service.h` / `.cc` (and add to `chromium/chrome_shell/BUILD.gn`):
1. **Color Formatters:**
   - `FormatHex(SkColor)`: uppercase `#RRGGBB` (e.g., `#3B82F6`).
   - `FormatRgb(SkColor)`: `rgb(R, G, B)` (e.g., `rgb(59, 130, 246)`).
   - `FormatHsl(SkColor)`: convert `SkColor` via `color_utils::SkColorToHSL(color, &hsl)` and format `hsl(H, S%, L%)` with `H` in `0..360` and `S/L` in `0..100%`.
2. **Clipboard Helper:**
   - `CopyColorToClipboard(const std::string& text)` using `ui::ScopedClipboardWriter scw(ui::ClipboardBuffer::kCopyPaste); scw.WriteText(base::UTF8ToUTF16(text));`.
3. **Recent Colors Persistence:**
   - Register `prefs::kLumenColorPickerHistory` (`base::ListValue` of up to 12 `uint32_t` / hex strings, local non-syncable pref).
   - `RecordPickedColor(Profile*, SkColor)`: deduplicate and prepend to history, capping at 12 swatches.
   - `GetRecentColors(Profile*)` and `ClearHistory(Profile*)`.

### Phase 2: EyeDropper Session Controller (`chromium/chrome_shell/`)
Create `lumen_color_picker_controller.h` / `.cc` implementing `content::EyeDropperListener`:
1. **Triggering Pick Mode:**
   - `StartPicking(BrowserWindowInterface* browser, views::View* anchor_view)`:
     - Obtain active `content::WebContents` from `browser->GetTabStripModel()->GetActiveWebContents()`.
     - Call `ShowEyeDropper(active_wc->GetPrimaryMainFrame(), this)` and hold the returned `std::unique_ptr<content::EyeDropper>`.
     - Guard against non-rendering tabs or missing `RenderFrameHost`.
2. **Handling Selection:**
   - `ColorSelected(SkColor color)`:
     - Reset the `std::unique_ptr<content::EyeDropper>` asynchronously (via `PostTask` if needed to avoid destroying the EyeDropper inside its own callback).
     - Call `LumenColorPickerService::RecordPickedColor(profile, color)`.
     - Optionally auto-copy the last-used format (`prefs::kLumenColorPickerDefaultFormat`: `"hex"`, `"rgb"`, or `"hsl"`), or reopen the Color Picker bubble displaying the newly picked color.
   - `ColorSelectionCanceled()`:
     - Cleanly release `eye_dropper_` and restore focus.

### Phase 3: Native Color Picker Bubble Dialog (`views::BubbleDialogDelegate`)
Build `LumenColorPickerBubble` inside `lumen_color_picker_controller.cc` (matching the `PrivateSpaceBubbleView` pattern):
1. **Header:**
   - Title: `"Color Picker"` + close button.
   - Prominent **"Pick Color from Page"** (`ui::ButtonStyle::kProminent`) button that closes the bubble and launches `ShowEyeDropper(...)`.
2. **Selected Color Preview & Format Rows:**
   - Large rounded color swatch (`views::CreateRoundedRectBackground(color, 10)` with a subtle `1px` border).
   - Three dedicated format rows, each with:
     - Format badge (`HEX`, `RGB`, `HSL`)
     - Monospace/medium value label (`#1A73E8`, `rgb(26, 115, 232)`, `hsl(214, 82%, 51%)`)
     - **One-click Copy** button (`ui::ButtonStyle::kTonal`), which writes to the clipboard and temporarily updates its label to `"Copied"` for ~1.5s via `base::OneShotTimer`.
3. **Recent Swatches Grid:**
   - Row of clickable circular/rounded swatches for up to 12 recently picked colors.
   - Clicking any swatch updates the preview and HEX/RGB/HSL values immediately.
   - Subtle `"Clear"` button to clear recent swatches.

### Phase 4: Browser UI & Command Integration
1. **Command & Shortcut:**
   - Add `IDC_LUMEN_COLOR_PICKER` in `chrome/app/chrome_command_ids.h` and wire it in `browser_command_controller.cc`.
   - Add `"Color Picker"` under **More tools** in `app_menu_model.cc` (and optionally a keyboard shortcut such as `Cmd+Shift+C` / `Ctrl+Shift+C` if not conflicting with DevTools).
2. **Toolbar & Vertical Tab Strip Entry Points (optional quick toggle):**
   - Add a `ToolbarButton` in `ToolbarView` (hidden in vertical tabs mode via `SetVisible(!should_display_vertical_tabs_)`, matching Private Space) and/or a button in `VerticalTabStripBottomContainer` or `PinnedToolbarActionsContainer`.
   - Clicking opens `LumenColorPickerBubble`, and clicking **"Pick Color from Page"** starts the native `EyeDropper`.

### Phase 5: Verification & Patch Maintenance
1. **Unit / Component Verification:**
   - Verify `FormatHex`, `FormatRgb`, and `FormatHsl` across edge colors (pure black `#000000`, pure white `#FFFFFF`, saturated primaries, mid-grays).
2. **Live Browser Verification:**
   - Build `Lumen.app` with `autoninja -C third_party/chromium/src/out/Default chrome`.
   - Test picking pixels from live websites (including high-DPI Retina displays on macOS), verifying HEX/RGB/HSL values match, and verifying one-click clipboard copy pastes the exact string.
   - Test canceling EyeDropper with `Esc` and verify no `Observer` / `Widget` lifetime crashes.
3. **Patch Sync:**
   - Update `chromium/lumen-chromium.patch` (`git -C third_party/chromium/src diff > chromium/lumen-chromium.patch`) and document any Chromium-side hooks in `docs/CHROMIUM_CHANGES.md`.

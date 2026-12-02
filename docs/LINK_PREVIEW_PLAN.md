# Link Preview (Long-Click Overlay) — Implementation Plan

> **Goal:** Allow users to preview any link or redirecting URL across the entire browser before opening it. Long-clicking a link opens a compact, interactive, sandboxed overlay box with a top-right **Open in New Tab** button, protecting users from sketchy websites and unexpected redirects.

---

## 1. Architecture Overview

### 1.1 Component & File Layout
All new C++ implementation lives in `chrome/browser/ui/kestrel_shell/` (wired into `EmbedderBrowserWindowFeatures` so every `TYPE_NORMAL` browser window gets an instance automatically):

| File | Responsibility |
|---|---|
| `lumen_link_preview_controller.h` / `.cc` | Window-scoped controller (`TabStripModelObserver`, `content::WebContentsObserver`, `content::RenderWidgetHost::InputEventObserver`). Tracks hovered target URLs, detects long-clicks (`400ms`), suppresses accidental underlying-tab navigation on mouseup, and manages the preview overlay lifecycle. |
| `lumen_link_preview_overlay.h` / `.cc` | Compact `views::Widget` + `views::View` card containing the header bar (security icon, live destination URL, loading bar, **Open in New Tab** button, Close button) and an interactive `views::WebView` hosting the isolated preview `WebContents`. |
| `chrome/browser/ui/kestrel_shell/BUILD.gn` | Registers the new source files and dependencies (`//content/public/browser`, `//ui/views`, `//ui/views/controls/webview`, `//components/vector_icons`). |
| `chrome/browser/ui/browser_window/public/embedder_browser_window_features.h` & `internal/embedder_browser_window_features.cc` | Owns `std::unique_ptr<lumen::LumenLinkPreviewController>`, initialized in `InitPostWindowConstruction()` and shut down cleanly in `TearDownPreBrowserWindowDestruction()`. |
| `chrome/browser/ui/browser.cc` / `chrome/browser/ui/views/frame/browser_view.cc` | Forwards `UpdateTargetURL(content::WebContents*, const GURL&)` and suppresses the single pending navigation when a long-click preview just triggered. |

---

## 2. Key Technical Risks & Mitigations (Blocker Prevention)

| Risk | Mitigation |
|---|---|
| **Mouse-up triggers normal navigation in the underlying tab** after the preview opens | When the `400ms` long-click timer fires and opens the preview, set a short-lived `suppressed_url_` / `suppress_until_` guard on `LumenLinkPreviewController` and intercept `Browser::OpenURLFromTab` (or `ShouldIgnoreNavigation` / `NavigationThrottle`) for that tab for ~`1000ms` / until the next `kMouseUp` + click cycle completes. |
| **Redirecting URLs** (e.g., `bit.ly`, `t.co`, `google.com/url?...`, HTTP 301/302, JS redirects) | Load the link inside the isolated preview `WebContents`, observe `DidFinishNavigation` / `DidRedirectNavigation`, and live-update the preview header's destination URL and security indicator so the user sees the real final destination. |
| **Sketchy websites trapping the user** (`alert()`/`confirm()`/`prompt()` loops, `window.open()` popups, automatic downloads) | Attach a dedicated `PreviewWebContentsDelegate` to the preview `WebContents` that: (1) blocks/ignores `AddNewContents` and opens `OpenURLFromTab` (`NEW_FOREGROUND_TAB`/`NEW_BACKGROUND_TAB`) inside the preview itself unless triggered by the **Open in New Tab** button, (2) installs a `JavaScriptDialogManager` that auto-cancels modal dialogs, and (3) cancels automatic downloads (`CanDownload` returns `false`). |
| **Dangling `RenderWidgetHost` / `ObserverList` on tab switch, renderer crash, or window quit** | Use `base::ScopedObservation<content::RenderWidgetHost, content::RenderWidgetHost::InputEventObserver>` and re-bind on `OnTabStripModelChanged`, `RenderViewHostChanged`, and `RenderFrameHostChanged`. Clear `ScopedObservation` in `Shutdown()` before `BrowserView` destruction (in `TearDownPreBrowserWindowDestruction()`). |
| **macOS Widget activation / focus stealing** | Host the overlay as a `views::Widget::InitParams::TYPE_POPUP` (or `TYPE_BUBBLE` / frameless child widget parented to `BrowserView`'s `NativeView`) with `activatable = InitParams::Activatable::kYes` so the user can scroll, click, and interact with the preview, and dismiss via `Esc`, clicking outside (`OnWidgetActivationChanged`), or the Close button. |

---

## 3. Phased Implementation Plan

### Phase 1: Long-Click Detection & Navigation Suppression
1. **Create `LumenLinkPreviewController`** (`lumen_link_preview_controller.h/.cc`):
   - Observe `TabStripModel` (`TabStripModelObserver`) to always track the active tab's `WebContents` (`content::WebContentsObserver`).
   - Observe the active tab's `RenderWidgetHost` via `base::ScopedObservation<content::RenderWidgetHost, content::RenderWidgetHost::InputEventObserver>`.
   - Re-attach the `InputEventObserver` on `RenderViewHostChanged`, `RenderFrameHostChanged`, and `OnTabStripModelChanged`.
2. **Track Target URL**:
   - Hook `BrowserView::UpdateTargetURL(content::WebContents* source, const GURL& url)` (or `Browser::UpdateTargetURL`) to notify `LumenLinkPreviewController::OnTargetURLChanged(source, url)`.
   - Only arm long-click detection when `hovered_url_.is_valid()` and scheme is `http://` or `https://` (skip `javascript:`, `chrome://`, `kestrel://`, empty URLs).
3. **Long-Click Gesture State Machine**:
   - On `blink::WebInputEvent::Type::kMouseDown` (left button, no modifier keys):
     - If `hovered_url_` is valid, record `press_point_`, `press_url_`, and start a `base::OneShotTimer` (`kLongClickDelay = base::Milliseconds(400)`).
   - On `kMouseMove`:
     - If pointer moves > `6px` from `press_point_` (user is dragging/selecting text), cancel the timer.
   - On `kMouseUp` or `kMouseLeave` or scroll:
     - Cancel the timer if it hasn't fired yet.
   - On timer fire:
     - Set `suppressed_navigation_url_ = press_url_` with a `1000ms` expiry timestamp.
     - Open `LumenLinkPreviewOverlay` with `press_url_` positioned near `press_point_` (clamped within the browser window bounds).
4. **Suppress Underlying Tab Navigation**:
   - In `Browser::OpenURLFromTab` (or `chrome::Navigate`), check `LumenLinkPreviewController::ShouldSuppressNavigation(source, params.url)`. If true, consume the navigation and clear `suppressed_navigation_url_` so releasing the mouse button does not navigate the main tab.

### Phase 2: Isolated Preview `WebContents` & Safety Sandbox
1. **Isolated `WebContents` Creation**:
   - Create a standalone `content::WebContents::CreateParams(profile)` inside `LumenLinkPreviewOverlay`.
   - When the parent browser is Off-The-Record / Incognito / Private Space, inherit that OTR `Profile` so no history/cookies leak to disk.
2. **Hardened `PreviewWebContentsDelegate` (`content::WebContentsDelegate`)**:
   - `OpenURLFromTab`: Keep link clicks inside the preview `WebContents` (`LoadURLWithParams`) instead of opening new tabs/windows.
   - `AddNewContents`: Block popups (`window.open`) to prevent sketchy sites from spawning tabs/windows.
   - `GetJavaScriptDialogManager`: Return a custom `JavaScriptDialogManager` that immediately cancels `alert()`, `confirm()`, `prompt()`, and `beforeunload` dialogs.
   - `CanDownload`: Return `false` (or block automatic drive-by downloads during preview).
3. **Live Redirect & Security Tracking (`content::WebContentsObserver`)**:
   - Observe `DidStartNavigation`, `DidRedirectNavigation`, `DidFinishNavigation`, and `LoadProgressChanged`.
   - Update the overlay header's URL label with the live/final destination URL (emphasizing the eTLD+1 host so users immediately spot deceptive redirects) and update the lock/warning icon (`https://` vs `http://`/error).

### Phase 3: Compact Interactive Overlay UI (`LumenLinkPreviewOverlay`)
1. **Overlay Geometry & Positioning**:
   - Compact dimensions: `420px × 520px` (clamped to `85%` of browser window width/height on smaller windows).
   - Positioned smartly beside the long-clicked link coordinates, flipped/clamped to stay fully inside `BrowserView`'s screen bounds.
2. **Visual Design (Light & Dark Theme Native)**:
   - Rounded container (`14px` corner radius) with `1px` hairline border (`#eceef2` Light / `#24262d` Dark) and subtle drop shadow.
   - **Compact Header Bar (`36px` height)**:
     - **Left:** Security status icon (lock / warning) + live destination URL (truncated cleanly, eTLD+1 in primary text `#111827` / `#f3f4f6`, path in muted `#6b7280` / `#9ca3af`).
     - **Top-Right Corner:** Small **Open in New Tab** icon button (`vector_icons::kLaunchIcon`, tooltip `"Open in new tab"`) + optional Close button (`×`).
     - **Bottom edge of header:** Thin `2px` loading progress indicator (`#3b5bdb` Light / `#5c7cfa` Dark) while the preview page loads.
3. **Interactivity & Dismissal**:
   - `views::WebView` fills the remaining body below the header; clicking inside focuses it for scrolling, text selection, clicking links, and interacting with the page.
   - Clicking **Open in New Tab** opens the preview's current URL (`web_contents->GetLastCommittedURL()` or `GetVisibleURL()`) in a new foreground tab in the parent `Browser` via `NavigateParams` (`WindowOpenDisposition::NEW_FOREGROUND_TAB`) and closes the overlay.
   - Dismiss on: `Esc` key, clicking outside the overlay (`OnWidgetActivationChanged(active == false)`), switching tabs, or closing the browser window.

### Phase 4: Integration, Lifecycle & Edge Cases
1. **Lifecycle & Ownership**:
   - Wire `LumenLinkPreviewController` into `EmbedderBrowserWindowFeatures`:
     - Construct in `InitPostWindowConstruction(browser)`.
     - Call `Shutdown()` and `.reset()` in `TearDownPreBrowserWindowDestruction()` (closing any open `LumenLinkPreviewOverlay` synchronously before `BrowserView` is destroyed).
2. **Context Menu / Right-Click & Drag Compatibility**:
   - Ignore right-clicks, middle-clicks, and clicks with `Cmd`/`Ctrl`/`Shift`/`Alt` modifiers.
   - Cancel long-click timer immediately if text selection drag (`> 6px`) or context menu opens.
3. **Settings Toggle (Optional/Future-Ready)**:
   - Register `prefs::kLumenLinkPreviewEnabled` (default `true`) in `chrome/common/pref_names.h` and `browser_prefs.cc` so users can toggle it in Appearance/Privacy settings if desired.

### Phase 5: Build & Verification Plan
1. **Compile & Patch:**
   - Run `autoninja -C out/Default chrome` and verify zero warnings/errors.
   - Update `chromium/lumen-chromium.patch`.
2. **Functional & Security Verification Checklist:**
   - **Normal link:** Long-click (`~400ms`) opens compact overlay; releasing mouse does **not** navigate the background tab.
   - **Redirecting URL:** Long-clicking a shortlink/redirect URL loads and follows redirects inside the overlay and displays the final destination domain in the header.
   - **Interactivity:** Scrolling, clicking links inside the preview, and interacting with page controls work smoothly.
   - **Open in New Tab:** Top-right button opens the previewed URL in a new foreground tab and closes the overlay.
   - **Sketchy site protections:** `window.open` popups, `alert()` loops, and drive-by downloads are blocked inside the preview.
   - **Theme & Dismissal:** Renders cleanly in both Light and Dark themes; `Esc`, click-outside, tab switch, and `Cmd+Q` quit all close cleanly without crashes or `ObserverList` assertions.

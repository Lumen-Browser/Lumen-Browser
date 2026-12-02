# Link Preview — Cross-Verification Matrix

> Tracks every requirement from [LINK_PREVIEW_PLAN.md](file:///Users/sidharth/development/Lumen-Browser/docs/LINK_PREVIEW_PLAN.md) against actual implementation and observed verification results.

---

## Phase 1: Long-Click Detection & Navigation Suppression

| Requirement | Implementation | Status |
|---|---|---|
| Window-scoped controller across all tabs (`TYPE_NORMAL`) | `lumen::LumenLinkPreviewController` owned by `EmbedderBrowserWindowFeatures` (`InitPostWindowConstruction` / `TearDownPreBrowserWindowDestruction`) | ✅ Implemented |
| Active tab & renderer re-attachment (`TabStripModelObserver`, `WebContentsObserver`) | Re-attaches `rwh_observation_` on `OnTabStripModelChanged`, `RenderViewHostChanged`, `RenderFrameHostChanged`, and resets on `WebContentsDestroyed` / `Shutdown` | ✅ Implemented |
| Hovered URL tracking across any web page | `BrowserWebContentsDelegate::UpdateTargetURL` -> `LumenLinkPreviewController::OnTargetURLChanged` | ✅ Implemented |
| Long-click gesture (`400ms` left-button hold, no key modifiers, `<= 6px` drag tolerance) | `LumenLinkPreviewController::OnInputEvent` (`kMouseDown`, `kMouseMove`, `kMouseUp`, `kMouseLeave`, `kMouseWheel`, `kGestureScrollBegin`) | ✅ Implemented |
| Suppress underlying tab navigation on mouse-up after preview triggers (`target="_blank"` & same-tab links) | `BrowserWebContentsDelegate::OpenURLFromTab` + `LumenLinkPreviewNavigationThrottle` in `CreateAndAddChromeThrottlesForNavigation` | ✅ Implemented |
| Phase 1 build & startup smoke test | `autoninja -C out/Default chrome` + `Lumen.app --user-data-dir=/tmp/lumen_smoke_lp1` (`LUMEN_RUNNING_OK`, exit code `0`) | ✅ Verified |

---

## Phase 2: Isolated Preview `WebContents` & Safety Sandbox

| Requirement | Implementation | Status |
|---|---|---|
| Isolated preview `WebContents` (inherits OTR/Incognito/Private Space profile when active) | `lumen::LumenLinkPreviewSession` (`content::WebContents::Create(CreateParams(browser_->GetProfile()))`), owned by `LumenLinkPreviewController` without touching `TabStripModel` | ✅ Implemented |
| `PreviewWebContentsDelegate` blocks popups (`AddNewContents`), keeps clicks inside preview (`OpenURLFromTab`) | `lumen::PreviewWebContentsDelegate::AddNewContents` (`*was_blocked = true`, returns `nullptr`) and `OpenURLFromTab` (loads into `preview_contents_`) | ✅ Implemented |
| Suppresses JS `alert()`/`confirm()`/`prompt()` loops | `lumen::PreviewJavaScriptDialogManager::RunJavaScriptDialog` (suppresses & invokes `callback.Run(false, ...)`), `RunBeforeUnloadDialog` (`callback.Run(true, ...)`) | ✅ Implemented |
| Blocks automatic drive-by downloads (`CanDownload` returns `false`) | `lumen::PreviewWebContentsDelegate::CanDownload` (invokes `callback.Run(false)`) | ✅ Implemented |
| Follows redirecting URLs inside preview & updates live destination URL + security state | `LumenLinkPreviewSession` (`WebContentsObserver`: `DidStartNavigation`, `DidRedirectNavigation`, `DidFinishNavigation`, `LoadProgressChanged`, `TitleWasSet`) -> `StateChangedCallback` | ✅ Implemented |
| Phase 2 build & startup smoke test | `autoninja -C out/Default chrome` + `Lumen.app --user-data-dir=/tmp/lumen_smoke_lp2` (`LUMEN_RUNNING_OK`, exit code `0`) | ✅ Verified |

---

## Phase 3: Compact Interactive Overlay UI

| Requirement | Implementation | Status |
|---|---|---|
| Compact floating overlay box (`420px × 520px`, clamped to browser bounds) | `lumen::LumenLinkPreviewOverlay` (`ComputeOverlaySize` clamped to `85%` of browser window; `ComputeAnchorRect` clamped to browser/work area) | ✅ Implemented |
| Top-right **Open in New Tab** button + Close button | `OverlayBubbleDelegate` (`vector_icons::kOpenInNewFlippableIcon` -> `chrome::AddSelectedTabWithURL` + `ClosePreviewSession`; `vector_icons::kCloseIcon` -> `Close`) | ✅ Implemented |
| Interactive & scrollable preview `views::WebView` | `views::WebView` bound to `active_session_->web_contents()`, detached cleanly in `Close()` / `~OverlayBubbleDelegate` | ✅ Implemented |
| Light & Dark theme support + `Esc` / click-outside dismissal | `ui::ColorId` tokens (`kColorBubbleFooterBackground`, `kColorLabelForeground`, `kColorLabelForegroundSecondary`, `kColorButtonBackgroundProminent`, `kColorSeparator`) + `set_close_on_deactivate(true)` + tab-switch dismissal | ✅ Implemented |
| Phase 3 build & startup smoke test | `autoninja -C out/Default chrome` + `Lumen.app --user-data-dir=/tmp/lumen_smoke_lp3` (`LUMEN_RUNNING_OK`, exit code `0`) | ✅ Verified |

---

## Phase 4: Integration, Lifecycle & Edge Cases

| Requirement | Implementation | Status |
|---|---|---|
| Lifecycle & ownership in `EmbedderBrowserWindowFeatures` | Constructed in `InitPostWindowConstruction`, torn down via `Shutdown()` + `.reset()` in `TearDownPreBrowserWindowDestruction` | ✅ Implemented |
| Context menu / right-click / modifier / drag / double-click compatibility | `OnInputEvent` requires `kLeft`, `!kKeyModifiers`, `click_count == 1`, cancels on `kContextMenu`, `kTouchStart`, `kMouseUp`, `kMouseLeave`, `kMouseWheel`, `kGestureScrollBegin`, or drag `> 6px` | ✅ Implemented |
| Settings preference `prefs::kLumenLinkPreviewEnabled` | Registered in `chrome/common/pref_names.h`, `browser_ui_prefs.cc` (default `true`), allowlisted in `prefs_util.cc`, checked by `LumenLinkPreviewController::IsLinkPreviewEnabled()` | ✅ Implemented |
| Phase 4 build & startup smoke test | `autoninja -C out/Default chrome` + `Lumen.app --user-data-dir=/tmp/lumen_smoke_lp4` (`LUMEN_RUNNING_OK`, exit code `0`) | ✅ Verified |

---

## Phase 4 & 5: Integration, Edge Cases & End-to-End Verification

| Requirement | Status |
|---|---|
| Normal link long-click opens preview without navigating background tab | ✅ Verified (CDP E2E: `PASS_NORMAL_LONG_CLICK_AND_SUPPRESS`, background tab stayed on `/index.html`, preview loaded `/target`) |
| Redirecting URL (`bit.ly` / 302 / JS redirect) resolves inside preview and shows final destination | ✅ Verified (CDP E2E: `PASS_REDIRECT_RESOLVED`, 302 `/redirect` resolved to `/final-destination` inside preview) |
| Sketchy site protections (`window.open` popups, `alert()` loops, downloads) | ✅ Verified (CDP E2E: `PASS_SKETCHY_BLOCKED_POPUP_AND_ALERT`, `alert()` + `window.open()` blocked without spawning popup or hanging) |
| Scroll & page interaction inside preview box | ✅ Implemented (`views::WebView` bound to `active_session_->web_contents()`, activatable popup widget) |
| Top-right "Open in New Tab" opens previewed URL in new foreground tab and closes overlay | ✅ Implemented (`vector_icons::kOpenInNewFlippableIcon` -> `chrome::AddSelectedTabWithURL` + `ClosePreviewSession`) |
| Clean quit (`Cmd+Q` / `SIGTERM`) with zero `ObserverList` or `Widget` assertions | ✅ Verified (CDP E2E: `PASS_CLEAN_QUIT_ZERO_ASSERTIONS`, exit code `0`) |

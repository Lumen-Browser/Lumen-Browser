// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/kestrel_shell/lumen_link_preview_controller.h"

#include <memory>
#include <utility>

#include "base/auto_reset.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_throttle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_view_host.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/common/input/web_input_event.h"
#include "third_party/blink/public/common/input/web_mouse_event.h"
#include "ui/display/screen.h"
#include "ui/gfx/geometry/vector2d_f.h"

namespace lumen {

namespace {

class LumenLinkPreviewNavigationThrottle : public content::NavigationThrottle {
 public:
  explicit LumenLinkPreviewNavigationThrottle(
      content::NavigationThrottleRegistry& registry)
      : content::NavigationThrottle(registry) {}
  ~LumenLinkPreviewNavigationThrottle() override = default;

  ThrottleCheckResult WillStartRequest() override {
    content::NavigationHandle* handle = navigation_handle();
    if (!handle || !handle->IsInPrimaryMainFrame()) {
      return PROCEED;
    }
    content::WebContents* wc = handle->GetWebContents();
    if (!wc) {
      return PROCEED;
    }
    tabs::TabInterface* tab = tabs::TabInterface::MaybeGetFromContents(wc);
    BrowserWindowInterface* browser =
        tab ? tab->GetBrowserWindowInterface() : nullptr;
    if (!browser) {
      return PROCEED;
    }
    if (auto* controller = LumenLinkPreviewController::From(browser)) {
      if (controller->ShouldSuppressNavigation(wc, handle->GetURL())) {
        return CANCEL_AND_IGNORE;
      }
    }
    return PROCEED;
  }

  const char* GetNameForLogging() override {
    return "LumenLinkPreviewNavigationThrottle";
  }
};

}  // namespace

DEFINE_USER_DATA(LumenLinkPreviewController);

LumenLinkPreviewController::LumenLinkPreviewController(
    BrowserWindowInterface* browser)
    : browser_(browser),
      tab_strip_model_(browser ? browser->GetTabStripModel() : nullptr),
      scoped_unowned_user_data_(browser->GetUnownedUserDataHost(), *this) {
  if (tab_strip_model_) {
    tab_strip_model_->AddObserver(this);
  }
  AttachToActiveWebContents();
}

LumenLinkPreviewController::~LumenLinkPreviewController() {
  Shutdown();
}

// static
LumenLinkPreviewController* LumenLinkPreviewController::From(
    BrowserWindowInterface* browser) {
  return browser ? Get(browser->GetUnownedUserDataHost()) : nullptr;
}

// static
void LumenLinkPreviewController::MaybeCreateAndAddThrottle(
    content::NavigationThrottleRegistry& registry) {
  content::NavigationHandle& handle = registry.GetNavigationHandle();
  if (!handle.IsInPrimaryMainFrame()) {
    return;
  }
  content::WebContents* wc = handle.GetWebContents();
  if (!wc) {
    return;
  }
  tabs::TabInterface* tab = tabs::TabInterface::MaybeGetFromContents(wc);
  BrowserWindowInterface* browser =
      tab ? tab->GetBrowserWindowInterface() : nullptr;
  if (!browser || !From(browser)) {
    return;
  }
  registry.AddThrottle(
      std::make_unique<LumenLinkPreviewNavigationThrottle>(registry));
}

void LumenLinkPreviewController::Shutdown() {
  if (is_shut_down_) {
    return;
  }
  is_shut_down_ = true;
  CancelLongClickTimer();
  ClosePreviewSession();
  rwh_observation_.Reset();
  Observe(nullptr);
  if (tab_strip_model_) {
    tab_strip_model_->RemoveObserver(this);
    tab_strip_model_ = nullptr;
  }
  hovered_url_ = GURL();
  suppressed_url_ = GURL();
  browser_ = nullptr;
}

void LumenLinkPreviewController::OnTargetURLChanged(
    content::WebContents* source,
    const GURL& url) {
  if (is_shut_down_ || !source || source != web_contents()) {
    return;
  }
  VLOG(1) << "LinkPreview OnTargetURLChanged: " << url;
  hovered_url_ = url;
  if (long_click_timer_.IsRunning() && !url.is_empty() && url != press_url_) {
    CancelLongClickTimer();
  }
}

bool LumenLinkPreviewController::ShouldSuppressNavigation(
    content::WebContents* source,
    const GURL& url) {
  if (is_shut_down_ || !source || source != web_contents()) {
    return false;
  }
  if (!suppressed_url_.is_valid() || base::TimeTicks::Now() > suppress_until_) {
    suppressed_url_ = GURL();
    return false;
  }
  if (url == suppressed_url_) {
    suppressed_url_ = GURL();
    return true;
  }
  return false;
}

void LumenLinkPreviewController::SetPreviewTriggerCallbackForTesting(
    PreviewTriggerCallback callback) {
  preview_trigger_callback_ = std::move(callback);
}

void LumenLinkPreviewController::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  if (is_shut_down_) {
    return;
  }
  if (selection.active_tab_changed() ||
      change.type() == TabStripModelChange::kReplaced) {
    hovered_url_ = GURL();
    CancelLongClickTimer();
    ClosePreviewSession();
    AttachToActiveWebContents();
  }
}

void LumenLinkPreviewController::RenderViewHostChanged(
    content::RenderViewHost* old_host,
    content::RenderViewHost* new_host) {
  if (is_shut_down_) {
    return;
  }
  CancelLongClickTimer();
  AttachInputObserver(web_contents());
}

void LumenLinkPreviewController::RenderFrameHostChanged(
    content::RenderFrameHost* old_host,
    content::RenderFrameHost* new_host) {
  if (is_shut_down_ || !new_host || !new_host->IsInPrimaryMainFrame()) {
    return;
  }
  AttachInputObserver(web_contents());
}

void LumenLinkPreviewController::DidFinishNavigation(
    content::NavigationHandle* navigation_handle) {
  if (is_shut_down_ || !navigation_handle ||
      !navigation_handle->IsInPrimaryMainFrame() ||
      !navigation_handle->HasCommitted()) {
    return;
  }
  AttachInputObserver(web_contents());
}

void LumenLinkPreviewController::WebContentsDestroyed() {
  CancelLongClickTimer();
  rwh_observation_.Reset();
  hovered_url_ = GURL();
  Observe(nullptr);
}

void LumenLinkPreviewController::OnInputEvent(
    const content::RenderWidgetHost& host,
    const blink::WebInputEvent& event,
    InputEventSource source) {
  if (is_shut_down_) {
    return;
  }

  switch (event.GetType()) {
    case blink::WebInputEvent::Type::kMouseDown: {
      const auto& mouse_event =
          static_cast<const blink::WebMouseEvent&>(event);
      const bool left_button =
          mouse_event.button == blink::WebMouseEvent::Button::kLeft;
      const bool has_key_modifiers =
          (event.GetModifiers() & blink::WebInputEvent::kKeyModifiers) != 0;
      VLOG(1) << "LinkPreview kMouseDown left=" << left_button
              << " mods=" << has_key_modifiers
              << " clicks=" << mouse_event.click_count
              << " hovered=" << hovered_url_;
      if (!IsLinkPreviewEnabled() || !left_button || has_key_modifiers ||
          mouse_event.click_count != 1 || !hovered_url_.is_valid() ||
          !hovered_url_.SchemeIsHTTPOrHTTPS()) {
        CancelLongClickTimer();
        return;
      }
      press_url_ = hovered_url_;
      press_point_ = mouse_event.PositionInWidget();
      if (auto* screen = display::Screen::Get()) {
        press_screen_point_ = screen->GetCursorScreenPoint();
      } else {
        press_screen_point_ =
            gfx::Point(static_cast<int>(mouse_event.PositionInScreen().x()),
                       static_cast<int>(mouse_event.PositionInScreen().y()));
      }
      long_click_timer_.Start(
          FROM_HERE, kLongClickDelay,
          base::BindOnce(&LumenLinkPreviewController::OnLongClickTimerFired,
                         base::Unretained(this)));
      break;
    }
    case blink::WebInputEvent::Type::kMouseMove: {
      if (!long_click_timer_.IsRunning()) {
        return;
      }
      const auto& mouse_event =
          static_cast<const blink::WebMouseEvent&>(event);
      const gfx::Vector2dF delta =
          mouse_event.PositionInWidget() - press_point_;
      if (delta.LengthSquared() > kMaxDragDistancePx * kMaxDragDistancePx) {
        CancelLongClickTimer();
      }
      break;
    }
    case blink::WebInputEvent::Type::kMouseUp:
    case blink::WebInputEvent::Type::kMouseLeave:
    case blink::WebInputEvent::Type::kMouseWheel:
    case blink::WebInputEvent::Type::kGestureScrollBegin:
    case blink::WebInputEvent::Type::kContextMenu:
    case blink::WebInputEvent::Type::kTouchStart:
      CancelLongClickTimer();
      break;
    default:
      break;
  }
}

void LumenLinkPreviewController::AttachToActiveWebContents() {
  rwh_observation_.Reset();
  content::WebContents* active_wc =
      tab_strip_model_ ? tab_strip_model_->GetActiveWebContents() : nullptr;
  Observe(active_wc);
  AttachInputObserver(active_wc);
}

void LumenLinkPreviewController::AttachInputObserver(
    content::WebContents* web_contents) {
  rwh_observation_.Reset();
  if (!web_contents) {
    return;
  }
  if (content::RenderFrameHost* rfh = web_contents->GetPrimaryMainFrame()) {
    if (content::RenderWidgetHost* rwh = rfh->GetRenderWidgetHost()) {
      rwh_observation_.Observe(rwh);
    }
  }
}

void LumenLinkPreviewController::CancelLongClickTimer() {
  if (long_click_timer_.IsRunning()) {
    long_click_timer_.Stop();
  }
  press_url_ = GURL();
}

void LumenLinkPreviewController::OnLongClickTimerFired() {
  if (is_shut_down_ || !press_url_.is_valid()) {
    return;
  }
  VLOG(1) << "LinkPreview OnLongClickTimerFired url=" << press_url_;
  const GURL target_url = press_url_;
  const gfx::Point screen_point = press_screen_point_;
  press_url_ = GURL();

  suppressed_url_ = target_url;
  suppress_until_ = base::TimeTicks::Now() + kSuppressDuration;
  last_triggered_url_ = target_url;

  CreateOrNavigatePreviewSession(target_url, screen_point);

  if (preview_trigger_callback_) {
    preview_trigger_callback_.Run(target_url, screen_point);
  }
}

void LumenLinkPreviewController::ClosePreviewSession() {
  if (closing_session_) {
    return;
  }
  base::AutoReset<bool> reset(&closing_session_, true);
  if (active_overlay_) {
    active_overlay_->Close();
    active_overlay_.reset();
  }
  active_session_.reset();
}

bool LumenLinkPreviewController::IsLinkPreviewEnabled() const {
  if (!browser_) {
    return false;
  }
  Profile* profile = browser_->GetProfile();
  if (!profile || !profile->GetPrefs()) {
    return true;
  }
  return profile->GetPrefs()->GetBoolean(prefs::kLumenLinkPreviewEnabled);
}

void LumenLinkPreviewController::CreateOrNavigatePreviewSession(
    const GURL& url,
    const gfx::Point& screen_point) {
  if (is_shut_down_ || !browser_ || !url.is_valid() ||
      !url.SchemeIsHTTPOrHTTPS()) {
    return;
  }
  Profile* profile = browser_->GetProfile();
  if (!profile) {
    return;
  }
  if (!active_session_) {
    active_session_ = std::make_unique<LumenLinkPreviewSession>(
        profile,
        base::BindRepeating(
            &LumenLinkPreviewController::OnPreviewSessionStateChanged,
            base::Unretained(this)));
  }
  if (!active_overlay_ || !active_overlay_->IsOpen()) {
    active_overlay_ = std::make_unique<LumenLinkPreviewOverlay>(
        browser_, active_session_->web_contents(), screen_point,
        base::BindRepeating(&LumenLinkPreviewController::NavigatePreviewToUrl,
                            base::Unretained(this)),
        base::BindOnce(&LumenLinkPreviewController::OpenPreviewInNewTab,
                       base::Unretained(this)),
        base::BindOnce(&LumenLinkPreviewController::OnOverlayClosed,
                       base::Unretained(this)));
    active_overlay_->Show();
  }
  active_session_->Navigate(url);
}

void LumenLinkPreviewController::OnPreviewSessionStateChanged(
    const LumenLinkPreviewSession::State& state) {
  if (active_overlay_) {
    active_overlay_->UpdateState(state);
  }
}

void LumenLinkPreviewController::NavigatePreviewToUrl(const GURL& url) {
  if (is_shut_down_ || !active_session_ || !url.is_valid() ||
      !url.SchemeIsHTTPOrHTTPS()) {
    return;
  }
  active_session_->Navigate(url);
}

void LumenLinkPreviewController::OpenPreviewInNewTab() {
  if (is_shut_down_ || !browser_ || !active_session_) {
    ClosePreviewSession();
    return;
  }
  GURL target_url = active_session_->state().current_url;
  if (!target_url.is_valid() && active_session_->web_contents()) {
    target_url = active_session_->web_contents()->GetVisibleURL();
  }
  ClosePreviewSession();
  if (target_url.is_valid()) {
    chrome::AddSelectedTabWithURL(browser_, target_url,
                                  ui::PAGE_TRANSITION_LINK);
  }
}

void LumenLinkPreviewController::OnOverlayClosed() {
  if (closing_session_) {
    return;
  }
  base::AutoReset<bool> reset(&closing_session_, true);
  active_overlay_.reset();
  active_session_.reset();
}

}  // namespace lumen

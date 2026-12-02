// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_LINK_PREVIEW_CONTROLLER_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_LINK_PREVIEW_CONTROLLER_H_

#include <memory>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "chrome/browser/ui/kestrel_shell/lumen_link_preview_overlay.h"
#include "chrome/browser/ui/kestrel_shell/lumen_link_preview_session.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "content/public/browser/navigation_throttle_registry.h"
#include "content/public/browser/render_widget_host.h"
#include "content/public/browser/web_contents_observer.h"
#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/point_f.h"
#include "url/gurl.h"

class BrowserWindowInterface;
class TabStripModel;

namespace content {
class RenderFrameHost;
class RenderViewHost;
class WebContents;
}  // namespace content

namespace lumen {

// Window-scoped controller that detects long-clicks on HTTP/HTTPS links in any
// active tab, suppresses the subsequent mouse-up navigation on the underlying
// tab, and triggers a Link Preview callback (which Phase 2/3 binds to the
// isolated preview overlay).
class LumenLinkPreviewController
    : public TabStripModelObserver,
      public content::WebContentsObserver,
      public content::RenderWidgetHost::InputEventObserver {
 public:
  using PreviewTriggerCallback =
      base::RepeatingCallback<void(const GURL& url,
                                   const gfx::Point& screen_point)>;

  static constexpr base::TimeDelta kLongClickDelay = base::Milliseconds(1400);
  static constexpr float kMaxDragDistancePx = 6.0f;
  static constexpr base::TimeDelta kSuppressDuration = base::Milliseconds(1000);

  DECLARE_USER_DATA(LumenLinkPreviewController);

  explicit LumenLinkPreviewController(BrowserWindowInterface* browser);
  LumenLinkPreviewController(const LumenLinkPreviewController&) = delete;
  LumenLinkPreviewController& operator=(const LumenLinkPreviewController&) =
      delete;
  ~LumenLinkPreviewController() override;

  static LumenLinkPreviewController* From(BrowserWindowInterface* browser);
  static void MaybeCreateAndAddThrottle(
      content::NavigationThrottleRegistry& registry);

  void Shutdown();

  // Called from BrowserWebContentsDelegate::UpdateTargetURL.
  void OnTargetURLChanged(content::WebContents* source, const GURL& url);

  // Returns true (and consumes the suppression) if |url| on |source| was just
  // triggered as a long-click preview so the underlying tab does not navigate.
  bool ShouldSuppressNavigation(content::WebContents* source, const GURL& url);

  // Registers a callback invoked when a long-click triggers a preview.
  void SetPreviewTriggerCallbackForTesting(PreviewTriggerCallback callback);

  // Closes and destroys the active isolated preview session, if any.
  void ClosePreviewSession();

  LumenLinkPreviewSession* active_session() const {
    return active_session_.get();
  }
  LumenLinkPreviewOverlay* active_overlay() const {
    return active_overlay_.get();
  }
  const GURL& hovered_url() const { return hovered_url_; }
  const GURL& last_triggered_url() const { return last_triggered_url_; }
  bool is_long_click_timer_running() const {
    return long_click_timer_.IsRunning();
  }

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;

  // content::WebContentsObserver:
  void RenderViewHostChanged(content::RenderViewHost* old_host,
                             content::RenderViewHost* new_host) override;
  void RenderFrameHostChanged(content::RenderFrameHost* old_host,
                              content::RenderFrameHost* new_host) override;
  void DidFinishNavigation(
      content::NavigationHandle* navigation_handle) override;
  void WebContentsDestroyed() override;

  // content::RenderWidgetHost::InputEventObserver:
  void OnInputEvent(const content::RenderWidgetHost& host,
                    const blink::WebInputEvent& event,
                    InputEventSource source) override;

 private:
  void AttachToActiveWebContents();
  void AttachInputObserver(content::WebContents* web_contents);
  void CancelLongClickTimer();
  void OnLongClickTimerFired();
  bool IsLinkPreviewEnabled() const;
  void CreateOrNavigatePreviewSession(const GURL& url,
                                      const gfx::Point& screen_point);
  void OnPreviewSessionStateChanged(const LumenLinkPreviewSession::State& state);
  void NavigatePreviewToUrl(const GURL& url);
  void OpenPreviewInNewTab();
  void OnOverlayClosed();

  raw_ptr<BrowserWindowInterface> browser_ = nullptr;
  raw_ptr<TabStripModel> tab_strip_model_ = nullptr;
  bool is_shut_down_ = false;
  bool closing_session_ = false;

  GURL hovered_url_;
  GURL press_url_;
  gfx::PointF press_point_;
  gfx::Point press_screen_point_;

  GURL suppressed_url_;
  base::TimeTicks suppress_until_;

  GURL last_triggered_url_;
  PreviewTriggerCallback preview_trigger_callback_;
  std::unique_ptr<LumenLinkPreviewSession> active_session_;
  std::unique_ptr<LumenLinkPreviewOverlay> active_overlay_;

  base::OneShotTimer long_click_timer_;
  base::ScopedObservation<content::RenderWidgetHost,
                          content::RenderWidgetHost::InputEventObserver>
      rwh_observation_{this};
  ui::ScopedUnownedUserData<LumenLinkPreviewController>
      scoped_unowned_user_data_;
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_LINK_PREVIEW_CONTROLLER_H_

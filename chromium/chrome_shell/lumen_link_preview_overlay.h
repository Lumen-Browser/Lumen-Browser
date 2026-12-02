// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_LINK_PREVIEW_OVERLAY_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_LINK_PREVIEW_OVERLAY_H_

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "chrome/browser/ui/kestrel_shell/lumen_link_preview_session.h"
#include "ui/gfx/geometry/point.h"
#include "ui/views/widget/widget_observer.h"

class BrowserWindowInterface;

class GURL;

namespace content {
class WebContents;
}  // namespace content

namespace views {
class Widget;
}  // namespace views

namespace lumen {

// Compact floating overlay card hosting an interactive preview WebView,
// live destination URL + security indicator, loading progress bar, and
// top-right "Open in new tab" + Close buttons.
class LumenLinkPreviewOverlay : public views::WidgetObserver {
 public:
  using NavigateUrlCallback = base::RepeatingCallback<void(const GURL&)>;

  LumenLinkPreviewOverlay(BrowserWindowInterface* browser,
                          content::WebContents* preview_contents,
                          const gfx::Point& screen_point,
                          NavigateUrlCallback on_navigate_url,
                          base::OnceClosure on_open_in_new_tab,
                          base::OnceClosure on_closed);
  LumenLinkPreviewOverlay(const LumenLinkPreviewOverlay&) = delete;
  LumenLinkPreviewOverlay& operator=(const LumenLinkPreviewOverlay&) = delete;
  ~LumenLinkPreviewOverlay() override;

  void Show();
  void Close();
  void UpdateState(const LumenLinkPreviewSession::State& state);
  bool IsOpen() const;

  // views::WidgetObserver:
  void OnWidgetDestroying(views::Widget* widget) override;

 private:
  class OverlayBubbleDelegate;

  raw_ptr<views::Widget> widget_ = nullptr;
  raw_ptr<OverlayBubbleDelegate> bubble_delegate_ = nullptr;
  base::OnceClosure on_closed_;
  bool closing_ = false;
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_LINK_PREVIEW_OVERLAY_H_

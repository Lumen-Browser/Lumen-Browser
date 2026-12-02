// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/kestrel_shell/lumen_link_preview_overlay.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/display/display.h"
#include "ui/display/screen.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/button/image_button_factory.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace lumen {

namespace {

constexpr int kDefaultOverlayWidth = 420;
constexpr int kDefaultOverlayHeight = 520;
constexpr int kMinOverlayWidth = 280;
constexpr int kMinOverlayHeight = 260;
constexpr int kHeaderHeight = 36;
constexpr int kProgressBarHeight = 2;
constexpr int kCornerRadius = 14;
constexpr int kPointerOffsetPx = 12;

class PreviewProgressBarView : public views::View {
  METADATA_HEADER(PreviewProgressBarView, views::View)

 public:
  PreviewProgressBarView() {
    SetPreferredSize(gfx::Size(1, kProgressBarHeight));
  }
  PreviewProgressBarView(const PreviewProgressBarView&) = delete;
  PreviewProgressBarView& operator=(const PreviewProgressBarView&) = delete;
  ~PreviewProgressBarView() override = default;

  void SetProgress(bool is_loading, double progress) {
    is_loading_ = is_loading;
    progress_ = std::clamp(progress, 0.0, 1.0);
    SchedulePaint();
  }

  void OnPaint(gfx::Canvas* canvas) override {
    views::View::OnPaint(canvas);
    const ui::ColorProvider* cp = GetColorProvider();
    if (!cp) {
      return;
    }
    // Subtle 1px baseline separator under header.
    canvas->FillRect(gfx::Rect(0, height() - 1, width(), 1),
                     cp->GetColor(ui::kColorSeparator));
    if (is_loading_ && progress_ > 0.0) {
      const int bar_width =
          std::max(8, static_cast<int>(width() * progress_));
      canvas->FillRect(gfx::Rect(0, 0, bar_width, height()),
                       cp->GetColor(ui::kColorButtonBackgroundProminent));
    }
  }

 private:
  bool is_loading_ = false;
  double progress_ = 0.0;
};

BEGIN_METADATA(PreviewProgressBarView)
END_METADATA

gfx::Size ComputeOverlaySize(const gfx::Rect& browser_bounds) {
  if (browser_bounds.IsEmpty()) {
    return gfx::Size(kDefaultOverlayWidth, kDefaultOverlayHeight);
  }
  const int max_w = std::max(kMinOverlayWidth, (browser_bounds.width() * 85) / 100);
  const int max_h =
      std::max(kMinOverlayHeight, (browser_bounds.height() * 85) / 100);
  return gfx::Size(std::min(kDefaultOverlayWidth, max_w),
                   std::min(kDefaultOverlayHeight, max_h));
}

gfx::Rect ComputeAnchorRect(BrowserView* browser_view,
                            const gfx::Point& screen_point,
                            const gfx::Size& overlay_size) {
  gfx::Rect bounds = browser_view->GetBoundsInScreen();
  if (auto* screen = display::Screen::Get()) {
    const gfx::Rect work_area =
        screen->GetDisplayNearestWindow(browser_view->GetWidget()->GetNativeWindow())
            .work_area();
    if (!work_area.IsEmpty()) {
      bounds.Intersect(work_area);
    }
  }
  if (bounds.IsEmpty()) {
    return gfx::Rect(screen_point.x(), screen_point.y(), 1, 1);
  }

  // Place slightly to the right/below pointer if room, otherwise clamp inside
  // the browser bounds.
  int anchor_x = screen_point.x() + kPointerOffsetPx;
  if (anchor_x + overlay_size.width() > bounds.right()) {
    anchor_x = screen_point.x() - overlay_size.width() - kPointerOffsetPx;
  }
  anchor_x = std::clamp(anchor_x, bounds.x() + 8,
                        std::max(bounds.x() + 8,
                                 bounds.right() - overlay_size.width() - 8));

  int anchor_y = screen_point.y() + kPointerOffsetPx;
  if (anchor_y + overlay_size.height() > bounds.bottom()) {
    anchor_y = bounds.bottom() - overlay_size.height() - 8;
  }
  anchor_y = std::max(bounds.y() + 8, anchor_y);

  // BubbleDialogDelegate with TOP_LEFT arrow positions the top-left of the
  // bubble at anchor_rect's bottom-left.
  return gfx::Rect(anchor_x, anchor_y, 1, 1);
}

}  // namespace

class LumenLinkPreviewOverlay::OverlayBubbleDelegate
    : public views::BubbleDialogDelegate {
 public:
  OverlayBubbleDelegate(gfx::NativeView parent_view,
                        const gfx::Rect& anchor_rect,
                        const gfx::Size& overlay_size,
                        Profile* profile,
                        content::WebContents* preview_contents,
                        base::OnceClosure on_open_in_new_tab,
                        base::OnceClosure on_close_requested)
      : views::BubbleDialogDelegate(nullptr, views::BubbleBorder::TOP_LEFT),
        on_open_in_new_tab_(std::move(on_open_in_new_tab)),
        on_close_requested_(std::move(on_close_requested)) {
    SetButtons(0);
    SetShowCloseButton(false);
    SetCanActivate(true);
    set_close_on_deactivate(true);
    set_parent_window(parent_view);
    set_fixed_width(overlay_size.width());
    set_corner_radius(kCornerRadius);
    set_margins(gfx::Insets());
    SetAnchorRect(anchor_rect);

    auto root = std::make_unique<views::View>();
    root->SetPreferredSize(overlay_size);
    auto* root_layout =
        root->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kVertical, gfx::Insets(), 0));
    root_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);

    // Compact 36px header bar.
    auto* header = root->AddChildView(std::make_unique<views::View>());
    header->SetPreferredSize(gfx::Size(overlay_size.width(), kHeaderHeight));
    header->SetBackground(
        views::CreateSolidBackground(ui::kColorBubbleFooterBackground));
    auto* header_layout =
        header->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal,
            gfx::Insets::VH(4, 10), 6));
    header_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);

    security_icon_ =
        header->AddChildView(std::make_unique<views::ImageView>());
    security_icon_->SetImageSize(gfx::Size(14, 14));
    security_icon_->SetPreferredSize(gfx::Size(16, 16));

    // URL container: primary host + muted path.
    auto* url_container =
        header->AddChildView(std::make_unique<views::View>());
    auto* url_layout =
        url_container->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 0));
    url_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    header_layout->SetFlexForView(url_container, 1);

    host_label_ = url_container->AddChildView(std::make_unique<views::Label>(
        u"", views::style::CONTEXT_LABEL, views::style::STYLE_BODY_4_MEDIUM));
    host_label_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    host_label_->SetElideBehavior(gfx::ELIDE_HEAD);
    host_label_->SetEnabledColor(ui::kColorLabelForeground);

    path_label_ = url_container->AddChildView(std::make_unique<views::Label>(
        u"", views::style::CONTEXT_LABEL, views::style::STYLE_BODY_4));
    path_label_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    path_label_->SetElideBehavior(gfx::ELIDE_TAIL);
    path_label_->SetEnabledColor(ui::kColorLabelForegroundSecondary);
    url_layout->SetFlexForView(path_label_, 1);

    // Top-right "Open in new tab" button.
    auto open_btn = views::CreateVectorImageButtonWithNativeTheme(
        base::BindRepeating(&OverlayBubbleDelegate::HandleOpenInNewTab,
                            base::Unretained(this)),
        vector_icons::kOpenInNewFlippableIcon, 16);
    open_btn->SetTooltipText(u"Open in new tab");
    open_btn->SetAccessibleName(u"Open in new tab");
    open_btn->SetPreferredSize(gfx::Size(26, 26));
    header->AddChildView(std::move(open_btn));

    // Close button.
    auto close_btn = views::CreateVectorImageButtonWithNativeTheme(
        base::BindRepeating(&OverlayBubbleDelegate::HandleClose,
                            base::Unretained(this)),
        vector_icons::kCloseIcon, 15);
    close_btn->SetTooltipText(u"Close preview");
    close_btn->SetAccessibleName(u"Close preview");
    close_btn->SetPreferredSize(gfx::Size(26, 26));
    header->AddChildView(std::move(close_btn));

    // Thin 2px loading progress bar.
    progress_bar_ =
        root->AddChildView(std::make_unique<PreviewProgressBarView>());

    // Interactive preview WebView.
    auto web_view = std::make_unique<views::WebView>(profile);
    web_view_ = root->AddChildView(std::move(web_view));
    web_view_->SetWebContents(preview_contents);
    root_layout->SetFlexForView(web_view_, 1);

    SetContentsView(std::move(root));
  }

  ~OverlayBubbleDelegate() override {
    DetachWebContents();
  }

  void DetachWebContents() {
    if (web_view_) {
      web_view_->SetWebContents(nullptr);
    }
  }

  void UpdateState(const LumenLinkPreviewSession::State& state) {
    const GURL& url = state.current_url;
    if (url.is_valid()) {
      host_label_->SetText(base::UTF8ToUTF16(url.host()));
      std::string path = url.PathForRequest();
      if (path == "/") {
        path.clear();
      }
      path_label_->SetText(base::UTF8ToUTF16(path));
      host_label_->SetTooltipText(base::UTF8ToUTF16(url.spec()));
      path_label_->SetTooltipText(base::UTF8ToUTF16(url.spec()));
    } else {
      host_label_->SetText(u"Loading preview...");
      path_label_->SetText(u"");
    }

    if (state.is_secure) {
      security_icon_->SetImage(ui::ImageModel::FromVectorIcon(
          vector_icons::kLockIcon, ui::kColorIcon, 14));
      security_icon_->SetTooltipText(u"Connection is secure");
    } else {
      security_icon_->SetImage(ui::ImageModel::FromVectorIcon(
          vector_icons::kWarningIcon, ui::kColorAlertHighSeverity, 14));
      security_icon_->SetTooltipText(
          state.has_navigation_error ? u"Navigation error" : u"Not secure");
    }

    progress_bar_->SetProgress(state.is_loading, state.load_progress);
  }

 private:
  void HandleOpenInNewTab() {
    if (on_open_in_new_tab_) {
      std::move(on_open_in_new_tab_).Run();
    }
  }

  void HandleClose() {
    if (on_close_requested_) {
      std::move(on_close_requested_).Run();
    }
  }

  raw_ptr<views::ImageView> security_icon_ = nullptr;
  raw_ptr<views::Label> host_label_ = nullptr;
  raw_ptr<views::Label> path_label_ = nullptr;
  raw_ptr<PreviewProgressBarView> progress_bar_ = nullptr;
  raw_ptr<views::WebView> web_view_ = nullptr;
  base::OnceClosure on_open_in_new_tab_;
  base::OnceClosure on_close_requested_;
};

LumenLinkPreviewOverlay::LumenLinkPreviewOverlay(
    BrowserWindowInterface* browser,
    content::WebContents* preview_contents,
    const gfx::Point& screen_point,
    base::OnceClosure on_open_in_new_tab,
    base::OnceClosure on_closed)
    : on_closed_(std::move(on_closed)) {
  if (!browser || !preview_contents) {
    return;
  }
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  if (!browser_view || !browser_view->GetWidget()) {
    return;
  }

  const gfx::Size overlay_size =
      ComputeOverlaySize(browser_view->GetBoundsInScreen());
  const gfx::Rect anchor_rect =
      ComputeAnchorRect(browser_view, screen_point, overlay_size);

  auto bubble = std::make_unique<OverlayBubbleDelegate>(
      browser_view->GetWidget()->GetNativeView(), anchor_rect, overlay_size,
      browser->GetProfile(), preview_contents, std::move(on_open_in_new_tab),
      base::BindOnce(&LumenLinkPreviewOverlay::Close, base::Unretained(this)));
  bubble_delegate_ = bubble.get();
  widget_ =
      views::BubbleDialogDelegate::CreateBubble(bubble.release()).release();
  if (widget_) {
    widget_->AddObserver(this);
  }
}

LumenLinkPreviewOverlay::~LumenLinkPreviewOverlay() {
  Close();
}

void LumenLinkPreviewOverlay::Show() {
  if (widget_) {
    widget_->Show();
    widget_->Activate();
  }
}

void LumenLinkPreviewOverlay::Close() {
  if (closing_) {
    return;
  }
  closing_ = true;
  if (bubble_delegate_) {
    bubble_delegate_->DetachWebContents();
    bubble_delegate_ = nullptr;
  }
  if (widget_) {
    widget_->RemoveObserver(this);
    views::Widget* w = widget_.get();
    widget_ = nullptr;
    w->Close();
  }
  if (on_closed_) {
    std::move(on_closed_).Run();
  }
}

void LumenLinkPreviewOverlay::UpdateState(
    const LumenLinkPreviewSession::State& state) {
  if (bubble_delegate_) {
    bubble_delegate_->UpdateState(state);
  }
}

bool LumenLinkPreviewOverlay::IsOpen() const {
  return widget_ != nullptr && !closing_;
}

void LumenLinkPreviewOverlay::OnWidgetDestroying(views::Widget* widget) {
  if (widget != widget_) {
    return;
  }
  widget_->RemoveObserver(this);
  widget_ = nullptr;
  bubble_delegate_ = nullptr;
  if (!closing_) {
    closing_ = true;
    if (on_closed_) {
      std::move(on_closed_).Run();
    }
  }
}

}  // namespace lumen

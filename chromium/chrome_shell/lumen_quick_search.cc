// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/kestrel_shell/lumen_quick_search.h"

#include <algorithm>
#include <memory>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_command_controller.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/omnibox/omnibox_controller.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/location_bar/location_bar_view.h"
#include "chrome/browser/ui/views/omnibox/omnibox_view_views.h"
#include "chrome/common/pref_names.h"
#include "components/omnibox/browser/location_bar_model.h"
#include "components/prefs/pref_service.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animator.h"
#include "ui/display/display.h"
#include "ui/display/screen.h"
#include "ui/events/event.h"
#include "ui/events/event_handler.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/tween.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/animation/animation_builder.h"
#include "ui/views/background.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_tracker.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

namespace lumen {

namespace {

class LumenQuickSearchBubble;

views::Widget* g_active_quick_search_widget = nullptr;
LumenQuickSearchBubble* g_active_quick_search_bubble = nullptr;
views::ViewTracker* g_active_backdrop_tracker = nullptr;

void CloseBackdropWidget() {
  if (g_active_backdrop_tracker) {
    views::View* backdrop = g_active_backdrop_tracker->view();
    delete g_active_backdrop_tracker;
    g_active_backdrop_tracker = nullptr;
    if (backdrop && backdrop->parent()) {
      backdrop->parent()->RemoveChildViewT(backdrop);
    }
  }
}

class QuickSearchBackdropView : public views::View {
  METADATA_HEADER(QuickSearchBackdropView, views::View)

 public:
  QuickSearchBackdropView() {
    SetProperty(views::kViewIgnoredByLayoutKey, true);
    SetPaintToLayer();
    layer()->SetFillsBoundsOpaquely(false);
    layer()->SetBackgroundBlur(24.0f);
    SetBackground(views::CreateSolidBackground(SkColorSetA(SK_ColorBLACK, 88)));
  }
  QuickSearchBackdropView(const QuickSearchBackdropView&) = delete;
  QuickSearchBackdropView& operator=(const QuickSearchBackdropView&) = delete;
  ~QuickSearchBackdropView() override = default;

  bool OnMousePressed(const ui::MouseEvent& event) override {
    LumenQuickSearchDialog::Close();
    return true;
  }
};

BEGIN_METADATA(QuickSearchBackdropView)
END_METADATA

class QuickSearchContentsView : public views::View {
 public:
  explicit QuickSearchContentsView(
      std::unique_ptr<LocationBarView> location_bar) {
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(), 0));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);
    location_bar_ = AddChildView(std::move(location_bar));
    location_bar_->SetPreferredSize(gfx::Size(592, 40));
  }

  void AddedToWidget() override {
    views::View::AddedToWidget();
    if (!initialized_) {
      initialized_ = true;
      location_bar_->Init();
    }
  }

  LocationBarView* location_bar() { return location_bar_; }

 private:
  raw_ptr<LocationBarView> location_bar_ = nullptr;
  bool initialized_ = false;
};

class LumenQuickSearchBubble : public views::BubbleDialogDelegate,
                               public LocationBarView::Delegate,
                               public views::WidgetObserver,
                               public ui::EventHandler {
 public:
  LumenQuickSearchBubble(gfx::NativeView parent_view,
                         const gfx::Rect& anchor_rect,
                         Browser* browser)
      : views::BubbleDialogDelegate(nullptr, views::BubbleBorder::NONE),
        browser_(browser) {
    SetButtons(0);
    SetShowCloseButton(false);
    SetCanActivate(true);
    set_parent_window(parent_view);
    set_fixed_width(620);
    set_corner_radius(16);
    set_margins(gfx::Insets::VH(10, 14));
    SetAnchorRect(anchor_rect);

    auto loc = std::make_unique<LocationBarView>(
        browser_, browser_->GetProfile(),
        chrome::BrowserCommandController::From(browser_), this,
        /*is_popup_mode=*/false);
    auto contents = std::make_unique<QuickSearchContentsView>(std::move(loc));
    location_bar_ = contents->location_bar();
    SetContentsView(std::move(contents));
  }

  ~LumenQuickSearchBubble() override {
    widget_observation_.Reset();
    location_bar_ = nullptr;
    browser_ = nullptr;
    if (g_active_quick_search_bubble == this) {
      g_active_quick_search_bubble = nullptr;
    }
  }

  void ObserveWidget(views::Widget* widget) {
    if (widget) {
      widget_observation_.Observe(widget);
      if (widget->GetRootView() && !esc_handler_installed_) {
        widget->GetRootView()->AddPreTargetHandler(this);
        esc_handler_installed_ = true;
      }
    }
  }

  // ui::EventHandler:
  void OnKeyEvent(ui::KeyEvent* event) override {
    if (event->type() == ui::EventType::kKeyPressed &&
        event->key_code() == ui::VKEY_ESCAPE) {
      event->SetHandled();
      LumenQuickSearchDialog::Close();
    }
  }

  // views::WidgetObserver:
  void OnWidgetDestroying(views::Widget* widget) override {
    if (esc_handler_installed_ && widget && widget->GetRootView()) {
      widget->GetRootView()->RemovePreTargetHandler(this);
      esc_handler_installed_ = false;
    }
    location_bar_ = nullptr;
    widget_observation_.Reset();
    if (g_active_quick_search_bubble == this) {
      g_active_quick_search_bubble = nullptr;
    }
    if (g_active_quick_search_widget == widget) {
      g_active_quick_search_widget = nullptr;
    }
    CloseBackdropWidget();
  }

  void WindowClosing() override {
    if (esc_handler_installed_ && GetWidget() && GetWidget()->GetRootView()) {
      GetWidget()->GetRootView()->RemovePreTargetHandler(this);
      esc_handler_installed_ = false;
    }
    CloseOmniboxPopup();
    location_bar_ = nullptr;
  }

  void CloseOmniboxPopup() {
    if (location_bar_ && location_bar_->GetOmniboxController()) {
      location_bar_->GetOmniboxController()->StopAutocomplete(
          /*clear_result=*/true);
    }
  }

  void FocusOmnibox() {
    SizeToContents();
    if (location_bar_) {
      if (auto* omnibox = location_bar_->omnibox_view()) {
        omnibox->SetUserText(u"");
        omnibox->RequestFocus();
        omnibox->SelectAll(true);
      }
    }
  }

  // LocationBarView::Delegate:
  content::WebContents* GetWebContents() override {
    return browser_ ? browser_->tab_strip_model()->GetActiveWebContents()
                    : nullptr;
  }

  LocationBarModel* GetLocationBarModel() override {
    return browser_ ? LocationBarModel::From(browser_.get()) : nullptr;
  }

  const LocationBarModel* GetLocationBarModel() const override {
    return browser_ ? LocationBarModel::From(browser_.get()) : nullptr;
  }

  ContentSettingBubbleModelDelegate* GetContentSettingBubbleModelDelegate()
      override {
    return nullptr;
  }

 private:
  raw_ptr<Browser> browser_ = nullptr;
  raw_ptr<LocationBarView> location_bar_ = nullptr;
  bool esc_handler_installed_ = false;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
};

}  // namespace

// static
void LumenQuickSearchDialog::Close() {
  if (g_active_quick_search_bubble) {
    g_active_quick_search_bubble->CloseOmniboxPopup();
    g_active_quick_search_bubble = nullptr;
  }
  if (g_active_quick_search_widget) {
    views::Widget* widget = g_active_quick_search_widget;
    g_active_quick_search_widget = nullptr;
    if (!widget->IsClosed()) {
      widget->Hide();
      widget->Close();
    }
  }
  CloseBackdropWidget();
}

// static
void LumenQuickSearchDialog::Toggle(BrowserWindowInterface* browser_if) {
  if (!browser_if) {
    return;
  }
  if (g_active_quick_search_widget) {
    Close();
    return;
  }

  Browser* browser = static_cast<Browser*>(browser_if);
  if (!browser->GetProfile() ||
      !browser->GetProfile()->GetPrefs()->GetBoolean(
          prefs::kLumenQuickSearchEnabled)) {
    Close();
    return;
  }
  BrowserView* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  if (!browser_view || !browser->GetWindow()) {
    return;
  }

  PrefService* prefs = browser->GetProfile()->GetPrefs();
  const int pos_x =
      std::clamp(prefs->GetInteger(prefs::kLumenQuickSearchPosX), 0, 100);
  const int pos_y =
      std::clamp(prefs->GetInteger(prefs::kLumenQuickSearchPosY), 0, 100);
  const gfx::Rect screen_bounds =
      display::Screen::Get()
          ->GetDisplayNearestWindow(browser_view->GetWidget()->GetNativeWindow())
          .work_area();
  const int max_x_offset = std::max(0, screen_bounds.width() - 620);
  const int anchor_x = screen_bounds.x() + (max_x_offset * pos_x) / 100;
  const int min_y = screen_bounds.y() + 40;
  const int max_y = std::max(min_y, screen_bounds.bottom() - 40);
  const int anchor_y = min_y + ((max_y - min_y) * pos_y) / 100;
  const gfx::Rect anchor_rect(anchor_x, anchor_y, 620, 1);

  CloseBackdropWidget();
  {
    auto backdrop = std::make_unique<QuickSearchBackdropView>();
    backdrop->SetBoundsRect(browser_view->GetLocalBounds());
    views::View* raw_backdrop =
        browser_view->AddChildView(std::move(backdrop));
    g_active_backdrop_tracker = new views::ViewTracker(raw_backdrop);
    if (ui::Layer* backdrop_layer = raw_backdrop->layer();
        backdrop_layer && gfx::Animation::ShouldRenderRichAnimation()) {
      backdrop_layer->SetOpacity(0.0f);
      views::AnimationBuilder()
          .SetPreemptionStrategy(
              ui::LayerAnimator::IMMEDIATELY_ANIMATE_TO_NEW_TARGET)
          .Once()
          .SetDuration(base::Milliseconds(160))
          .SetOpacity(backdrop_layer, 1.0f, gfx::Tween::EASE_OUT);
    }
  }

  auto bubble = std::make_unique<LumenQuickSearchBubble>(
      browser_view->GetWidget()->GetNativeView(), anchor_rect, browser);
  LumenQuickSearchBubble* raw_bubble = bubble.get();
  g_active_quick_search_bubble = raw_bubble;
  views::Widget* widget =
      views::BubbleDialogDelegate::CreateBubble(bubble.release()).release();
  g_active_quick_search_widget = widget;
  raw_bubble->ObserveWidget(widget);
  widget->Show();
  widget->Activate();
  raw_bubble->FocusOmnibox();
}

}  // namespace lumen

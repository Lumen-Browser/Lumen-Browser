// Copyright 2026 Lumen Browser Authors.

#include "chrome/browser/ui/kestrel_shell/lumen_color_picker_controller.h"

#include <array>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/kestrel_shell/lumen_color_picker_service.h"
#include "chrome/browser/ui/kestrel_shell/lumen_dialog_style.h"
#include "chrome/browser/ui/kestrel_shell/lumen_spaces_coordinator.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/tab_strip_region_view.h"
#include "chrome/browser/ui/views/eye_dropper/eye_dropper.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/ui_base_types.h"
#include "ui/color/color_id.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/button/md_text_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/separator.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/flex_layout_view.h"
#include "ui/views/style/typography.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace lumen {

namespace {

constexpr SkColor kDefaultColor = SkColorSetRGB(0x1A, 0x73, 0xE8);

class LumenColorPickerBubble : public views::BubbleDialogDelegate {
 public:
  LumenColorPickerBubble(views::View* anchor_view,
                         views::BubbleBorder::Arrow arrow,
                         BrowserWindowInterface* browser,
                         LumenColorPickerController* controller,
                         views::MenuAnchorPosition anchor_position)
      : views::BubbleDialogDelegate(anchor_view, arrow),
        browser_(browser),
        controller_(controller),
        anchor_view_(anchor_view),
        anchor_position_(anchor_position) {
    SetButtons(0);
    SetShowCloseButton(true);
    SetTitle(u"Color Picker");
    set_fixed_width(340);
    set_margins(gfx::Insets::TLBR(8, 16, 16, 16));

    if (browser_) {
      if (BrowserView* bv = BrowserView::GetBrowserViewForBrowser(browser_);
          bv && bv->tab_strip_view()) {
        expand_on_hover_lock_ = bv->tab_strip_view()->GetExpandOnHoverLock(
            bv->tab_strip_view()->Contains(anchor_view)
                ? ExpandOnHoverLockType::kKeepExpanded
                : ExpandOnHoverLockType::kKeepCurrentState);
      }
    }

    std::vector<SkColor> recent = LumenColorPickerService::GetRecentColors(
        browser_ ? browser_->GetProfile() : nullptr);
    selected_color_ = recent.empty() ? kDefaultColor : recent.front();

    auto contents = std::make_unique<views::View>();
    auto* layout = contents->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(), 10));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);

    // Top action: Pick color directly from website.
    auto pick_btn = std::make_unique<views::MdTextButton>(
        base::BindRepeating(&LumenColorPickerBubble::OnPickClicked,
                            base::Unretained(this)),
        u"Pick Color from Page");
    StyleLumenButton(pick_btn.get(), /*primary=*/true);
    contents->AddChildView(std::move(pick_btn));

    // Preview card + primary HEX label.
    auto* preview_row =
        contents->AddChildView(std::make_unique<views::View>());
    auto* preview_layout =
        preview_row->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal,
            gfx::Insets::VH(10, 12), 12));
    preview_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    StyleLumenCard(preview_row, 12);

    swatch_preview_ =
        preview_row->AddChildView(std::make_unique<views::View>());
    swatch_preview_->SetPreferredSize(gfx::Size(40, 40));

    auto* preview_text =
        preview_row->AddChildView(std::make_unique<views::View>());
    preview_text->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(), 2));
    preview_layout->SetFlexForView(preview_text, 1);

    preview_hex_label_ =
        preview_text->AddChildView(std::make_unique<views::Label>(
            u"", views::style::CONTEXT_DIALOG_TITLE,
            views::style::STYLE_PRIMARY));
    preview_hex_label_->SetHorizontalAlignment(gfx::ALIGN_LEFT);

    auto* preview_sub =
        preview_text->AddChildView(std::make_unique<views::Label>(
            u"Click any format below to copy", views::style::CONTEXT_LABEL,
            views::style::STYLE_SECONDARY));
    preview_sub->SetHorizontalAlignment(gfx::ALIGN_LEFT);

    // Format rows: HEX, RGB, HSL.
    hex_value_label_ = AddFormatRow(contents.get(), u"HEX", 0);
    rgb_value_label_ = AddFormatRow(contents.get(), u"RGB", 1);
    hsl_value_label_ = AddFormatRow(contents.get(), u"HSL", 2);

    contents->AddChildView(std::make_unique<views::Separator>());

    // Recent swatches header + grid.
    auto* recent_header =
        contents->AddChildView(std::make_unique<views::FlexLayoutView>());
    recent_header->SetOrientation(views::LayoutOrientation::kHorizontal);
    recent_header->SetMainAxisAlignment(views::LayoutAlignment::kStart);
    recent_header->SetCrossAxisAlignment(views::LayoutAlignment::kCenter);

    auto* recent_lbl = recent_header->AddChildView(
        std::make_unique<views::Label>(u"Recent colors",
                                       views::style::CONTEXT_LABEL,
                                       views::style::STYLE_BODY_4_MEDIUM));
    recent_lbl->SetProperty(
        views::kFlexBehaviorKey,
        views::FlexSpecification(views::MinimumFlexSizeRule::kScaleToZero,
                                 views::MaximumFlexSizeRule::kUnbounded));
    recent_lbl->SetHorizontalAlignment(gfx::ALIGN_LEFT);

    auto clear_btn = std::make_unique<views::MdTextButton>(
        base::BindRepeating(&LumenColorPickerBubble::OnClearHistory,
                            base::Unretained(this)),
        u"Clear");
    StyleLumenTextButton(clear_btn.get());
    recent_header->AddChildView(std::move(clear_btn));

    recent_swatches_row_ =
        contents->AddChildView(std::make_unique<views::FlexLayoutView>());
    recent_swatches_row_->SetOrientation(views::LayoutOrientation::kHorizontal);
    recent_swatches_row_->SetDefault(views::kMarginsKey, gfx::Insets::VH(2, 3));

    SetContentsView(std::move(contents));
    UpdateColorUI(selected_color_);
    RebuildRecentSwatches();
  }

  ~LumenColorPickerBubble() override = default;

  void WindowClosing() override { expand_on_hover_lock_.reset(); }

 private:
  views::Label* AddFormatRow(views::View* parent,
                             const std::u16string& format_name,
                             size_t index) {
    auto* row = parent->AddChildView(std::make_unique<views::View>());
    auto* row_layout = row->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal, gfx::Insets::VH(4, 10), 8));
    row_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    StyleLumenCard(row, 10);

    auto* tag = row->AddChildView(std::make_unique<views::Label>(
        format_name, views::style::CONTEXT_LABEL,
        views::style::STYLE_BODY_4_MEDIUM));
    tag->SetPreferredSize(gfx::Size(34, 20));
    tag->SetHorizontalAlignment(gfx::ALIGN_LEFT);

    auto* val_lbl = row->AddChildView(std::make_unique<views::Label>(
        u"", views::style::CONTEXT_LABEL, views::style::STYLE_PRIMARY));
    val_lbl->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    val_lbl->SetElideBehavior(gfx::ELIDE_TAIL);
    row_layout->SetFlexForView(val_lbl, 1);

    auto copy_btn = std::make_unique<views::MdTextButton>(
        base::BindRepeating(&LumenColorPickerBubble::OnCopyFormat,
                            base::Unretained(this), index),
        u"Copy");
    StyleLumenButton(copy_btn.get(), /*primary=*/false, 8.0f);
    copy_buttons_[index] = row->AddChildView(std::move(copy_btn));
    return val_lbl;
  }

  void UpdateColorUI(SkColor color) {
    selected_color_ = color;
    swatch_preview_->SetBackground(
        views::CreateRoundedRectBackground(color, 8));
    swatch_preview_->SetBorder(
        views::CreateRoundedRectBorder(1, 8, ui::kColorSeparator));

    std::u16string hex =
        base::UTF8ToUTF16(LumenColorPickerService::FormatHex(color));
    std::u16string rgb =
        base::UTF8ToUTF16(LumenColorPickerService::FormatRgb(color));
    std::u16string hsl =
        base::UTF8ToUTF16(LumenColorPickerService::FormatHsl(color));

    preview_hex_label_->SetText(hex);
    hex_value_label_->SetText(hex);
    rgb_value_label_->SetText(rgb);
    hsl_value_label_->SetText(hsl);
  }

  void RebuildRecentSwatches() {
    recent_swatches_row_->RemoveAllChildViews();
    std::vector<SkColor> recent = LumenColorPickerService::GetRecentColors(
        browser_ ? browser_->GetProfile() : nullptr);
    if (recent.empty()) {
      auto* empty = recent_swatches_row_->AddChildView(
          std::make_unique<views::Label>(u"No recent colors yet.",
                                         views::style::CONTEXT_LABEL,
                                         views::style::STYLE_SECONDARY));
      empty->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    } else {
      for (SkColor c : recent) {
        std::u16string hex =
            base::UTF8ToUTF16(LumenColorPickerService::FormatHex(c));
        auto swatch = std::make_unique<views::LabelButton>(
            base::BindRepeating(&LumenColorPickerBubble::UpdateColorUI,
                                base::Unretained(this), c),
            u"");
        swatch->SetPreferredSize(gfx::Size(22, 22));
        swatch->SetTooltipText(hex);
        swatch->SetAccessibleName(hex);
        swatch->SetBackground(views::CreateRoundedRectBackground(c, 6));
        swatch->SetBorder(
            views::CreateRoundedRectBorder(1, 6, ui::kColorSeparator));
        recent_swatches_row_->AddChildView(std::move(swatch));
      }
    }
    if (GetWidget()) {
      SizeToContents();
    }
  }

  void OnPickClicked() {
    if (controller_) {
      controller_->StartPicking(browser_, anchor_view_, anchor_position_);
    }
  }

  void OnCopyFormat(size_t index) {
    std::string text;
    if (index == 0) {
      text = LumenColorPickerService::FormatHex(selected_color_);
    } else if (index == 1) {
      text = LumenColorPickerService::FormatRgb(selected_color_);
    } else {
      text = LumenColorPickerService::FormatHsl(selected_color_);
    }
    LumenColorPickerService::CopyToClipboard(text);

    for (size_t i = 0; i < 3; ++i) {
      if (copy_buttons_[i]) {
        copy_buttons_[i]->SetText(i == index ? u"Copied" : u"Copy");
      }
    }
    copy_reset_timer_.Start(
        FROM_HERE, base::Milliseconds(1500),
        base::BindOnce(&LumenColorPickerBubble::ResetCopyLabels,
                       base::Unretained(this)));
  }

  void ResetCopyLabels() {
    for (size_t i = 0; i < 3; ++i) {
      if (copy_buttons_[i]) {
        copy_buttons_[i]->SetText(u"Copy");
      }
    }
  }

  void OnClearHistory() {
    if (browser_ && browser_->GetProfile()) {
      LumenColorPickerService::ClearHistory(browser_->GetProfile());
      RebuildRecentSwatches();
    }
  }

  raw_ptr<BrowserWindowInterface> browser_ = nullptr;
  std::unique_ptr<ExpandOnHoverLock> expand_on_hover_lock_;
  raw_ptr<LumenColorPickerController> controller_ = nullptr;
  raw_ptr<views::View> anchor_view_ = nullptr;
  views::MenuAnchorPosition anchor_position_;
  SkColor selected_color_ = kDefaultColor;

  raw_ptr<views::View> swatch_preview_ = nullptr;
  raw_ptr<views::Label> preview_hex_label_ = nullptr;
  raw_ptr<views::Label> hex_value_label_ = nullptr;
  raw_ptr<views::Label> rgb_value_label_ = nullptr;
  raw_ptr<views::Label> hsl_value_label_ = nullptr;
  std::array<raw_ptr<views::MdTextButton>, 3> copy_buttons_ = {nullptr, nullptr,
                                                               nullptr};
  raw_ptr<views::FlexLayoutView> recent_swatches_row_ = nullptr;
  base::OneShotTimer copy_reset_timer_;
};

}  // namespace

LumenColorPickerController::LumenColorPickerController() = default;
LumenColorPickerController::~LumenColorPickerController() = default;

void LumenColorPickerController::ShowBubble(
    BrowserWindowInterface* browser,
    views::View* anchor_view,
    views::MenuAnchorPosition anchor_position) {
  if (bubble_widget_ && !bubble_widget_->IsClosed()) {
    bubble_widget_.reset();
    return;
  }
  bubble_widget_.reset();
  browser_ = browser;
  anchor_view_ = anchor_view;
  anchor_position_ = anchor_position;
  OpenBubbleInternal();
}

void LumenColorPickerController::StartPicking(
    BrowserWindowInterface* browser,
    views::View* anchor_view,
    views::MenuAnchorPosition anchor_position) {
  bubble_widget_.reset();
  browser_ = browser;
  anchor_view_ = anchor_view;
  anchor_position_ = anchor_position;

  if (!browser_ || !browser_->GetTabStripModel()) {
    return;
  }
  content::WebContents* active_wc =
      browser_->GetTabStripModel()->GetActiveWebContents();
  if (!active_wc || !active_wc->GetPrimaryMainFrame()) {
    return;
  }
  eye_dropper_ = ShowEyeDropper(active_wc->GetPrimaryMainFrame(), this);
}

void LumenColorPickerController::ColorSelected(SkColor color) {
  if (browser_ && browser_->GetProfile()) {
    LumenColorPickerService::RecordPickedColor(browser_->GetProfile(), color);
    LumenColorPickerService::CopyToClipboard(
        LumenColorPickerService::FormatHex(color));
    if (LumenSpacesCoordinator* spaces =
            LumenSpacesCoordinator::From(browser_)) {
      if (const LumenSpace* active = spaces->GetActiveSpace()) {
        LumenSpaceTheme updated_theme = active->theme;
        updated_theme.seed_color = color;
        updated_theme.dynamic_theme_enabled = false;
        spaces->UpdateActiveSpaceTheme(updated_theme);
      }
    }
  }
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&LumenColorPickerController::FinishPicking,
                                weak_factory_.GetWeakPtr(), true));
}

void LumenColorPickerController::ColorSelectionCanceled() {
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&LumenColorPickerController::FinishPicking,
                                weak_factory_.GetWeakPtr(), false));
}

void LumenColorPickerController::FinishPicking(bool reopen_bubble) {
  eye_dropper_.reset();
  if (reopen_bubble) {
    OpenBubbleInternal();
  }
}

void LumenColorPickerController::OpenBubbleInternal() {
  if (!browser_ || !browser_->GetProfile() || !anchor_view_ ||
      !anchor_view_->GetWidget()) {
    return;
  }
  views::BubbleBorder::Arrow arrow =
      anchor_position_ == views::MenuAnchorPosition::kTopRight
          ? views::BubbleBorder::TOP_RIGHT
          : views::BubbleBorder::BOTTOM_LEFT;
  auto bubble = std::make_unique<LumenColorPickerBubble>(
      anchor_view_, arrow, browser_, this, anchor_position_);
  bubble_widget_ =
      views::BubbleDialogDelegate::CreateBubble(bubble.release());
  bubble_widget_->Show();
}

}  // namespace lumen

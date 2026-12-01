// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/kestrel_shell/lumen_space_editor_bubble.h"

#include <array>
#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/ui/kestrel_shell/lumen_spaces_coordinator.h"
#include "chrome/browser/ui/kestrel_shell/lumen_spaces_service.h"
#include "chrome/browser/ui/kestrel_shell/lumen_spaces_types.h"
#include "third_party/blink/public/common/page/page_zoom.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/button/md_text_button.h"
#include "ui/views/controls/button/toggle_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/separator.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/flex_layout_view.h"
#include "ui/views/view.h"

namespace lumen {

namespace {

constexpr std::array<const char16_t*, 12> kPresetEmojis = {
    u"🏠", u"💼", u"🎓", u"🚀", u"🎨", u"🔬",
    u"🎮", u"📚", u"⚡", u"🌿", u"🎵", u"🔒",
};

constexpr std::array<SkColor, 8> kPresetColors = {
    SkColorSetRGB(0x3B, 0x82, 0xF6),  // Blue
    SkColorSetRGB(0x8B, 0x5C, 0xF6),  // Purple
    SkColorSetRGB(0xEC, 0x48, 0x99),  // Pink
    SkColorSetRGB(0xEF, 0x44, 0x44),  // Red
    SkColorSetRGB(0xF5, 0x9E, 0x0B),  // Amber
    SkColorSetRGB(0x10, 0xB9, 0x81),  // Emerald
    SkColorSetRGB(0x06, 0xB6, 0xD4),  // Cyan
    SkColorSetRGB(0x64, 0x74, 0x8B),  // Slate
};

class LumenSpaceEditorBubbleView : public views::BubbleDialogDelegate {
 public:
  LumenSpaceEditorBubbleView(views::View* anchor_view,
                             views::BubbleBorder::Arrow arrow,
                             LumenSpacesCoordinator* coordinator,
                             std::optional<std::string> editing_space_id)
      : views::BubbleDialogDelegate(anchor_view, arrow),
        coordinator_(coordinator),
        editing_space_id_(std::move(editing_space_id)) {
    SetShowTitle(false);
    SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
    set_margins(gfx::Insets(16));
    set_fixed_width(320);

    if (editing_space_id_.has_value() && coordinator_ &&
        coordinator_->service()) {
      if (const LumenSpace* existing =
              coordinator_->service()->GetSpaceById(*editing_space_id_)) {
        selected_emoji_ = existing->emoji;
        draft_theme_ = existing->theme;
        draft_settings_ = existing->settings;
        initial_name_ = existing->name;
      }
    }

    BuildContents();
  }

  ~LumenSpaceEditorBubbleView() override = default;

  views::View* GetInitiallyFocusedView() override { return name_field_; }

 private:
  void BuildContents() {
    auto root = std::make_unique<views::View>();
    root->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(), 10));

    // Header (pinned at top).
    auto* header = root->AddChildView(std::make_unique<views::Label>(
        editing_space_id_.has_value() ? u"Edit Space" : u"New Space"));
    header->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    header->SetFontList(
        header->font_list().DeriveWithSizeDelta(2).DeriveWithWeight(
            gfx::Font::Weight::SEMIBOLD));

    // Scrollable body so all theme/settings options fit on smaller screens.
    auto* scroll_view =
        root->AddChildView(std::make_unique<views::ScrollView>());
    scroll_view->ClipHeightTo(0, 340);
    scroll_view->SetDrawOverflowIndicator(false);
    auto body_ptr = std::make_unique<views::View>();
    body_ptr->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets::TLBR(0, 0, 0, 4),
        8));
    views::View* body = scroll_view->SetContents(std::move(body_ptr));

    // Name textfield.
    name_field_ = body->AddChildView(std::make_unique<views::Textfield>());
    name_field_->SetPlaceholderText(u"Space name (e.g. Work, School)");
    name_field_->GetViewAccessibility().SetName(u"Space name");
    name_field_->SetText(initial_name_);

    // Emoji picker (2 rows of 6).
    auto* emoji_label =
        body->AddChildView(std::make_unique<views::Label>(u"Icon"));
    emoji_label->SetHorizontalAlignment(gfx::ALIGN_LEFT);

    for (size_t row = 0; row < 2; ++row) {
      auto* row_view =
          body->AddChildView(std::make_unique<views::FlexLayoutView>());
      row_view->SetOrientation(views::LayoutOrientation::kHorizontal);
      for (size_t col = 0; col < 6; ++col) {
        const std::u16string emoji = kPresetEmojis[row * 6 + col];
        auto btn = std::make_unique<views::LabelButton>(
            base::BindRepeating(&LumenSpaceEditorBubbleView::SelectEmoji,
                                base::Unretained(this), emoji),
            emoji);
        btn->SetMinSize(gfx::Size(38, 28));
        btn->SetHorizontalAlignment(gfx::ALIGN_CENTER);
        btn->SetProperty(views::kMarginsKey, gfx::Insets::TLBR(0, 0, 0, 4));
        emoji_buttons_.push_back({emoji, row_view->AddChildView(std::move(btn))});
      }
    }

    body->AddChildView(std::make_unique<views::Separator>());

    // Theme color swatches.
    auto* theme_label =
        body->AddChildView(std::make_unique<views::Label>(u"Theme"));
    theme_label->SetHorizontalAlignment(gfx::ALIGN_LEFT);

    auto* swatch_row =
        body->AddChildView(std::make_unique<views::FlexLayoutView>());
    swatch_row->SetOrientation(views::LayoutOrientation::kHorizontal);
    auto default_color_btn = std::make_unique<views::LabelButton>(
        base::BindRepeating(&LumenSpaceEditorBubbleView::SelectSeedColor,
                            base::Unretained(this), std::nullopt),
        u"Auto");
    default_color_btn->SetMinSize(gfx::Size(44, 24));
    default_color_btn->SetProperty(views::kMarginsKey,
                                   gfx::Insets::TLBR(0, 0, 0, 4));
    color_buttons_.push_back(
        {std::nullopt, swatch_row->AddChildView(std::move(default_color_btn))});

    for (size_t i = 0; i < kPresetColors.size(); ++i) {
      SkColor color = kPresetColors[i];
      auto btn = std::make_unique<views::LabelButton>(
          base::BindRepeating(&LumenSpaceEditorBubbleView::SelectSeedColor,
                              base::Unretained(this),
                              std::optional<SkColor>(color)),
          u"");
      btn->SetMinSize(gfx::Size(22, 22));
      btn->SetAccessibleName(u"Theme color " +
                             base::NumberToString16(i + 1));
      btn->SetBackground(views::CreateRoundedRectBackground(color, 11));
      btn->SetProperty(views::kMarginsKey, gfx::Insets::TLBR(0, 0, 0, 4));
      color_buttons_.push_back(
          {color, swatch_row->AddChildView(std::move(btn))});
    }

    // Color scheme buttons (System / Light / Dark).
    auto* scheme_row =
        body->AddChildView(std::make_unique<views::FlexLayoutView>());
    scheme_row->SetOrientation(views::LayoutOrientation::kHorizontal);
    struct SchemeOption {
      LumenSpaceTheme::ColorScheme scheme;
      const char16_t* label;
    };
    const std::array<SchemeOption, 3> schemes = {{
        {LumenSpaceTheme::ColorScheme::kSystem, u"System"},
        {LumenSpaceTheme::ColorScheme::kLight, u"Light"},
        {LumenSpaceTheme::ColorScheme::kDark, u"Dark"},
    }};
    for (const auto& opt : schemes) {
      auto btn = std::make_unique<views::MdTextButton>(
          base::BindRepeating(&LumenSpaceEditorBubbleView::SelectColorScheme,
                              base::Unretained(this), opt.scheme),
          opt.label);
      btn->SetProperty(views::kMarginsKey, gfx::Insets::TLBR(0, 0, 0, 6));
      scheme_buttons_.push_back(
          {opt.scheme, scheme_row->AddChildView(std::move(btn))});
    }

    // Dynamic Theme & Subtle Noise toggles.
    dynamic_theme_toggle_ = AddToggleRow(
        body, u"Dynamic theme from site",
        draft_theme_.dynamic_theme_enabled,
        base::BindRepeating(&LumenSpaceEditorBubbleView::OnToggleDynamicTheme,
                            base::Unretained(this)));
    noise_toggle_ = AddToggleRow(
        body, u"Subtle noise texture", draft_theme_.noise_enabled,
        base::BindRepeating(&LumenSpaceEditorBubbleView::OnToggleNoise,
                            base::Unretained(this)));

    body->AddChildView(std::make_unique<views::Separator>());

    // Per-space Settings.
    auto* settings_label =
        body->AddChildView(std::make_unique<views::Label>(u"Space Settings"));
    settings_label->SetHorizontalAlignment(gfx::ALIGN_LEFT);

    shields_toggle_ = AddToggleRow(
        body, u"Shields (Ad & Tracker Blocker)",
        draft_settings_.shields_enabled,
        base::BindRepeating(&LumenSpaceEditorBubbleView::OnToggleShields,
                            base::Unretained(this)));
    mute_toggle_ = AddToggleRow(
        body, u"Mute all tabs in space", draft_settings_.mute_all_tabs,
        base::BindRepeating(&LumenSpaceEditorBubbleView::OnToggleMute,
                            base::Unretained(this)));

    // Default Zoom row.
    auto* zoom_row = body->AddChildView(std::make_unique<views::View>());
    auto* zoom_layout =
        zoom_row->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 6));
    zoom_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    auto* zoom_title =
        zoom_row->AddChildView(std::make_unique<views::Label>(u"Default Zoom"));
    zoom_title->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    zoom_layout->SetFlexForView(zoom_title, 1);

    auto* zoom_minus = zoom_row->AddChildView(std::make_unique<views::MdTextButton>(
        base::BindRepeating(&LumenSpaceEditorBubbleView::AdjustZoom,
                            base::Unretained(this), -0.5),
        u"-"));
    zoom_minus->SetMinSize(gfx::Size(28, 24));
    zoom_label_ = zoom_row->AddChildView(std::make_unique<views::Label>(u"100%"));
    zoom_label_->SetProperty(views::kMarginsKey, gfx::Insets::VH(0, 6));
    auto* zoom_plus = zoom_row->AddChildView(std::make_unique<views::MdTextButton>(
        base::BindRepeating(&LumenSpaceEditorBubbleView::AdjustZoom,
                            base::Unretained(this), 0.5),
        u"+"));
    zoom_plus->SetMinSize(gfx::Size(28, 24));

    root->AddChildView(std::make_unique<views::Separator>());

    // Action buttons (pinned at bottom).
    auto* footer =
        root->AddChildView(std::make_unique<views::FlexLayoutView>());
    footer->SetOrientation(views::LayoutOrientation::kHorizontal);

    if (editing_space_id_.has_value() && coordinator_ &&
        coordinator_->service() &&
        coordinator_->service()->spaces().size() > 1) {
      auto* delete_btn = footer->AddChildView(
          std::make_unique<views::MdTextButton>(
              base::BindRepeating(&LumenSpaceEditorBubbleView::OnDelete,
                                  base::Unretained(this)),
              u"Delete"));
      delete_btn->SetStyle(ui::ButtonStyle::kText);
    }

    auto* spacer = footer->AddChildView(std::make_unique<views::View>());
    spacer->SetProperty(
        views::kFlexBehaviorKey,
        views::FlexSpecification(views::MinimumFlexSizeRule::kScaleToZero,
                                 views::MaximumFlexSizeRule::kUnbounded));

    auto* cancel_btn = footer->AddChildView(std::make_unique<views::MdTextButton>(
        base::BindRepeating(&LumenSpaceEditorBubbleView::CloseBubble,
                            base::Unretained(this)),
        u"Cancel"));
    cancel_btn->SetProperty(views::kMarginsKey, gfx::Insets::TLBR(0, 0, 0, 6));

    auto* save_btn = footer->AddChildView(std::make_unique<views::MdTextButton>(
        base::BindRepeating(&LumenSpaceEditorBubbleView::OnSave,
                            base::Unretained(this)),
        editing_space_id_.has_value() ? u"Save" : u"Create"));
    save_btn->SetStyle(ui::ButtonStyle::kProminent);

    SetContentsView(std::move(root));
    RefreshSelections();
  }

  views::ToggleButton* AddToggleRow(views::View* parent,
                                    const std::u16string& label_text,
                                    bool initial_value,
                                    base::RepeatingClosure callback) {
    auto* row = parent->AddChildView(std::make_unique<views::View>());
    auto* layout = row->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 8));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    auto* label = row->AddChildView(std::make_unique<views::Label>(label_text));
    label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    layout->SetFlexForView(label, 1);
    auto* toggle = row->AddChildView(
        std::make_unique<views::ToggleButton>(std::move(callback)));
    toggle->GetViewAccessibility().SetName(label_text);
    toggle->SetIsOn(initial_value);
    return toggle;
  }

  void SelectEmoji(const std::u16string& emoji) {
    selected_emoji_ = emoji;
    RefreshSelections();
  }

  void SelectSeedColor(std::optional<SkColor> color) {
    draft_theme_.seed_color = color;
    RefreshSelections();
  }

  void SelectColorScheme(LumenSpaceTheme::ColorScheme scheme) {
    draft_theme_.color_scheme = scheme;
    RefreshSelections();
  }

  void OnToggleDynamicTheme() {
    draft_theme_.dynamic_theme_enabled = dynamic_theme_toggle_->GetIsOn();
  }

  void OnToggleNoise() {
    draft_theme_.noise_enabled = noise_toggle_->GetIsOn();
  }

  void OnToggleShields() {
    draft_settings_.shields_enabled = shields_toggle_->GetIsOn();
  }

  void OnToggleMute() {
    draft_settings_.mute_all_tabs = mute_toggle_->GetIsOn();
  }

  void AdjustZoom(double delta) {
    draft_settings_.default_zoom_level =
        std::clamp(draft_settings_.default_zoom_level + delta, -2.0, 3.0);
    RefreshSelections();
  }

  void RefreshSelections() {
    for (const auto& [emoji, btn] : emoji_buttons_) {
      if (emoji == selected_emoji_) {
        btn->SetBackground(views::CreateRoundedRectBackground(
            SkColorSetA(SK_ColorGRAY, 64), 6));
      } else {
        btn->SetBackground(nullptr);
      }
    }
    for (const auto& [color, btn] : color_buttons_) {
      if (color == draft_theme_.seed_color) {
        btn->SetBorder(views::CreateRoundedRectBorder(
            2, color.has_value() ? 12 : 6, SK_ColorWHITE));
      } else {
        btn->SetBorder(nullptr);
      }
    }
    for (const auto& [scheme, btn] : scheme_buttons_) {
      btn->SetStyle(scheme == draft_theme_.color_scheme
                        ? ui::ButtonStyle::kTonal
                        : ui::ButtonStyle::kDefault);
    }
    if (zoom_label_) {
      const int pct = static_cast<int>(
          std::lround(blink::ZoomLevelToZoomFactor(
                          draft_settings_.default_zoom_level) *
                      100.0));
      zoom_label_->SetText(base::NumberToString16(pct) + u"%");
    }
  }

  void OnSave() {
    if (!coordinator_ || !coordinator_->service()) {
      CloseBubble();
      return;
    }
    std::u16string name(name_field_->GetText());
    if (name.empty()) {
      name = editing_space_id_.has_value() ? initial_name_ : u"New Space";
    }

    if (editing_space_id_.has_value()) {
      const std::string id = *editing_space_id_;
      coordinator_->service()->RenameSpace(id, name, selected_emoji_);
      coordinator_->service()->UpdateSpaceTheme(id, draft_theme_);
      coordinator_->service()->UpdateSpaceSettings(id, draft_settings_);
    } else {
      const LumenSpace* created =
          coordinator_->CreateAndSwitchToSpace(name, selected_emoji_);
      if (created) {
        coordinator_->UpdateActiveSpaceTheme(draft_theme_);
        coordinator_->UpdateActiveSpaceSettings(draft_settings_);
      }
    }
    CloseBubble();
  }

  void OnDelete() {
    if (coordinator_ && editing_space_id_.has_value()) {
      coordinator_->DeleteSpace(*editing_space_id_);
    }
    CloseBubble();
  }

  void CloseBubble() {
    if (GetWidget()) {
      GetWidget()->CloseWithReason(views::Widget::ClosedReason::kCancelButtonClicked);
    }
  }

  raw_ptr<LumenSpacesCoordinator> coordinator_;
  std::optional<std::string> editing_space_id_;
  std::u16string initial_name_;
  std::u16string selected_emoji_ = u"🚀";
  LumenSpaceTheme draft_theme_;
  LumenSpaceSettings draft_settings_;

  raw_ptr<views::Textfield> name_field_ = nullptr;
  raw_ptr<views::ToggleButton> dynamic_theme_toggle_ = nullptr;
  raw_ptr<views::ToggleButton> noise_toggle_ = nullptr;
  raw_ptr<views::ToggleButton> shields_toggle_ = nullptr;
  raw_ptr<views::ToggleButton> mute_toggle_ = nullptr;
  raw_ptr<views::Label> zoom_label_ = nullptr;

  std::vector<std::pair<std::u16string, raw_ptr<views::LabelButton>>>
      emoji_buttons_;
  std::vector<std::pair<std::optional<SkColor>, raw_ptr<views::LabelButton>>>
      color_buttons_;
  std::vector<std::pair<LumenSpaceTheme::ColorScheme, raw_ptr<views::MdTextButton>>>
      scheme_buttons_;
};

}  // namespace

// static
views::Widget* LumenSpaceEditorBubble::Show(
    views::View* anchor_view,
    views::BubbleBorder::Arrow arrow,
    LumenSpacesCoordinator* coordinator,
    std::optional<std::string> editing_space_id) {
  auto bubble = std::make_unique<LumenSpaceEditorBubbleView>(
      anchor_view, arrow, coordinator, std::move(editing_space_id));
  views::Widget* widget =
      views::BubbleDialogDelegate::CreateBubble(bubble.release()).release();
  widget->Show();
  return widget;
}

}  // namespace lumen

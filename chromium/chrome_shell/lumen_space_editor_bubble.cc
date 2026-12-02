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
#include "chrome/browser/ui/kestrel_shell/lumen_dialog_style.h"
#include "chrome/browser/ui/kestrel_shell/lumen_space_auth.h"
#include "chrome/browser/ui/kestrel_shell/lumen_spaces_coordinator.h"
#include "chrome/browser/ui/kestrel_shell/lumen_spaces_service.h"
#include "chrome/browser/ui/kestrel_shell/lumen_spaces_types.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/tab_strip_region_view.h"
#include "third_party/blink/public/common/page/page_zoom.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/ime/text_input_type.h"
#include "ui/color/color_id.h"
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
    set_margins(gfx::Insets(12));
    set_fixed_width(300);

    if (anchor_view && anchor_view->GetWidget()) {
      if (BrowserView* bv = BrowserView::GetBrowserViewForNativeWindow(
              anchor_view->GetWidget()->GetNativeWindow());
          bv && bv->tab_strip_view()) {
        expand_on_hover_lock_ = bv->tab_strip_view()->GetExpandOnHoverLock(
            bv->tab_strip_view()->Contains(anchor_view)
                ? ExpandOnHoverLockType::kKeepExpanded
                : ExpandOnHoverLockType::kKeepCurrentState);
      }
    }

    if (editing_space_id_.has_value() && coordinator_ &&
        coordinator_->service()) {
      if (const LumenSpace* existing =
              coordinator_->service()->GetSpaceById(*editing_space_id_)) {
        selected_emoji_ = existing->emoji;
        draft_theme_ = existing->theme;
        draft_settings_ = existing->settings;
        draft_lock_mode_ = existing->lock_mode;
        existing_password_salt_ = existing->password_salt;
        existing_password_hash_ = existing->password_hash;
        draft_settings_ = existing->settings;
        initial_name_ = existing->name;
      }
    }

    BuildContents();
  }

  ~LumenSpaceEditorBubbleView() override = default;

  void WindowClosing() override { expand_on_hover_lock_.reset(); }

  views::View* GetInitiallyFocusedView() override { return name_field_; }

 private:
  void BuildContents() {
    auto root = std::make_unique<views::View>();
    root->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(), 6));

    // Header.
    auto* header = root->AddChildView(std::make_unique<views::Label>(
        editing_space_id_.has_value() ? u"Edit Space" : u"New Space"));
    header->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    header->SetFontList(
        header->font_list().DeriveWithSizeDelta(1).DeriveWithWeight(
            gfx::Font::Weight::SEMIBOLD));

    views::View* body = root.get();

    // Name textfield.
    name_field_ = body->AddChildView(std::make_unique<views::Textfield>());
    name_field_->SetPlaceholderText(u"Space name (e.g. Work, School)");
    name_field_->GetViewAccessibility().SetName(u"Space name");
    name_field_->SetText(initial_name_);

    // Emoji picker (2 compact rows of 6).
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
        btn->SetMinSize(gfx::Size(36, 24));
        btn->SetHorizontalAlignment(gfx::ALIGN_CENTER);
        btn->SetProperty(views::kMarginsKey, gfx::Insets::TLBR(0, 0, 0, 4));
        emoji_buttons_.push_back({emoji, row_view->AddChildView(std::move(btn))});
      }
    }

    // Theme color swatches.
    auto* swatch_row =
        body->AddChildView(std::make_unique<views::FlexLayoutView>());
    swatch_row->SetOrientation(views::LayoutOrientation::kHorizontal);
    auto default_color_btn = std::make_unique<views::LabelButton>(
        base::BindRepeating(&LumenSpaceEditorBubbleView::SelectSeedColor,
                            base::Unretained(this), std::nullopt),
        u"Auto");
    default_color_btn->SetMinSize(gfx::Size(46, 22));
    default_color_btn->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    default_color_btn->SetBackground(views::CreateRoundedRectBackground(
        SkColorSetA(SK_ColorGRAY, 48), 11));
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
      btn->SetMinSize(gfx::Size(20, 20));
      btn->SetAccessibleName(u"Theme color " +
                             base::NumberToString16(i + 1));
      btn->SetBackground(views::CreateRoundedRectBackground(color, 10));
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
      btn->SetMinSize(gfx::Size(0, 26));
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

    // Per-space Settings.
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
    zoom_minus->SetMinSize(gfx::Size(26, 22));
    zoom_label_ = zoom_row->AddChildView(std::make_unique<views::Label>(u"100%"));
    zoom_label_->SetProperty(views::kMarginsKey, gfx::Insets::VH(0, 4));
    auto* zoom_plus = zoom_row->AddChildView(std::make_unique<views::MdTextButton>(
        base::BindRepeating(&LumenSpaceEditorBubbleView::AdjustZoom,
                            base::Unretained(this), 0.5),
        u"+"));
    zoom_plus->SetMinSize(gfx::Size(26, 22));

    root->AddChildView(std::make_unique<views::Separator>());

    // Space Lock section (None / Touch ID / Custom Password).
    auto* lock_lbl = root->AddChildView(std::make_unique<views::Label>(
        u"Space Lock", views::style::CONTEXT_LABEL,
        views::style::STYLE_BODY_4_MEDIUM));
    lock_lbl->SetHorizontalAlignment(gfx::ALIGN_LEFT);

    auto* lock_row = root->AddChildView(std::make_unique<views::View>());
    auto* lock_layout =
        lock_row->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 6));
    auto add_lock_btn = [&](LumenSpaceLockMode mode,
                            const std::u16string& label) {
      auto* btn = lock_row->AddChildView(std::make_unique<views::MdTextButton>(
          base::BindRepeating(&LumenSpaceEditorBubbleView::SelectLockMode,
                              base::Unretained(this), mode),
          label));
      lock_layout->SetFlexForView(btn, 1);
      lock_buttons_.emplace_back(mode, btn);
    };
    add_lock_btn(LumenSpaceLockMode::kNone, u"None");
    add_lock_btn(LumenSpaceLockMode::kDeviceAuth, u"Device Lock");
    add_lock_btn(LumenSpaceLockMode::kCustomPassword, u"Password");

    password_field_ =
        root->AddChildView(std::make_unique<views::Textfield>());
    password_field_->SetTextInputType(ui::TEXT_INPUT_TYPE_PASSWORD);
    password_field_->SetPlaceholderText(
        !existing_password_hash_.empty()
            ? u"Leave blank to keep current password"
            : u"Enter space password");

    lock_error_label_ = root->AddChildView(std::make_unique<views::Label>(
        u"", views::style::CONTEXT_LABEL, views::style::STYLE_SECONDARY));
    lock_error_label_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    lock_error_label_->SetEnabledColor(ui::kColorAlertHighSeverity);
    lock_error_label_->SetVisible(false);

    root->AddChildView(std::make_unique<views::Separator>());

    // Action buttons.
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
      StyleLumenTextButton(delete_btn, 8.0f);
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
    StyleLumenButton(cancel_btn, /*primary=*/false, 8.0f);
    cancel_btn->SetProperty(views::kMarginsKey, gfx::Insets::TLBR(0, 0, 0, 6));

    auto* save_btn = footer->AddChildView(std::make_unique<views::MdTextButton>(
        base::BindRepeating(&LumenSpaceEditorBubbleView::OnSave,
                            base::Unretained(this)),
        editing_space_id_.has_value() ? u"Save" : u"Create"));
    StyleLumenButton(save_btn, /*primary=*/true, 8.0f);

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

  void SelectLockMode(LumenSpaceLockMode mode) {
    draft_lock_mode_ = mode;
    if (lock_error_label_) {
      lock_error_label_->SetVisible(false);
    }
    RefreshSelections();
    if (GetWidget()) {
      SizeToContents();
    }
    if (mode == LumenSpaceLockMode::kCustomPassword && password_field_) {
      password_field_->RequestFocus();
    }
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
            2, color.has_value() ? 10 : 11, SK_ColorWHITE));
      } else {
        btn->SetBorder(nullptr);
      }
    }
    for (const auto& [scheme, btn] : scheme_buttons_) {
      StyleLumenButton(btn, scheme == draft_theme_.color_scheme, 8.0f);
    }
    for (const auto& [mode, btn] : lock_buttons_) {
      StyleLumenButton(btn, mode == draft_lock_mode_, 8.0f);
    }
    if (password_field_) {
      password_field_->SetVisible(draft_lock_mode_ ==
                                  LumenSpaceLockMode::kCustomPassword);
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

    std::string lock_salt;
    std::string lock_hash;
    if (draft_lock_mode_ == LumenSpaceLockMode::kCustomPassword) {
      std::u16string entered(password_field_ ? password_field_->GetText() : u"");
      if (entered.empty()) {
        if (!existing_password_hash_.empty()) {
          lock_salt = existing_password_salt_;
          lock_hash = existing_password_hash_;
        } else {
          if (lock_error_label_) {
            lock_error_label_->SetText(u"Please enter a password.");
            lock_error_label_->SetVisible(true);
          }
          if (GetWidget()) {
            SizeToContents();
          }
          if (password_field_) {
            password_field_->RequestFocus();
          }
          return;
        }
      } else {
        lock_salt = GenerateSpacePasswordSalt();
        lock_hash = HashSpacePassword(lock_salt, entered);
      }
    }

    if (editing_space_id_.has_value()) {
      const std::string id = *editing_space_id_;
      coordinator_->service()->RenameSpace(id, name, selected_emoji_);
      coordinator_->service()->UpdateSpaceTheme(id, draft_theme_);
      coordinator_->service()->UpdateSpaceSettings(id, draft_settings_);
      coordinator_->service()->UpdateSpaceLock(id, draft_lock_mode_, lock_salt,
                                               lock_hash);
    } else {
      const LumenSpace* created =
          coordinator_->CreateAndSwitchToSpace(name, selected_emoji_);
      if (created) {
        coordinator_->UpdateActiveSpaceTheme(draft_theme_);
        coordinator_->UpdateActiveSpaceSettings(draft_settings_);
        coordinator_->service()->UpdateSpaceLock(created->id, draft_lock_mode_,
                                                 lock_salt, lock_hash);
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
  std::unique_ptr<ExpandOnHoverLock> expand_on_hover_lock_;
  std::optional<std::string> editing_space_id_;
  std::u16string initial_name_;
  std::u16string selected_emoji_ = u"🚀";
  LumenSpaceTheme draft_theme_;
  LumenSpaceSettings draft_settings_;
  LumenSpaceLockMode draft_lock_mode_ = LumenSpaceLockMode::kNone;
  std::string existing_password_salt_;
  std::string existing_password_hash_;

  raw_ptr<views::Textfield> name_field_ = nullptr;
  raw_ptr<views::Textfield> password_field_ = nullptr;
  raw_ptr<views::Label> lock_error_label_ = nullptr;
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
  std::vector<std::pair<LumenSpaceLockMode, raw_ptr<views::MdTextButton>>>
      lock_buttons_;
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
  widget->Activate();
  return widget;
}

}  // namespace lumen

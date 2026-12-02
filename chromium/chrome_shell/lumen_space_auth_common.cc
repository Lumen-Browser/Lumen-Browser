// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/kestrel_shell/lumen_space_auth.h"

#include <array>
#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/rand_util.h"
#include "base/scoped_observation.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/kestrel_shell/lumen_dialog_style.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "crypto/hash.h"
#include "ui/base/ime/text_input_type.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/md_text_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/fill_layout.h"
#include "ui/views/view.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/view_observer.h"

namespace lumen {

namespace {

constexpr int kLockScreenViewId = 0x4C554D4C;  // 'LUML'

class SpaceLockScreenView : public views::View,
                            public views::TextfieldController,
                            public views::ViewObserver {
  METADATA_HEADER(SpaceLockScreenView, views::View)

 public:
  SpaceLockScreenView(const LumenSpace& space,
                      base::OnceCallback<void(bool)> callback)
      : space_(space), callback_(std::move(callback)) {
    SetID(kLockScreenViewId);
    SetProperty(views::kViewIgnoredByLayoutKey, true);
    SetPaintToLayer();

    auto* outer_layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(24)));
    outer_layout->set_main_axis_alignment(
        views::BoxLayout::MainAxisAlignment::kCenter);
    outer_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);

    card_ = AddChildView(std::make_unique<views::View>());
    StyleLumenCard(card_, 16);
    auto* card_layout =
        card_->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kVertical, gfx::Insets(24), 12));
    card_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);

    const std::u16string title_text =
        space_.emoji.empty()
            ? space_.name + u" is Locked"
            : space_.emoji + u"  " + space_.name + u" is Locked";
    title_lbl_ = card_->AddChildView(std::make_unique<views::Label>(
        title_text, views::style::CONTEXT_DIALOG_TITLE,
        views::style::STYLE_HEADLINE_4));
    title_lbl_->SetHorizontalAlignment(gfx::ALIGN_CENTER);

    const bool is_device_auth =
        space_.lock_mode == LumenSpaceLockMode::kDeviceAuth;
    subtitle_lbl_ = card_->AddChildView(std::make_unique<views::Label>(
        is_device_auth ? u"Authenticate with Device Lock to open this space"
                       : u"Enter your password to open this space",
        views::style::CONTEXT_LABEL, views::style::STYLE_SECONDARY));
    subtitle_lbl_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    subtitle_lbl_->SetMultiLine(true);

    if (!is_device_auth) {
      password_field_ =
          card_->AddChildView(std::make_unique<views::Textfield>());
      password_field_->SetTextInputType(ui::TEXT_INPUT_TYPE_PASSWORD);
      password_field_->SetPlaceholderText(u"Enter password");
      password_field_->SetPreferredSize(gfx::Size(292, 38));
      password_field_->set_controller(this);
    }

    error_label_ = card_->AddChildView(std::make_unique<views::Label>(
        u"", views::style::CONTEXT_LABEL, views::style::STYLE_SECONDARY));
    error_label_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    error_label_->SetEnabledColor(ui::kColorAlertHighSeverity);
    error_label_->SetVisible(false);

    unlock_btn_ = card_->AddChildView(std::make_unique<views::MdTextButton>(
        base::BindRepeating(&SpaceLockScreenView::OnUnlockClicked,
                            base::Unretained(this)),
        is_device_auth ? u"Unlock with Device Lock" : u"Unlock Space"));
    unlock_btn_->SetPreferredSize(gfx::Size(292, 38));
    StyleLumenButton(unlock_btn_, /*primary=*/true, 10.0f);

    UpdateCardPreferredSize();
  }

  ~SpaceLockScreenView() override {
    if (callback_) {
      std::move(callback_).Run(false);
    }
  }

  void AddedToWidget() override {
    views::View::AddedToWidget();
    if (parent()) {
      parent_observation_.Observe(parent());
      SetBoundsRect(parent()->GetLocalBounds());
    }
    if (password_field_) {
      password_field_->RequestFocus();
    } else if (space_.lock_mode == LumenSpaceLockMode::kDeviceAuth) {
      TriggerDeviceAuth();
    }
  }

  void OnViewBoundsChanged(views::View* observed_view) override {
    if (observed_view == parent()) {
      SetBoundsRect(observed_view->GetLocalBounds());
    }
  }

  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    const ui::ColorProvider* cp = GetColorProvider();
    const bool is_dark =
        cp && color_utils::IsDark(cp->GetColor(ui::kColorBubbleBackground));

    const SkColor page_bg =
        is_dark ? SkColorSetRGB(0x0d, 0x0e, 0x11) : SK_ColorWHITE;
    const SkColor card_bg = is_dark ? SkColorSetRGB(0x15, 0x17, 0x1c)
                                    : SkColorSetRGB(0xf4, 0xf5, 0xf7);
    const SkColor border_color = is_dark ? SkColorSetRGB(0x24, 0x26, 0x2d)
                                         : SkColorSetRGB(0xec, 0xee, 0xf2);
    const SkColor text_primary = is_dark ? SkColorSetRGB(0xf3, 0xf4, 0xf6)
                                         : SkColorSetRGB(0x11, 0x18, 0x27);
    const SkColor text_secondary = is_dark ? SkColorSetRGB(0x9c, 0xa3, 0xaf)
                                           : SkColorSetRGB(0x6b, 0x72, 0x80);
    const SkColor accent = is_dark ? SkColorSetRGB(0x5c, 0x7c, 0xfa)
                                   : SkColorSetRGB(0x3b, 0x5b, 0xdb);

    SetBackground(views::CreateSolidBackground(page_bg));
    if (card_) {
      card_->SetBackground(
          views::CreateRoundedRectBackground(card_bg, 16));
      card_->SetBorder(
          views::CreateRoundedRectBorder(1, 16, border_color));
    }
    if (title_lbl_) {
      title_lbl_->SetEnabledColor(text_primary);
    }
    if (subtitle_lbl_) {
      subtitle_lbl_->SetEnabledColor(text_secondary);
    }
    if (password_field_) {
      password_field_->SetBackgroundColor(page_bg);
      password_field_->SetTextColorId(ui::kColorLabelForeground);
      password_field_->SetBorder(views::CreatePaddedBorder(
          views::CreateRoundedRectBorder(1, 10, border_color),
          gfx::Insets::VH(4, 10)));
    }
    if (unlock_btn_) {
      unlock_btn_->SetStyle(ui::ButtonStyle::kDefault);
      unlock_btn_->SetCornerRadius(10.0f);
      unlock_btn_->SetBgColorOverride(SK_ColorTRANSPARENT);
      unlock_btn_->SetEnabledTextColors(accent);
      unlock_btn_->SetStrokeColorOverride(accent);
    }
  }

  // views::TextfieldController:
  bool HandleKeyEvent(views::Textfield* sender,
                      const ui::KeyEvent& key_event) override {
    if (sender == password_field_ &&
        key_event.type() == ui::EventType::kKeyPressed &&
        key_event.key_code() == ui::VKEY_RETURN) {
      OnUnlockClicked();
      return true;
    }
    return false;
  }

 private:
  void OnUnlockClicked() {
    if (space_.lock_mode == LumenSpaceLockMode::kDeviceAuth) {
      TriggerDeviceAuth();
      return;
    }
    if (VerifySpacePassword(space_, password_field_->GetText())) {
      CompleteUnlock(true);
      return;
    }
    error_label_->SetText(u"Incorrect password. Try again.");
    error_label_->SetVisible(true);
    password_field_->SelectAll(false);
    password_field_->RequestFocus();
    UpdateCardPreferredSize();
    InvalidateLayout();
  }

  void UpdateCardPreferredSize() {
    if (card_) {
      constexpr int kCardWidth = 340;
      card_->SetPreferredSize(
          gfx::Size(kCardWidth, card_->GetHeightForWidth(kCardWidth)));
    }
  }

  void TriggerDeviceAuth() {
    error_label_->SetVisible(false);
    AuthenticateSpaceWithDevice(
        space_.name, base::BindOnce(&SpaceLockScreenView::OnDeviceAuthResult,
                                    weak_factory_.GetWeakPtr()));
  }

  void OnDeviceAuthResult(bool success) {
    if (success) {
      CompleteUnlock(true);
    } else {
      error_label_->SetText(u"Authentication cancelled. Try again.");
      error_label_->SetVisible(true);
      UpdateCardPreferredSize();
      InvalidateLayout();
    }
  }

  void CompleteUnlock(bool success) {
    auto cb = std::move(callback_);
    if (parent()) {
      parent()->RemoveChildViewT(this);
    }
    if (cb) {
      std::move(cb).Run(success);
    }
  }

  LumenSpace space_;
  base::OnceCallback<void(bool)> callback_;
  raw_ptr<views::View> card_ = nullptr;
  raw_ptr<views::Label> title_lbl_ = nullptr;
  raw_ptr<views::Label> subtitle_lbl_ = nullptr;
  raw_ptr<views::Textfield> password_field_ = nullptr;
  raw_ptr<views::Label> error_label_ = nullptr;
  raw_ptr<views::MdTextButton> unlock_btn_ = nullptr;
  base::ScopedObservation<views::View, views::ViewObserver> parent_observation_{
      this};
  base::WeakPtrFactory<SpaceLockScreenView> weak_factory_{this};
};

BEGIN_METADATA(SpaceLockScreenView)
END_METADATA

}  // namespace

std::string GenerateSpacePasswordSalt() {
  std::array<uint8_t, 16> bytes{};
  base::RandBytes(bytes);
  return base::HexEncode(bytes);
}

std::string HashSpacePassword(const std::string& salt,
                              std::u16string_view password) {
  const std::string payload = salt + ":" + base::UTF16ToUTF8(password);
  const auto digest = crypto::hash::Sha256(payload);
  return base::HexEncode(digest);
}

bool VerifySpacePassword(const LumenSpace& space,
                         std::u16string_view password) {
  if (space.password_hash.empty()) {
    return false;
  }
  const std::string candidate = HashSpacePassword(space.password_salt, password);
  if (candidate.size() != space.password_hash.size()) {
    return false;
  }
  uint8_t diff = 0;
  for (size_t i = 0; i < candidate.size(); ++i) {
    diff |= static_cast<uint8_t>(candidate[i]) ^
            static_cast<uint8_t>(space.password_hash[i]);
  }
  return diff == 0;
}

void DismissSpaceLockScreen(BrowserWindowInterface* browser) {
  BrowserView* browser_view =
      browser ? BrowserView::GetBrowserViewForBrowser(browser) : nullptr;
  if (!browser_view || !browser_view->contents_container()) {
    return;
  }
  views::View* container = browser_view->contents_container();
  if (views::View* existing = container->GetViewByID(kLockScreenViewId)) {
    container->RemoveChildViewT(existing);
  }
}

void ShowSpaceLockScreen(BrowserWindowInterface* browser,
                         const LumenSpace& space,
                         base::OnceCallback<void(bool)> callback) {
  BrowserView* browser_view =
      browser ? BrowserView::GetBrowserViewForBrowser(browser) : nullptr;
  if (!browser_view || !browser_view->contents_container()) {
    std::move(callback).Run(false);
    return;
  }
  DismissSpaceLockScreen(browser);
  views::View* container = browser_view->contents_container();
  auto lock_view =
      std::make_unique<SpaceLockScreenView>(space, std::move(callback));
  lock_view->SetBoundsRect(container->GetLocalBounds());
  container->AddChildView(std::move(lock_view));
}

}  // namespace lumen

// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/kestrel_shell/lumen_update_button.h"

#include <memory>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/kestrel_shell/lumen_dialog_style.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/tab_strip_region_view.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace lumen {

namespace {

class LumenUpdateBubbleDelegate : public views::BubbleDialogDelegate {
 public:
  LumenUpdateBubbleDelegate(views::View* anchor_view,
                            BrowserWindowInterface* browser,
                            const LumenUpdateInfo& info,
                            base::OnceClosure on_dismiss)
      : views::BubbleDialogDelegate(anchor_view,
                                    views::BubbleBorder::LEFT_BOTTOM),
        browser_(browser),
        info_(info),
        on_dismiss_(std::move(on_dismiss)) {
    SetButtons(0);
    SetShowCloseButton(true);
    SetTitle(u"Update Available");
    set_fixed_width(310);
    set_margins(gfx::Insets::TLBR(6, 14, 14, 14));

    if (browser_) {
      if (BrowserView* bv = BrowserView::GetBrowserViewForBrowser(browser_);
          bv && bv->tab_strip_view()) {
        expand_on_hover_lock_ = bv->tab_strip_view()->GetExpandOnHoverLock(
            bv->tab_strip_view()->Contains(anchor_view)
                ? ExpandOnHoverLockType::kKeepExpanded
                : ExpandOnHoverLockType::kKeepCurrentState);
      }
    }

    auto* root = SetContentsView(std::make_unique<views::View>());
    auto* layout = root->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(), 10));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);

    const std::u16string version_line =
        u"Lumen v" + base::UTF8ToUTF16(info_.current_version) + u" \u2192 v" +
        base::UTF8ToUTF16(info_.latest_version);
    auto* ver_lbl = root->AddChildView(std::make_unique<views::Label>(
        version_line, views::style::CONTEXT_LABEL,
        views::style::STYLE_PRIMARY));
    ver_lbl->SetHorizontalAlignment(gfx::ALIGN_LEFT);

    if (!info_.release_notes.empty()) {
      std::string notes = info_.release_notes;
      if (notes.size() > 280) {
        notes = notes.substr(0, 277) + "...";
      }
      auto* notes_card = root->AddChildView(std::make_unique<views::View>());
      StyleLumenCard(notes_card, 8);
      auto* card_layout =
          notes_card->SetLayoutManager(std::make_unique<views::BoxLayout>(
              views::BoxLayout::Orientation::kVertical, gfx::Insets(8), 4));
      card_layout->set_cross_axis_alignment(
          views::BoxLayout::CrossAxisAlignment::kStretch);
      auto* notes_lbl = notes_card->AddChildView(std::make_unique<views::Label>(
          base::UTF8ToUTF16(notes), views::style::CONTEXT_LABEL,
          views::style::STYLE_SECONDARY));
      notes_lbl->SetHorizontalAlignment(gfx::ALIGN_LEFT);
      notes_lbl->SetMultiLine(true);
    }

    auto* btn_row = root->AddChildView(std::make_unique<views::View>());
    auto* row_layout =
        btn_row->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 8));
    row_layout->set_main_axis_alignment(
        views::BoxLayout::MainAxisAlignment::kEnd);

    auto* later_btn =
        btn_row->AddChildView(std::make_unique<views::MdTextButton>(
            base::BindRepeating(&LumenUpdateBubbleDelegate::OnLaterClicked,
                                base::Unretained(this)),
            u"Later"));
    StyleLumenButton(later_btn, /*primary=*/false, 8.0f);

    if (!info_.release_url.empty()) {
      auto* notes_btn =
          btn_row->AddChildView(std::make_unique<views::MdTextButton>(
              base::BindRepeating(&LumenUpdateBubbleDelegate::OnNotesClicked,
                                  base::Unretained(this)),
              u"Notes"));
      StyleLumenButton(notes_btn, /*primary=*/false, 8.0f);
    }

    auto* download_btn =
        btn_row->AddChildView(std::make_unique<views::MdTextButton>(
            base::BindRepeating(&LumenUpdateBubbleDelegate::OnDownloadClicked,
                                base::Unretained(this)),
            info_.download_url.empty() ? u"View Release" : u"Download"));
    StyleLumenButton(download_btn, /*primary=*/true, 8.0f);
    row_layout->SetFlexForView(download_btn, 1);
  }

  ~LumenUpdateBubbleDelegate() override = default;

  void WindowClosing() override { expand_on_hover_lock_.reset(); }

 private:
  void OnDownloadClicked() {
    LumenUpdateService::GetInstance()->DownloadOrOpenUpdate(browser_);
    if (GetWidget() && !GetWidget()->IsClosed()) {
      GetWidget()->Close();
    }
  }

  void OnNotesClicked() {
    if (browser_ && !info_.release_url.empty()) {
      browser_->OpenGURL(GURL(info_.release_url),
                         WindowOpenDisposition::kNewForegroundTab);
    }
    if (GetWidget() && !GetWidget()->IsClosed()) {
      GetWidget()->Close();
    }
  }

  void OnLaterClicked() {
    if (on_dismiss_) {
      std::move(on_dismiss_).Run();
    }
    if (GetWidget() && !GetWidget()->IsClosed()) {
      GetWidget()->Close();
    }
  }

  raw_ptr<BrowserWindowInterface> browser_ = nullptr;
  LumenUpdateInfo info_;
  base::OnceClosure on_dismiss_;
  std::unique_ptr<ExpandOnHoverLock> expand_on_hover_lock_;
};

}  // namespace

LumenUpdateButton::LumenUpdateButton(BrowserWindowInterface* browser)
    : views::MdTextButton(base::BindRepeating(&LumenUpdateButton::OnPressed,
                                              base::Unretained(this)),
                          u""),
      browser_(browser) {
  SetVisible(false);
  SetMinSize(gfx::Size(0, 28));
  SetCustomPadding(gfx::Insets::VH(4, 10));

  LumenUpdateService* service = LumenUpdateService::GetInstance();
  service->EnsureStarted();
  update_observation_.Observe(service);
  current_info_ = service->info();
  UpdateAppearance();
}

LumenUpdateButton::~LumenUpdateButton() {
  if (bubble_widget_ && !bubble_widget_->IsClosed()) {
    bubble_widget_->CloseNow();
  }
}

void LumenUpdateButton::SetCollapsed(bool collapsed) {
  if (collapsed_ == collapsed) {
    return;
  }
  collapsed_ = collapsed;
  UpdateAppearance();
}

void LumenUpdateButton::OnThemeChanged() {
  views::MdTextButton::OnThemeChanged();
  UpdateAppearance();
}

void LumenUpdateButton::OnLumenUpdateStateChanged(const LumenUpdateInfo& info) {
  if (info.status == LumenUpdateStatus::kUpdateAvailable &&
      info.latest_version != current_info_.latest_version) {
    dismissed_ = false;
  }
  current_info_ = info;
  UpdateAppearance();
}

void LumenUpdateButton::UpdateAppearance() {
  const bool show =
      current_info_.status == LumenUpdateStatus::kUpdateAvailable && !dismissed_;
  SetVisible(show);
  if (!show) {
    return;
  }

  const ui::ColorProvider* cp = GetColorProvider();
  const bool is_dark =
      cp && color_utils::IsDark(cp->GetColor(ui::kColorBubbleBackground));
  const SkColor accent =
      is_dark ? SkColorSetRGB(0x5C, 0x7C, 0xFA) : SkColorSetRGB(0x3B, 0x5B, 0xDB);

  SetStyle(ui::ButtonStyle::kDefault);
  SetCornerRadius(8.0f);
  SetBgColorOverride(SK_ColorTRANSPARENT);
  SetStrokeColorOverride(accent);
  SetEnabledTextColors(accent);
  SetImageModel(views::Button::STATE_NORMAL,
                ui::ImageModel::FromVectorIcon(kDownloadIcon, accent, 15));

  const std::u16string ver = base::UTF8ToUTF16(current_info_.latest_version);
  if (collapsed_) {
    SetText(u"");
    SetCustomPadding(gfx::Insets::VH(4, 6));
  } else {
    SetText(u"Update v" + ver);
    SetCustomPadding(gfx::Insets::VH(4, 10));
  }
  SetTooltipText(u"Lumen v" + ver + u" is available");
  SetAccessibleName(u"Update Lumen to v" + ver);
}

void LumenUpdateButton::OnPressed() {
  if (bubble_widget_ && !bubble_widget_->IsClosed()) {
    bubble_widget_->Close();
    return;
  }
  auto delegate = std::make_unique<LumenUpdateBubbleDelegate>(
      this, browser_, current_info_,
      base::BindOnce(&LumenUpdateButton::OnDismissed,
                     weak_factory_.GetWeakPtr()));
  views::Widget* widget =
      views::BubbleDialogDelegate::CreateBubble(delegate.release()).release();
  bubble_widget_ = widget->GetWeakPtr();
  widget->Show();
}

void LumenUpdateButton::OnDismissed() {
  dismissed_ = true;
  UpdateAppearance();
}

BEGIN_METADATA(LumenUpdateButton)
END_METADATA

}  // namespace lumen

// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/kestrel_shell/lumen_pip_bubble.h"

#include <memory>
#include <string>
#include <vector>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "base/strings/string_util.h"
#include "chrome/browser/picture_in_picture/picture_in_picture_window_manager.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/kestrel_shell/lumen_dialog_style.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_user_gesture_details.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/tab_strip_region_view.h"
#include "content/public/browser/media_session.h"
#include "content/public/browser/web_contents.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/md_text_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/separator.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view.h"

namespace lumen {

namespace {

std::u16string TruncateTitle(const std::u16string& title, size_t max_len = 32) {
  if (title.empty()) {
    return u"Untitled tab";
  }
  if (title.size() <= max_len) {
    return title;
  }
  return title.substr(0, max_len - 1) + u"…";
}

class LumenPipBubbleDelegate
    : public views::BubbleDialogDelegate,
      public PictureInPictureWindowManager::Observer {
 public:
  LumenPipBubbleDelegate(views::View* anchor_view,
                         views::BubbleBorder::Arrow arrow,
                         BrowserWindowInterface* browser)
      : views::BubbleDialogDelegate(anchor_view, arrow), browser_(browser) {
    SetButtons(0);
    SetShowCloseButton(true);
    SetTitle(u"Picture-in-Picture");
    set_fixed_width(320);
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

    pip_observation_.Observe(PictureInPictureWindowManager::GetInstance());

    auto contents = std::make_unique<views::View>();
    auto* layout = contents->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(), 10));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);
    contents_ = SetContentsView(std::move(contents));

    RefreshContent();
  }

  ~LumenPipBubbleDelegate() override = default;

  void WindowClosing() override { expand_on_hover_lock_.reset(); }

  // PictureInPictureWindowManager::Observer:
  void OnEnterPictureInPicture() override { RefreshContent(); }
  void OnExitPictureInPicture() override { RefreshContent(); }

 private:
  void RefreshContent() {
    if (!contents_) {
      return;
    }
    contents_->RemoveAllChildViews();

    PictureInPictureWindowManager* pip_manager =
        PictureInPictureWindowManager::GetInstance();
    const bool is_pip_active = pip_manager->IsInPictureInPicture();

    if (is_pip_active) {
      content::WebContents* pip_wc = pip_manager->GetWebContents();
      auto* status = contents_->AddChildView(std::make_unique<views::Label>(
          u"Playing in Picture-in-Picture"));
      status->SetHorizontalAlignment(gfx::ALIGN_LEFT);
      status->SetFontList(
          status->font_list().DeriveWithWeight(gfx::Font::Weight::SEMIBOLD));

      if (pip_wc) {
        auto* source_label = contents_->AddChildView(
            std::make_unique<views::Label>(TruncateTitle(pip_wc->GetTitle(), 38)));
        source_label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
      }

      auto* btn_row = contents_->AddChildView(std::make_unique<views::View>());
      auto* row_layout =
          btn_row->SetLayoutManager(std::make_unique<views::BoxLayout>(
              views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 8));

      if (pip_wc && browser_ && browser_->GetTabStripModel()) {
        int idx =
            browser_->GetTabStripModel()->GetIndexOfWebContents(pip_wc);
        if (idx != TabStripModel::kNoTab) {
          auto* back_btn =
              btn_row->AddChildView(std::make_unique<views::MdTextButton>(
                  base::BindRepeating(&LumenPipBubbleDelegate::OnBackToTab,
                                      base::Unretained(this), idx),
                  u"Back to Tab"));
          StyleLumenButton(back_btn, /*primary=*/false, 8.0f);
          row_layout->SetFlexForView(back_btn, 1);
        }
      }

      auto* exit_btn =
          btn_row->AddChildView(std::make_unique<views::MdTextButton>(
              base::BindRepeating(&LumenPipBubbleDelegate::OnExitPip,
                                  base::Unretained(this)),
              u"Exit PiP"));
      StyleLumenButton(exit_btn, /*primary=*/true, 8.0f);
      row_layout->SetFlexForView(exit_btn, 1);

      contents_->AddChildView(std::make_unique<views::Separator>());
    }

    // List tabs with controllable or audible media.
    std::vector<std::pair<int, content::WebContents*>> media_tabs;
    if (browser_ && browser_->GetTabStripModel()) {
      TabStripModel* model = browser_->GetTabStripModel();
      content::WebContents* pip_wc =
          is_pip_active ? pip_manager->GetWebContents() : nullptr;
      for (int i = 0; i < model->count(); ++i) {
        content::WebContents* wc = model->GetWebContentsAt(i);
        if (!wc || wc == pip_wc) {
          continue;
        }
        const bool has_media =
            wc->GetCurrentlyPlayingVideoCount() > 0 ||
            wc->IsCurrentlyAudible();
        if (has_media) {
          media_tabs.emplace_back(i, wc);
        }
      }
    }

    if (media_tabs.empty()) {
      if (!is_pip_active) {
        auto* empty_label = contents_->AddChildView(std::make_unique<views::Label>(
            u"No active video or media found. Play a video in any tab to pop "
            u"it out into Picture-in-Picture."));
        empty_label->SetMultiLine(true);
        empty_label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
      }
    } else {
      auto* section_label = contents_->AddChildView(
          std::make_unique<views::Label>(u"Available Media Tabs"));
      section_label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
      section_label->SetFontList(
          section_label->font_list().DeriveWithWeight(
              gfx::Font::Weight::SEMIBOLD));

      for (const auto& [index, wc] : media_tabs) {
        auto* row = contents_->AddChildView(std::make_unique<views::View>());
        auto* row_layout =
            row->SetLayoutManager(std::make_unique<views::BoxLayout>(
                views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 8));
        row_layout->set_cross_axis_alignment(
            views::BoxLayout::CrossAxisAlignment::kCenter);

        auto* title = row->AddChildView(
            std::make_unique<views::Label>(TruncateTitle(wc->GetTitle(), 26)));
        title->SetHorizontalAlignment(gfx::ALIGN_LEFT);
        row_layout->SetFlexForView(title, 1);

        auto* pop_btn = row->AddChildView(std::make_unique<views::MdTextButton>(
            base::BindRepeating(&LumenPipBubbleDelegate::OnEnterPipForTab,
                                base::Unretained(this), index),
            u"Pop Out"));
        StyleLumenButton(pop_btn, /*primary=*/true, 8.0f);
      }
    }

    if (GetWidget()) {
      SizeToContents();
    }
  }

  void OnEnterPipForTab(int tab_index) {
    if (!browser_ || !browser_->GetTabStripModel()) {
      return;
    }
    TabStripModel* model = browser_->GetTabStripModel();
    if (!model->ContainsIndex(tab_index)) {
      return;
    }
    content::WebContents* wc = model->GetWebContentsAt(tab_index);
    if (!wc) {
      return;
    }
    if (content::MediaSession* session =
            content::MediaSession::GetIfExists(wc)) {
      session->EnterPictureInPicture();
    }
    if (GetWidget()) {
      GetWidget()->CloseWithReason(views::Widget::ClosedReason::kAcceptButtonClicked);
    }
  }

  void OnBackToTab(int tab_index) {
    if (browser_ && browser_->GetTabStripModel() &&
        browser_->GetTabStripModel()->ContainsIndex(tab_index)) {
      browser_->GetTabStripModel()->ActivateTabAt(
          tab_index,
          TabStripUserGestureDetails(
              TabStripUserGestureDetails::GestureType::kOther));
    }
    PictureInPictureWindowManager::GetInstance()->ExitPictureInPicture();
    if (GetWidget()) {
      GetWidget()->CloseWithReason(views::Widget::ClosedReason::kAcceptButtonClicked);
    }
  }

  void OnExitPip() {
    PictureInPictureWindowManager::GetInstance()->ExitPictureInPicture();
  }

  raw_ptr<BrowserWindowInterface> browser_ = nullptr;
  raw_ptr<views::View> contents_ = nullptr;
  std::unique_ptr<ExpandOnHoverLock> expand_on_hover_lock_;
  base::ScopedObservation<PictureInPictureWindowManager,
                          PictureInPictureWindowManager::Observer>
      pip_observation_{this};
};

}  // namespace

// static
void LumenPipBubble::ToggleOrShow(BrowserWindowInterface* browser,
                                  views::View* anchor_view,
                                  views::BubbleBorder::Arrow arrow) {
  if (!browser) {
    return;
  }
  PictureInPictureWindowManager* pip_manager =
      PictureInPictureWindowManager::GetInstance();
  if (pip_manager->IsInPictureInPicture()) {
    pip_manager->ExitPictureInPicture();
    return;
  }

  if (TabStripModel* model = browser->GetTabStripModel()) {
    // 1. Prefer the active tab if it has playing video or audible media.
    if (content::WebContents* active_wc = model->GetActiveWebContents()) {
      content::MediaSession* session =
          content::MediaSession::GetIfExists(active_wc);
      if (session && (active_wc->GetCurrentlyPlayingVideoCount() > 0 ||
                      active_wc->IsCurrentlyAudible())) {
        session->EnterPictureInPicture();
        return;
      }
    }

    // 2. Otherwise check any background tab with playing video or audio.
    for (int i = 0; i < model->count(); ++i) {
      content::WebContents* wc = model->GetWebContentsAt(i);
      if (!wc) {
        continue;
      }
      content::MediaSession* session = content::MediaSession::GetIfExists(wc);
      if (session &&
          (wc->GetCurrentlyPlayingVideoCount() > 0 || wc->IsCurrentlyAudible())) {
        session->EnterPictureInPicture();
        return;
      }
    }
  }

  // 3. Fallback: no active media found, show status bubble.
  Show(browser, anchor_view, arrow);
}

// static
void LumenPipBubble::Show(BrowserWindowInterface* browser,
                          views::View* anchor_view,
                          views::BubbleBorder::Arrow arrow) {
  if (!browser || !anchor_view) {
    return;
  }
  auto delegate =
      std::make_unique<LumenPipBubbleDelegate>(anchor_view, arrow, browser);
  views::Widget* widget =
      views::BubbleDialogDelegate::CreateBubble(delegate.release()).release();
  widget->Show();
}

}  // namespace lumen

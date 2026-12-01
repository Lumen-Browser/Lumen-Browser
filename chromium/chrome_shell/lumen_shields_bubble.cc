// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/kestrel_shell/lumen_shields_bubble.h"

#include <memory>
#include <string>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/kestrel_shell/lumen_adblock_engine.h"
#include "chrome/browser/ui/kestrel_shell/lumen_adblock_service.h"
#include "chrome/browser/ui/kestrel_shell/lumen_adblock_tab_helper.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/tab_strip_region_view.h"
#include "components/blocked_content/popup_blocker_tab_helper.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "ui/color/color_id.h"
#include "ui/views/background.h"
#include "ui/views/controls/button/md_text_button.h"
#include "ui/views/controls/button/toggle_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/separator.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/flex_layout_view.h"
#include "ui/views/view.h"
#include "url/gurl.h"

namespace lumen {

namespace {

class LumenShieldsBubbleDelegate : public views::BubbleDialogDelegate,
                                   public LumenAdblockTabHelper::Observer {
 public:
  LumenShieldsBubbleDelegate(views::View* anchor_view,
                             views::BubbleBorder::Arrow arrow,
                             BrowserWindowInterface* browser)
      : views::BubbleDialogDelegate(anchor_view, arrow), browser_(browser) {
    SetButtons(0);
    SetShowCloseButton(true);
    SetTitle(u"Lumen Shields");
    set_fixed_width(340);
    set_margins(gfx::Insets::TLBR(8, 16, 16, 16));

    if (browser_) {
      if (BrowserView* bv = BrowserView::GetBrowserViewForBrowser(browser_);
          bv && bv->tab_strip_view()) {
        expand_on_hover_lock_ = bv->tab_strip_view()->GetExpandOnHoverLock(
            ExpandOnHoverLockType::kKeepCurrentState);
      }
    }

    content::WebContents* wc =
        browser_ ? browser_->GetTabStripModel()->GetActiveWebContents()
                 : nullptr;
    if (wc) {
      page_url_ = wc->GetLastCommittedURL();
      tab_helper_ = LumenAdblockTabHelper::FromWebContents(wc);
      if (tab_helper_) {
        tab_helper_->AddObserver(this);
      }
    }

    auto contents = std::make_unique<views::View>();
    auto* root_layout =
        contents->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kVertical, gfx::Insets(), 10));
    root_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);

    // Card 1: Site host + Shields UP/DOWN toggle.
    auto* site_card = contents->AddChildView(std::make_unique<views::View>());
    auto* site_layout =
        site_card->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal,
            gfx::Insets::VH(10, 12), 10));
    site_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    site_card->SetBackground(views::CreateRoundedRectBackground(
        ui::kColorBubbleFooterBackground, 10));

    auto* site_text = site_card->AddChildView(std::make_unique<views::View>());
    site_text->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(), 2));
    site_layout->SetFlexForView(site_text, 1);

    std::u16string host_text =
        page_url_.is_valid() && !page_url_.host().empty()
            ? base::UTF8ToUTF16(page_url_.host())
            : u"Current Page";
    auto* host_label = site_text->AddChildView(std::make_unique<views::Label>(
        host_text, views::style::CONTEXT_DIALOG_TITLE,
        views::style::STYLE_PRIMARY));
    host_label->SetHorizontalAlignment(gfx::ALIGN_LEFT);

    site_status_label_ =
        site_text->AddChildView(std::make_unique<views::Label>(
            u"Shields are UP", views::style::CONTEXT_LABEL,
            views::style::STYLE_SECONDARY));
    site_status_label_->SetHorizontalAlignment(gfx::ALIGN_LEFT);

    site_toggle_ = site_card->AddChildView(std::make_unique<views::ToggleButton>(
        base::BindRepeating(&LumenShieldsBubbleDelegate::OnShieldsToggled,
                            base::Unretained(this))));
    site_toggle_->SetAccessibleName(u"Enable Lumen Shields for this site");

    // Card 2: Ads / Trackers / Popups blocked counters.
    auto* stats_card = contents->AddChildView(std::make_unique<views::View>());
    auto* stats_card_layout =
        stats_card->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kVertical, gfx::Insets::VH(10, 12),
            6));
    stats_card_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);
    stats_card->SetBackground(views::CreateRoundedRectBackground(
        ui::kColorBubbleFooterBackground, 10));

    auto* stats_row = stats_card->AddChildView(std::make_unique<views::View>());
    auto* stats_row_layout =
        stats_row->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 8));

    auto add_stat_col = [&](const std::u16string& caption) -> views::Label* {
      auto* col = stats_row->AddChildView(std::make_unique<views::View>());
      auto* col_layout = col->SetLayoutManager(std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kVertical, gfx::Insets(), 2));
      col_layout->set_cross_axis_alignment(
          views::BoxLayout::CrossAxisAlignment::kCenter);
      stats_row_layout->SetFlexForView(col, 1);

      auto* num = col->AddChildView(std::make_unique<views::Label>(
          u"0", views::style::CONTEXT_DIALOG_TITLE,
          views::style::STYLE_PRIMARY));
      num->SetHorizontalAlignment(gfx::ALIGN_CENTER);

      auto* cap = col->AddChildView(std::make_unique<views::Label>(
          caption, views::style::CONTEXT_LABEL,
          views::style::STYLE_SECONDARY));
      cap->SetHorizontalAlignment(gfx::ALIGN_CENTER);
      return num;
    };

    ads_count_label_ = add_stat_col(u"Ads");
    trackers_count_label_ = add_stat_col(u"Trackers");
    popups_count_label_ = add_stat_col(u"Popups");

    params_label_ = stats_card->AddChildView(std::make_unique<views::Label>(
        u"", views::style::CONTEXT_LABEL, views::style::STYLE_SECONDARY));
    params_label_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    params_label_->SetVisible(false);

    contents->AddChildView(std::make_unique<views::Separator>());

    // Section: Protection Level (No Restriction / Moderate / Strict).
    auto* level_header = contents->AddChildView(std::make_unique<views::Label>(
        u"Blocking Level", views::style::CONTEXT_LABEL,
        views::style::STYLE_BODY_4_MEDIUM));
    level_header->SetHorizontalAlignment(gfx::ALIGN_LEFT);

    auto* level_row = contents->AddChildView(std::make_unique<views::View>());
    auto* level_layout =
        level_row->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 6));

    btn_off_ = level_row->AddChildView(std::make_unique<views::MdTextButton>(
        base::BindRepeating(&LumenShieldsBubbleDelegate::OnLevelSelected,
                            base::Unretained(this),
                            AdblockLevel::kNoRestriction),
        u"Off"));
    btn_moderate_ =
        level_row->AddChildView(std::make_unique<views::MdTextButton>(
            base::BindRepeating(&LumenShieldsBubbleDelegate::OnLevelSelected,
                                base::Unretained(this),
                                AdblockLevel::kModerate),
            u"Moderate"));
    btn_strict_ = level_row->AddChildView(std::make_unique<views::MdTextButton>(
        base::BindRepeating(&LumenShieldsBubbleDelegate::OnLevelSelected,
                            base::Unretained(this), AdblockLevel::kStrict),
        u"Strict"));
    level_layout->SetFlexForView(btn_off_, 1);
    level_layout->SetFlexForView(btn_moderate_, 1);
    level_layout->SetFlexForView(btn_strict_, 1);

    level_desc_label_ = contents->AddChildView(std::make_unique<views::Label>(
        u"", views::style::CONTEXT_LABEL, views::style::STYLE_SECONDARY));
    level_desc_label_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    level_desc_label_->SetMultiLine(true);

    contents->AddChildView(std::make_unique<views::Separator>());

    // Section: Blocked items list.
    auto* blocked_header =
        contents->AddChildView(std::make_unique<views::Label>(
            u"Blocked on this page", views::style::CONTEXT_LABEL,
            views::style::STYLE_BODY_4_MEDIUM));
    blocked_header->SetHorizontalAlignment(gfx::ALIGN_LEFT);

    auto scroll = std::make_unique<views::ScrollView>();
    scroll->ClipHeightTo(0, 120);
    scroll->SetDrawOverflowIndicator(false);
    auto domains_container = std::make_unique<views::View>();
    domains_container->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(), 4));
    domains_list_ = scroll->SetContents(std::move(domains_container));
    contents->AddChildView(std::move(scroll));

    SetContentsView(std::move(contents));
    RefreshContent();
  }

  ~LumenShieldsBubbleDelegate() override {
    if (tab_helper_) {
      tab_helper_->RemoveObserver(this);
    }
  }

  // LumenAdblockTabHelper::Observer:
  void OnAdblockStatsChanged() override { RefreshContent(); }

  void WindowClosing() override { expand_on_hover_lock_.reset(); }

 private:
  void OnShieldsToggled() {
    if (!browser_ || !page_url_.is_valid()) {
      return;
    }
    if (auto* service =
            LumenAdblockService::GetForProfile(browser_->GetProfile())) {
      service->SetSiteEnabled(page_url_, site_toggle_->GetIsOn());
    }
    if (content::WebContents* wc =
            browser_->GetTabStripModel()->GetActiveWebContents()) {
      wc->GetController().Reload(content::ReloadType::NORMAL, false);
    }
    RefreshContent();
  }

  void OnLevelSelected(AdblockLevel level) {
    if (!browser_) {
      return;
    }
    if (auto* service =
            LumenAdblockService::GetForProfile(browser_->GetProfile())) {
      service->SetLevel(level);
    }
    if (content::WebContents* wc =
            browser_->GetTabStripModel()->GetActiveWebContents()) {
      wc->GetController().Reload(content::ReloadType::NORMAL, false);
    }
    RefreshContent();
  }

  void RefreshContent() {
    if (!browser_) {
      return;
    }
    auto* service = LumenAdblockService::GetForProfile(browser_->GetProfile());
    if (!service) {
      return;
    }

    const bool site_enabled = service->IsSiteEnabled(page_url_);
    site_toggle_->SetIsOn(site_enabled);
    site_status_label_->SetText(site_enabled ? u"Shields are UP"
                                             : u"Shields are DOWN for this site");

    btn_off_->SetEnabled(site_enabled);
    btn_moderate_->SetEnabled(site_enabled);
    btn_strict_->SetEnabled(site_enabled);

    const AdblockLevel level = service->GetLevel();
    btn_off_->SetStyle(level == AdblockLevel::kNoRestriction
                           ? ui::ButtonStyle::kProminent
                           : ui::ButtonStyle::kTonal);
    btn_moderate_->SetStyle(level == AdblockLevel::kModerate
                                ? ui::ButtonStyle::kProminent
                                : ui::ButtonStyle::kTonal);
    btn_strict_->SetStyle(level == AdblockLevel::kStrict
                              ? ui::ButtonStyle::kProminent
                              : ui::ButtonStyle::kTonal);

    if (!site_enabled) {
      level_desc_label_->SetText(
          u"Turn on Shields for this site to change blocking level.");
    } else {
      switch (level) {
        case AdblockLevel::kNoRestriction:
          level_desc_label_->SetText(
              u"No Restriction: All ads, trackers, and scripts allowed.");
          break;
        case AdblockLevel::kModerate:
          level_desc_label_->SetText(
              u"Moderate: Blocks ads, trackers & strips tracking parameters.");
          break;
        case AdblockLevel::kStrict:
          level_desc_label_->SetText(
              u"Strict: Aggressive blocking, cookie banners & Sec-GPC enabled.");
          break;
      }
    }

    int ads = tab_helper_ ? tab_helper_->ads_blocked() : 0;
    int trackers = tab_helper_ ? tab_helper_->trackers_blocked() : 0;
    int params = tab_helper_ ? tab_helper_->params_stripped() : 0;
    size_t popups = 0;
    if (content::WebContents* wc =
            browser_->GetTabStripModel()->GetActiveWebContents()) {
      if (auto* popup_helper =
              blocked_content::PopupBlockerTabHelper::FromWebContents(wc)) {
        popups = popup_helper->GetBlockedPopupsCount();
      }
    }

    ads_count_label_->SetText(base::NumberToString16(ads));
    trackers_count_label_->SetText(base::NumberToString16(trackers));
    popups_count_label_->SetText(base::NumberToString16(popups));

    if (params > 0) {
      params_label_->SetText(base::NumberToString16(params) +
                             u" tracking params stripped");
      params_label_->SetVisible(true);
    } else {
      params_label_->SetVisible(false);
    }

    domains_list_->RemoveAllChildViews();
    if (!tab_helper_ || tab_helper_->blocked_domains().empty()) {
      auto* empty = domains_list_->AddChildView(std::make_unique<views::Label>(
          u"No blocked requests on this page", views::style::CONTEXT_LABEL,
          views::style::STYLE_SECONDARY));
      empty->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    } else {
      for (const auto& entry : tab_helper_->blocked_domains()) {
        auto* row = domains_list_->AddChildView(
            std::make_unique<views::FlexLayoutView>());
        row->SetOrientation(views::LayoutOrientation::kHorizontal);
        row->SetCrossAxisAlignment(views::LayoutAlignment::kCenter);

        const std::u16string tag =
            entry.category == AdblockCategory::kTracker
                ? u"Tracker"
                : (entry.category == AdblockCategory::kAnnoyance ? u"Annoyance"
                                                                 : u"Ad");
        auto* domain_lbl = row->AddChildView(std::make_unique<views::Label>(
            base::UTF8ToUTF16(entry.domain), views::style::CONTEXT_LABEL,
            views::style::STYLE_PRIMARY));
        domain_lbl->SetHorizontalAlignment(gfx::ALIGN_LEFT);
        domain_lbl->SetProperty(
            views::kFlexBehaviorKey,
            views::FlexSpecification(views::MinimumFlexSizeRule::kScaleToZero,
                                     views::MaximumFlexSizeRule::kUnbounded));

        auto* tag_lbl = row->AddChildView(std::make_unique<views::Label>(
            tag, views::style::CONTEXT_LABEL, views::style::STYLE_SECONDARY));
        tag_lbl->SetHorizontalAlignment(gfx::ALIGN_RIGHT);
      }
    }

    if (GetWidget()) {
      SizeToContents();
    }
  }

  raw_ptr<BrowserWindowInterface> browser_ = nullptr;
  std::unique_ptr<ExpandOnHoverLock> expand_on_hover_lock_;
  raw_ptr<LumenAdblockTabHelper> tab_helper_ = nullptr;
  GURL page_url_;

  raw_ptr<views::Label> site_status_label_ = nullptr;
  raw_ptr<views::ToggleButton> site_toggle_ = nullptr;
  raw_ptr<views::Label> ads_count_label_ = nullptr;
  raw_ptr<views::Label> trackers_count_label_ = nullptr;
  raw_ptr<views::Label> popups_count_label_ = nullptr;
  raw_ptr<views::Label> params_label_ = nullptr;
  raw_ptr<views::MdTextButton> btn_off_ = nullptr;
  raw_ptr<views::MdTextButton> btn_moderate_ = nullptr;
  raw_ptr<views::MdTextButton> btn_strict_ = nullptr;
  raw_ptr<views::Label> level_desc_label_ = nullptr;
  raw_ptr<views::View> domains_list_ = nullptr;
};

}  // namespace

// static
void LumenShieldsBubbleView::Show(BrowserWindowInterface* browser,
                                  views::View* anchor,
                                  views::BubbleBorder::Arrow arrow) {
  if (!browser || !anchor) {
    return;
  }
  auto delegate =
      std::make_unique<LumenShieldsBubbleDelegate>(anchor, arrow, browser);
  views::Widget* widget =
      views::BubbleDialogDelegate::CreateBubble(delegate.release()).release();
  widget->Show();
}

}  // namespace lumen

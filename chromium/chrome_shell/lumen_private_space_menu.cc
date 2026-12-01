// Copyright 2026 Lumen Browser Authors.

#include "chrome/browser/ui/kestrel_shell/lumen_private_space_menu.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/kestrel_shell/lumen_private_space_service.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/tab_strip_region_view.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/ui_base_types.h"
#include "ui/base/window_open_disposition.h"
#include "ui/color/color_id.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/text_constants.h"
#include "ui/views/background.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/md_text_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/separator.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/flex_layout_view.h"
#include "ui/views/style/typography.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace lumen {

namespace {

std::u16string FormatBytes(int64_t bytes) {
  if (bytes <= 0) {
    return u"0 KB";
  }
  if (bytes < 1024 * 1024) {
    return base::UTF8ToUTF16(
        base::StringPrintf("%lld KB", static_cast<long long>(bytes / 1024)));
  }
  return base::UTF8ToUTF16(base::StringPrintf(
      "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0)));
}

class PrivateSpaceBubbleView : public views::BubbleDialogDelegate {
 public:
  PrivateSpaceBubbleView(views::View* anchor_view,
                         views::BubbleBorder::Arrow arrow,
                         BrowserWindowInterface* browser,
                         base::OnceClosure on_destroyed)
      : views::BubbleDialogDelegate(anchor_view, arrow),
        browser_(browser),
        on_destroyed_(std::move(on_destroyed)) {
    SetButtons(0);
    SetShowCloseButton(true);
    SetTitle(u"Private Space");
    set_fixed_width(370);
    set_margins(gfx::Insets::TLBR(8, 16, 16, 16));

    if (browser_) {
      if (BrowserView* bv = BrowserView::GetBrowserViewForBrowser(browser_);
          bv && bv->tab_strip_view()) {
        expand_on_hover_lock_ = bv->tab_strip_view()->GetExpandOnHoverLock(
            ExpandOnHoverLockType::kKeepCurrentState);
      }
    }

    auto contents = std::make_unique<views::View>();
    auto* layout = contents->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(), 10));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);

    storage_label_ = contents->AddChildView(std::make_unique<views::Label>(
        u"Isolated storage: calculating\u2026",
        views::style::CONTEXT_DIALOG_BODY_TEXT, views::style::STYLE_SECONDARY));
    storage_label_->SetHorizontalAlignment(gfx::ALIGN_LEFT);

    current_site_container_ =
        contents->AddChildView(std::make_unique<views::View>());
    current_site_container_->SetLayoutManager(
        std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal,
            gfx::Insets::VH(10, 12), 10));
    current_site_container_->SetBackground(views::CreateRoundedRectBackground(
        ui::kColorBubbleFooterBackground, 10));

    contents->AddChildView(std::make_unique<views::Separator>());

    auto* saved_header =
        contents->AddChildView(std::make_unique<views::Label>(
            u"Saved sites", views::style::CONTEXT_LABEL,
            views::style::STYLE_BODY_4_MEDIUM));
    saved_header->SetHorizontalAlignment(gfx::ALIGN_LEFT);

    auto scroll = std::make_unique<views::ScrollView>();
    scroll->ClipHeightTo(0, 220);
    scroll->SetDrawOverflowIndicator(false);
    auto sites_container = std::make_unique<views::View>();
    sites_container->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(), 6));
    sites_list_ = scroll->SetContents(std::move(sites_container));
    contents->AddChildView(std::move(scroll));

    contents->AddChildView(std::make_unique<views::Separator>());

    auto* footer =
        contents->AddChildView(std::make_unique<views::FlexLayoutView>());
    footer->SetOrientation(views::LayoutOrientation::kHorizontal);
    footer->SetMainAxisAlignment(views::LayoutAlignment::kEnd);
    footer->SetDefault(views::kMarginsKey, gfx::Insets::VH(0, 4));

    auto preload_all = std::make_unique<views::MdTextButton>(
        base::BindRepeating(&PrivateSpaceBubbleView::OnPreloadAll,
                            base::Unretained(this)),
        u"Preload All");
    preload_all->SetStyle(ui::ButtonStyle::kDefault);
    footer->AddChildView(std::move(preload_all));

    auto clear_cache = std::make_unique<views::MdTextButton>(
        base::BindRepeating(&PrivateSpaceBubbleView::OnClearCache,
                            base::Unretained(this)),
        u"Clear Cache");
    clear_cache->SetStyle(ui::ButtonStyle::kDefault);
    footer->AddChildView(std::move(clear_cache));

    auto open_page = std::make_unique<views::MdTextButton>(
        base::BindRepeating(&PrivateSpaceBubbleView::OnOpenManagePage,
                            base::Unretained(this)),
        u"Manage");
    open_page->SetStyle(ui::ButtonStyle::kProminent);
    footer->AddChildView(std::move(open_page));

    SetContentsView(std::move(contents));
    RebuildContents();
    RefreshStorageUsage();
  }

  ~PrivateSpaceBubbleView() override {
    if (on_destroyed_) {
      std::move(on_destroyed_).Run();
    }
  }

  void WindowClosing() override { expand_on_hover_lock_.reset(); }

 private:
  void RefreshStorageUsage() {
    if (!browser_ || !browser_->GetProfile()) {
      return;
    }
    LumenPrivateSpaceService::GetStorageUsageBytes(
        browser_->GetProfile(),
        base::BindOnce(&PrivateSpaceBubbleView::OnStorageUsage,
                       weak_factory_.GetWeakPtr()));
  }

  void OnStorageUsage(int64_t bytes) {
    if (storage_label_) {
      storage_label_->SetText(u"Isolated storage: " + FormatBytes(bytes) +
                              u" (separate from regular browsing)");
    }
  }

  void RebuildContents() {
    if (!browser_ || !browser_->GetProfile()) {
      return;
    }
    Profile* profile = browser_->GetProfile();
    std::vector<PrivateSpaceSite> sites =
        LumenPrivateSpaceService::GetSites(profile);

    // Rebuild Current Site section.
    current_site_container_->RemoveAllChildViews();
    content::WebContents* active_wc =
        browser_->GetTabStripModel()
            ? browser_->GetTabStripModel()->GetActiveWebContents()
            : nullptr;
    GURL active_url =
        active_wc ? active_wc->GetLastCommittedURL() : GURL();
    bool is_http = active_url.is_valid() && active_url.SchemeIsHTTPOrHTTPS();
    bool already_added =
        is_http &&
        std::any_of(sites.begin(), sites.end(),
                    [&](const PrivateSpaceSite& s) {
                      return GURL(s.url) == active_url;
                    });

    auto* info_col =
        current_site_container_->AddChildView(std::make_unique<views::View>());
    auto* info_layout =
        info_col->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kVertical, gfx::Insets(), 2));
    info_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);
    static_cast<views::BoxLayout*>(current_site_container_->GetLayoutManager())
        ->SetFlexForView(info_col, 1);

    std::u16string cur_title =
        is_http ? active_wc->GetTitle() : u"No web page active";
    if (cur_title.empty()) {
      cur_title = base::UTF8ToUTF16(active_url.host());
    }
    auto* title_lbl = info_col->AddChildView(std::make_unique<views::Label>(
        cur_title, views::style::CONTEXT_LABEL,
        views::style::STYLE_BODY_4_MEDIUM));
    title_lbl->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    title_lbl->SetElideBehavior(gfx::ELIDE_TAIL);

    auto* url_lbl = info_col->AddChildView(std::make_unique<views::Label>(
        is_http ? base::UTF8ToUTF16(active_url.spec())
                : u"Open an HTTP/HTTPS page to add it",
        views::style::CONTEXT_LABEL, views::style::STYLE_SECONDARY));
    url_lbl->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    url_lbl->SetElideBehavior(gfx::ELIDE_TAIL);

    auto add_btn = std::make_unique<views::MdTextButton>(
        base::BindRepeating(&PrivateSpaceBubbleView::OnAddCurrentSite,
                            base::Unretained(this)),
        already_added ? u"Saved" : u"Add Site");
    add_btn->SetStyle(already_added ? ui::ButtonStyle::kTonal
                                    : ui::ButtonStyle::kProminent);
    add_btn->SetEnabled(is_http && !already_added);
    current_site_container_->AddChildView(std::move(add_btn));

    // Rebuild Saved Sites list.
    sites_list_->RemoveAllChildViews();
    if (sites.empty()) {
      auto* empty = sites_list_->AddChildView(std::make_unique<views::Label>(
          u"No websites added yet.", views::style::CONTEXT_LABEL,
          views::style::STYLE_SECONDARY));
      empty->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    } else {
      for (const auto& site : sites) {
        auto* row = sites_list_->AddChildView(std::make_unique<views::View>());
        auto* row_layout =
            row->SetLayoutManager(std::make_unique<views::BoxLayout>(
                views::BoxLayout::Orientation::kHorizontal,
                gfx::Insets::VH(6, 8), 6));
        row_layout->set_cross_axis_alignment(
            views::BoxLayout::CrossAxisAlignment::kCenter);
        row->SetBackground(views::CreateRoundedRectBackground(
            ui::kColorBubbleFooterBackground, 8));

        auto* text_col = row->AddChildView(std::make_unique<views::View>());
        text_col->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kVertical, gfx::Insets(), 1));
        row_layout->SetFlexForView(text_col, 1);

        auto* s_title = text_col->AddChildView(std::make_unique<views::Label>(
            base::UTF8ToUTF16(site.title.empty() ? site.url : site.title),
            views::style::CONTEXT_LABEL, views::style::STYLE_BODY_4_MEDIUM));
        s_title->SetHorizontalAlignment(gfx::ALIGN_LEFT);
        s_title->SetElideBehavior(gfx::ELIDE_TAIL);

        auto* s_url = text_col->AddChildView(std::make_unique<views::Label>(
            base::UTF8ToUTF16(site.url), views::style::CONTEXT_LABEL,
            views::style::STYLE_SECONDARY));
        s_url->SetHorizontalAlignment(gfx::ALIGN_LEFT);
        s_url->SetElideBehavior(gfx::ELIDE_TAIL);

        auto open_btn = std::make_unique<views::MdTextButton>(
            base::BindRepeating(&PrivateSpaceBubbleView::OnOpenSite,
                                base::Unretained(this), site.url),
            u"Open");
        open_btn->SetStyle(ui::ButtonStyle::kTonal);
        row->AddChildView(std::move(open_btn));

        auto preload_btn = std::make_unique<views::MdTextButton>(
            base::BindRepeating(&PrivateSpaceBubbleView::OnPreloadSite,
                                base::Unretained(this), site.url),
            u"Preload");
        preload_btn->SetStyle(ui::ButtonStyle::kText);
        row->AddChildView(std::move(preload_btn));

        auto remove_btn = std::make_unique<views::MdTextButton>(
            base::BindRepeating(&PrivateSpaceBubbleView::OnRemoveSite,
                                base::Unretained(this), site.id),
            u"\u00D7");
        remove_btn->SetStyle(ui::ButtonStyle::kText);
        remove_btn->SetTooltipText(u"Remove");
        row->AddChildView(std::move(remove_btn));
      }
    }

    if (GetWidget()) {
      SizeToContents();
    }
  }

  void OnAddCurrentSite() {
    if (!browser_ || !browser_->GetProfile()) {
      return;
    }
    content::WebContents* active_wc =
        browser_->GetTabStripModel()
            ? browser_->GetTabStripModel()->GetActiveWebContents()
            : nullptr;
    if (active_wc && active_wc->GetLastCommittedURL().SchemeIsHTTPOrHTTPS()) {
      LumenPrivateSpaceService::AddSite(
          browser_->GetProfile(), base::UTF16ToUTF8(active_wc->GetTitle()),
          active_wc->GetLastCommittedURL().spec(), /*preload=*/true);
      RebuildContents();
      RefreshStorageUsage();
    }
  }

  void OnOpenSite(const std::string& url) {
    if (browser_) {
      LumenPrivateSpaceService::OpenUrlInPrivateSpace(browser_, GURL(url));
    }
    if (GetWidget()) {
      GetWidget()->Close();
    }
  }

  void OnPreloadSite(const std::string& url) {
    if (browser_ && browser_->GetProfile()) {
      LumenPrivateSpaceService::PreloadUrl(browser_->GetProfile(), GURL(url));
      if (storage_label_) {
        storage_label_->SetText(u"Preloading " +
                                base::UTF8ToUTF16(GURL(url).host()) +
                                u"\u2026");
      }
    }
  }

  void OnRemoveSite(const std::string& id) {
    if (browser_ && browser_->GetProfile()) {
      LumenPrivateSpaceService::RemoveSite(browser_->GetProfile(), id);
      RebuildContents();
      RefreshStorageUsage();
    }
  }

  void OnPreloadAll() {
    if (browser_ && browser_->GetProfile()) {
      LumenPrivateSpaceService::PreloadSites(browser_->GetProfile());
      if (storage_label_) {
        storage_label_->SetText(u"Preloading all saved sites\u2026");
      }
    }
  }

  void OnClearCache() {
    if (browser_ && browser_->GetProfile()) {
      LumenPrivateSpaceService::ClearCache(
          browser_->GetProfile(),
          base::BindOnce(&PrivateSpaceBubbleView::RefreshStorageUsage,
                         weak_factory_.GetWeakPtr()));
    }
  }

  void OnOpenManagePage() {
    if (browser_) {
      browser_->OpenGURL(GURL("chrome://private-space/"),
                         WindowOpenDisposition::kNewForegroundTab);
    }
    if (GetWidget()) {
      GetWidget()->Close();
    }
  }

  raw_ptr<BrowserWindowInterface> browser_ = nullptr;
  std::unique_ptr<ExpandOnHoverLock> expand_on_hover_lock_;
  base::OnceClosure on_destroyed_;
  raw_ptr<views::Label> storage_label_ = nullptr;
  raw_ptr<views::View> current_site_container_ = nullptr;
  raw_ptr<views::View> sites_list_ = nullptr;
  base::WeakPtrFactory<PrivateSpaceBubbleView> weak_factory_{this};
};

}  // namespace

PrivateSpaceMenuController::PrivateSpaceMenuController() = default;
PrivateSpaceMenuController::~PrivateSpaceMenuController() = default;

void PrivateSpaceMenuController::ShowMenu(
    BrowserWindowInterface* browser,
    views::View* anchor_view,
    views::MenuAnchorPosition anchor_position) {
  if (bubble_widget_ && !bubble_widget_->IsClosed()) {
    bubble_widget_.reset();
    return;
  }
  bubble_widget_.reset();
  if (!browser || !browser->GetProfile() || !anchor_view ||
      !anchor_view->GetWidget()) {
    return;
  }

  views::BubbleBorder::Arrow arrow =
      anchor_position == views::MenuAnchorPosition::kTopRight
          ? views::BubbleBorder::TOP_RIGHT
          : views::BubbleBorder::BOTTOM_LEFT;

  auto bubble = std::make_unique<PrivateSpaceBubbleView>(
      anchor_view, arrow, browser, base::DoNothing());
  bubble_widget_ =
      views::BubbleDialogDelegate::CreateBubble(bubble.release());
  bubble_widget_->Show();
}

}  // namespace lumen

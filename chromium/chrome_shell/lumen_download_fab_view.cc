// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/kestrel_shell/lumen_download_fab_view.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#include "base/byte_size.h"
#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "cc/paint/paint_flags.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/chrome_pages.h"
#include "chrome/browser/ui/kestrel_shell/lumen_dialog_style.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "third_party/skia/include/core/SkColor.h"
#include "third_party/skia/include/core/SkRect.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/base/text/bytes_formatting.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/md_text_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace lumen {

namespace {

constexpr base::TimeDelta kCompletionGracePeriod = base::Seconds(2);
constexpr base::TimeDelta kSpinnerInterval = base::Milliseconds(33);
constexpr int kMaxRecentItems = 6;

bool IsDarkTheme(const views::View* view) {
  const ui::ColorProvider* cp = view ? view->GetColorProvider() : nullptr;
  return cp && color_utils::IsDark(cp->GetColor(ui::kColorBubbleBackground));
}

SkColor AccentColor(bool is_dark) {
  return is_dark ? SkColorSetRGB(0x5C, 0x7C, 0xFA)
                 : SkColorSetRGB(0x3B, 0x5B, 0xDB);
}

class DownloadProgressBarView : public views::View {
  METADATA_HEADER(DownloadProgressBarView, views::View)

 public:
  DownloadProgressBarView(double progress, bool indeterminate)
      : progress_(progress), indeterminate_(indeterminate) {
    SetPreferredSize(gfx::Size(0, 3));
  }

  void Update(double progress, bool indeterminate) {
    progress_ = progress;
    indeterminate_ = indeterminate;
    SchedulePaint();
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const bool is_dark = IsDarkTheme(this);
    const SkColor track = is_dark ? SkColorSetRGB(0x24, 0x26, 0x2D)
                                  : SkColorSetRGB(0xE5, 0xE7, 0xEB);
    const SkColor accent = AccentColor(is_dark);

    cc::PaintFlags track_flags;
    track_flags.setAntiAlias(true);
    track_flags.setColor(track);
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 2.0f, track_flags);

    const float w =
        indeterminate_
            ? static_cast<float>(width()) * 0.35f
            : std::max(4.0f,
                       static_cast<float>(width() * std::clamp(progress_, 0.0, 1.0)));
    cc::PaintFlags fill_flags;
    fill_flags.setAntiAlias(true);
    fill_flags.setColor(accent);
    canvas->DrawRoundRect(gfx::RectF(0.0f, 0.0f, w, static_cast<float>(height())),
                          2.0f, fill_flags);
  }

 private:
  double progress_ = 0.0;
  bool indeterminate_ = false;
};

BEGIN_METADATA(DownloadProgressBarView)
END_METADATA

void StyleCompactButton(views::MdTextButton* btn, bool primary) {
  StyleLumenButton(btn, primary, 7.0f);
  btn->SetMinSize(gfx::Size(0, 22));
  btn->SetCustomPadding(gfx::Insets::VH(2, 8));
}

std::u16string FormatItemStatus(const download::DownloadItem* item) {
  if (!item) {
    return {};
  }
  const int64_t received = std::max<int64_t>(0, item->GetReceivedBytes());
  const int64_t total = item->GetTotalBytes();
  const std::u16string received_str =
      ui::FormatBytes(base::ByteSize(static_cast<uint64_t>(received)));

  switch (item->GetState()) {
    case download::DownloadItem::IN_PROGRESS: {
      std::u16string prefix = item->IsPaused() ? u"Paused · " : u"";
      if (total > 0) {
        const std::u16string total_str =
            ui::FormatBytes(base::ByteSize(static_cast<uint64_t>(total)));
        const int pct = static_cast<int>(
            std::clamp((received * 100.0) / total, 0.0, 100.0));
        return prefix + received_str + u" of " + total_str + u" · " +
               base::NumberToString16(pct) + u"%";
      }
      return prefix + received_str + u" · Downloading…";
    }
    case download::DownloadItem::COMPLETE:
      if (total > 0) {
        return u"Completed · " +
               ui::FormatBytes(base::ByteSize(static_cast<uint64_t>(total)));
      }
      return u"Completed · " + received_str;
    case download::DownloadItem::CANCELLED:
      return u"Cancelled";
    case download::DownloadItem::INTERRUPTED:
      return u"Interrupted";
    case download::DownloadItem::MAX_DOWNLOAD_STATE:
      return {};
  }
  return {};
}

}  // namespace

class LumenDownloadsBubbleDelegate : public views::BubbleDialogDelegate {
 public:
  LumenDownloadsBubbleDelegate(LumenDownloadFabView* anchor_view,
                               BrowserWindowInterface* browser)
      : views::BubbleDialogDelegate(anchor_view,
                                    views::BubbleBorder::BOTTOM_LEFT),
        fab_(anchor_view),
        browser_(browser) {
    SetButtons(0);
    SetShowCloseButton(true);
    SetTitle(u"Downloads");
    set_fixed_width(304);
    set_margins(gfx::Insets::TLBR(4, 12, 12, 12));
    SetBackgroundColor(IsDarkTheme(anchor_view) ? SkColorSetRGB(0x0D, 0x0E, 0x11)
                                                : SK_ColorWHITE);

    auto* root = SetContentsView(std::make_unique<views::View>());
    auto* root_layout =
        root->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kVertical, gfx::Insets(), 6));
    root_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);

    auto* header_row = root->AddChildView(std::make_unique<views::View>());
    auto* header_layout =
        header_row->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 8));
    header_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);

    subtitle_label_ = header_row->AddChildView(std::make_unique<views::Label>(
        u"", views::style::CONTEXT_LABEL, views::style::STYLE_SECONDARY));
    subtitle_label_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    header_layout->SetFlexForView(subtitle_label_, 1);

    auto* all_btn =
        header_row->AddChildView(std::make_unique<views::MdTextButton>(
            base::BindRepeating(
                &LumenDownloadsBubbleDelegate::OnShowAllClicked,
                base::Unretained(this)),
            u"All"));
    StyleCompactButton(all_btn, /*primary=*/true);

    scroll_view_ = root->AddChildView(std::make_unique<views::ScrollView>());
    scroll_view_->ClipHeightTo(0, 220);
    scroll_view_->SetHorizontalScrollBarMode(
        views::ScrollView::ScrollBarMode::kDisabled);

    list_container_ =
        scroll_view_->SetContents(std::make_unique<views::View>());
    auto* list_layout =
        list_container_->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kVertical, gfx::Insets(), 6));
    list_layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);

    RebuildList();
  }

  ~LumenDownloadsBubbleDelegate() override = default;

  void WindowClosing() override {
    if (fab_) {
      fab_->OnBubbleClosed();
      fab_ = nullptr;
    }
  }

  void RebuildList() {
    if (!fab_ || !list_container_) {
      return;
    }
    list_container_->RemoveAllChildViews();

    std::vector<download::DownloadItem*> items = fab_->GetDisplayItems();
    int active_count = 0;
    for (const download::DownloadItem* item : items) {
      if (item && item->GetState() == download::DownloadItem::IN_PROGRESS) {
        ++active_count;
      }
    }
    if (active_count > 0) {
      subtitle_label_->SetText(base::NumberToString16(active_count) +
                               (active_count == 1 ? u" active download"
                                                  : u" active downloads"));
    } else if (!items.empty()) {
      subtitle_label_->SetText(u"Recent downloads");
    } else {
      subtitle_label_->SetText(u"No active downloads");
    }

    if (items.empty()) {
      auto* empty_lbl =
          list_container_->AddChildView(std::make_unique<views::Label>(
              u"Files you download will appear here.",
              views::style::CONTEXT_LABEL, views::style::STYLE_SECONDARY));
      empty_lbl->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    } else {
      for (download::DownloadItem* item : items) {
        if (!item) {
          continue;
        }
        auto* card =
            list_container_->AddChildView(std::make_unique<views::View>());
        const bool is_dark = IsDarkTheme(GetContentsView());
        card->SetBackground(views::CreateRoundedRectBackground(
            is_dark ? SkColorSetRGB(0x15, 0x17, 0x1C)
                    : SkColorSetRGB(0xF4, 0xF5, 0xF7),
            8));
        card->SetBorder(views::CreateRoundedRectBorder(
            1, 8,
            is_dark ? SkColorSetRGB(0x24, 0x26, 0x2D)
                    : SkColorSetRGB(0xEC, 0xEE, 0xF2)));
        auto* card_layout =
            card->SetLayoutManager(std::make_unique<views::BoxLayout>(
                views::BoxLayout::Orientation::kVertical,
                gfx::Insets::VH(7, 10), 4));
        card_layout->set_cross_axis_alignment(
            views::BoxLayout::CrossAxisAlignment::kStretch);

        auto* top_row = card->AddChildView(std::make_unique<views::View>());
        auto* top_layout =
            top_row->SetLayoutManager(std::make_unique<views::BoxLayout>(
                views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 4));
        top_layout->set_cross_axis_alignment(
            views::BoxLayout::CrossAxisAlignment::kCenter);

        auto* name_lbl =
            top_row->AddChildView(std::make_unique<views::Label>(
                item->GetFileNameToReportUser().LossyDisplayName(),
                views::style::CONTEXT_LABEL, views::style::STYLE_PRIMARY));
        name_lbl->SetHorizontalAlignment(gfx::ALIGN_LEFT);
        name_lbl->SetElideBehavior(gfx::ELIDE_MIDDLE);
        top_layout->SetFlexForView(name_lbl, 1);

        if (item->GetState() == download::DownloadItem::IN_PROGRESS) {
          auto* pause_btn =
              top_row->AddChildView(std::make_unique<views::MdTextButton>(
                  base::BindRepeating(
                      [](download::DownloadItem* d) {
                        if (d->GetState() !=
                            download::DownloadItem::IN_PROGRESS) {
                          return;
                        }
                        if (d->IsPaused()) {
                          d->Resume(true);
                        } else {
                          d->Pause();
                        }
                      },
                      base::Unretained(item)),
                  item->IsPaused() ? u"Resume" : u"Pause"));
          StyleCompactButton(pause_btn, /*primary=*/false);

          auto* cancel_btn =
              top_row->AddChildView(std::make_unique<views::MdTextButton>(
                  base::BindRepeating(
                      [](download::DownloadItem* d) { d->Cancel(true); },
                      base::Unretained(item)),
                  u"\u00D7"));
          StyleCompactButton(cancel_btn, /*primary=*/false);
          cancel_btn->SetTooltipText(u"Cancel download");
        } else if (item->GetState() == download::DownloadItem::COMPLETE) {
          auto* open_btn =
              top_row->AddChildView(std::make_unique<views::MdTextButton>(
                  base::BindRepeating(
                      [](download::DownloadItem* d) { d->OpenDownload(); },
                      base::Unretained(item)),
                  u"Open"));
          StyleCompactButton(open_btn, /*primary=*/true);

          auto* folder_btn =
              top_row->AddChildView(std::make_unique<views::MdTextButton>(
                  base::BindRepeating(
                      [](download::DownloadItem* d) {
                        d->ShowDownloadInShell();
                      },
                      base::Unretained(item)),
                  u"Folder"));
          StyleCompactButton(folder_btn, /*primary=*/false);
        }

        auto* status_lbl = card->AddChildView(std::make_unique<views::Label>(
            FormatItemStatus(item), views::style::CONTEXT_LABEL,
            views::style::STYLE_SECONDARY));
        status_lbl->SetHorizontalAlignment(gfx::ALIGN_LEFT);

        if (item->GetState() == download::DownloadItem::IN_PROGRESS) {
          const int64_t total = item->GetTotalBytes();
          const double ratio =
              total > 0
                  ? std::clamp(static_cast<double>(item->GetReceivedBytes()) /
                                   static_cast<double>(total),
                               0.0, 1.0)
                  : 0.0;
          card->AddChildView(
              std::make_unique<DownloadProgressBarView>(ratio, total <= 0));
        }
      }
    }

    if (GetWidget()) {
      SizeToContents();
    }
  }

 private:
  void OnShowAllClicked() {
    if (browser_) {
      chrome::ShowDownloads(browser_);
    }
    if (GetWidget() && !GetWidget()->IsClosed()) {
      GetWidget()->Close();
    }
  }

  raw_ptr<LumenDownloadFabView> fab_ = nullptr;
  raw_ptr<BrowserWindowInterface> browser_ = nullptr;
  raw_ptr<views::Label> subtitle_label_ = nullptr;
  raw_ptr<views::ScrollView> scroll_view_ = nullptr;
  raw_ptr<views::View> list_container_ = nullptr;
};

LumenDownloadFabView::LumenDownloadFabView(BrowserWindowInterface* browser)
    : views::Button(base::BindRepeating(&LumenDownloadFabView::OnPressed,
                                        base::Unretained(this))),
      browser_(browser),
      profile_(browser ? browser->GetProfile() : nullptr) {
  SetPaintToLayer();
  layer()->SetFillsBoundsOpaquely(false);
  SetPreferredSize(gfx::Size(kFabSize, kFabSize));
  SetSize(gfx::Size(kFabSize, kFabSize));
  SetAccessibleName(u"Active Downloads");
  SetTooltipText(u"Downloads");
  SetVisible(false);

  if (browser_) {
    if (auto* controller =
            tabs::VerticalTabStripStateController::From(browser_)) {
      vertical_tab_subscription_ = controller->RegisterOnModeChanged(
          base::BindRepeating(&LumenDownloadFabView::OnVerticalTabsModeChanged,
                              base::Unretained(this)));
    }
  }

  InitDownloadManager();
}

LumenDownloadFabView::~LumenDownloadFabView() {
  spinner_timer_.Stop();
  grace_timer_.Stop();
  if (bubble_widget_ && !bubble_widget_->IsClosed()) {
    bubble_widget_->CloseNow();
  }
  UnobserveAll();
}

void LumenDownloadFabView::InitDownloadManager() {
  if (!profile_) {
    return;
  }
  download_manager_ = profile_->GetDownloadManager();
  if (!download_manager_) {
    return;
  }
  download_manager_->AddObserver(this);

  content::DownloadManager::DownloadVector items;
  download_manager_->GetAllDownloads(&items);
  for (download::DownloadItem* item : items) {
    if (item && item->GetState() == download::DownloadItem::IN_PROGRESS) {
      ObserveItem(item);
    }
  }
  UpdateState();
}

void LumenDownloadFabView::ObserveItem(download::DownloadItem* item) {
  if (!item || observed_items_.contains(item)) {
    return;
  }
  item->AddObserver(this);
  observed_items_.insert(item);
  if (!std::ranges::contains(recent_items_, item)) {
    recent_items_.insert(recent_items_.begin(), item);
    if (recent_items_.size() > kMaxRecentItems) {
      recent_items_.pop_back();
    }
  }
}

void LumenDownloadFabView::UnobserveAll() {
  for (download::DownloadItem* item : observed_items_) {
    if (item) {
      item->RemoveObserver(this);
    }
  }
  observed_items_.clear();
  recent_items_.clear();
  if (download_manager_) {
    download_manager_->RemoveObserver(this);
    download_manager_ = nullptr;
  }
}

void LumenDownloadFabView::OnDownloadCreated(content::DownloadManager* manager,
                                             download::DownloadItem* item) {
  if (!item) {
    return;
  }
  if (item->GetState() == download::DownloadItem::IN_PROGRESS) {
    ObserveItem(item);
    UpdateState();
  }
}

void LumenDownloadFabView::ManagerGoingDown(content::DownloadManager* manager) {
  UnobserveAll();
  UpdateState();
}

void LumenDownloadFabView::OnDownloadUpdated(download::DownloadItem* item) {
  UpdateState();
  RefreshBubble();
}

void LumenDownloadFabView::OnDownloadDestroyed(download::DownloadItem* item) {
  observed_items_.erase(item);
  std::erase(recent_items_, item);
  UpdateState();
  RefreshBubble();
}

void LumenDownloadFabView::OnBubbleClosed() {
  bubble_delegate_ = nullptr;
  UpdateState();
}

std::vector<download::DownloadItem*> LumenDownloadFabView::GetDisplayItems()
    const {
  std::vector<download::DownloadItem*> result;
  for (download::DownloadItem* item : recent_items_) {
    if (item && item->GetState() == download::DownloadItem::IN_PROGRESS) {
      result.push_back(item);
    }
  }
  for (download::DownloadItem* item : recent_items_) {
    if (item && item->GetState() != download::DownloadItem::IN_PROGRESS) {
      result.push_back(item);
    }
  }
  return result;
}

void LumenDownloadFabView::UpdateState() {
  int active = 0;
  int64_t received_sum = 0;
  int64_t total_sum = 0;
  bool any_indeterminate = false;

  for (download::DownloadItem* item : observed_items_) {
    if (!item || item->GetState() != download::DownloadItem::IN_PROGRESS) {
      continue;
    }
    ++active;
    const int64_t total = item->GetTotalBytes();
    if (total > 0) {
      received_sum += std::max<int64_t>(0, item->GetReceivedBytes());
      total_sum += total;
    } else {
      any_indeterminate = true;
    }
  }

  const int prev_active = in_progress_count_;
  in_progress_count_ = active;

  if (!IsVerticalTabsEnabled()) {
    spinner_timer_.Stop();
    grace_timer_.Stop();
    indeterminate_ = false;
    SetVisible(false);
    if (bubble_widget_ && !bubble_widget_->IsClosed()) {
      bubble_widget_->Close();
    }
    SchedulePaint();
    return;
  }

  if (active > 0) {
    grace_timer_.Stop();
    if (total_sum > 0) {
      progress_ = std::clamp(
          static_cast<double>(received_sum) / static_cast<double>(total_sum),
          0.0, 1.0);
      indeterminate_ = false;
      spinner_timer_.Stop();
    } else {
      progress_ = 0.0;
      indeterminate_ = any_indeterminate;
      if (indeterminate_ && !spinner_timer_.IsRunning()) {
        spinner_timer_.Start(
            FROM_HERE, kSpinnerInterval,
            base::BindRepeating(&LumenDownloadFabView::OnSpinnerTick,
                                base::Unretained(this)));
      }
    }
    SetVisible(true);
    SetTooltipText(base::NumberToString16(active) +
                   (active == 1 ? u" download in progress"
                                : u" downloads in progress"));
  } else {
    spinner_timer_.Stop();
    indeterminate_ = false;
    if (prev_active > 0) {
      progress_ = 1.0;
      SetVisible(true);
      grace_timer_.Start(
          FROM_HERE, kCompletionGracePeriod,
          base::BindOnce(&LumenDownloadFabView::OnGraceTimerFired,
                         base::Unretained(this)));
    } else if (!grace_timer_.IsRunning() && !bubble_delegate_) {
      SetVisible(false);
    }
    SetTooltipText(u"Downloads");
  }
  SchedulePaint();
}

void LumenDownloadFabView::OnGraceTimerFired() {
  if (in_progress_count_ == 0 && !bubble_delegate_) {
    SetVisible(false);
  }
}

bool LumenDownloadFabView::IsVerticalTabsEnabled() const {
  if (!browser_) {
    return false;
  }
  auto* controller = tabs::VerticalTabStripStateController::From(browser_);
  return controller && controller->ShouldDisplayVerticalTabs();
}

void LumenDownloadFabView::OnVerticalTabsModeChanged(
    tabs::VerticalTabStripStateController* controller) {
  UpdateState();
}

void LumenDownloadFabView::OnSpinnerTick() {
  spinner_angle_deg_ = std::fmod(spinner_angle_deg_ + 9.0f, 360.0f);
  SchedulePaint();
}

void LumenDownloadFabView::OnPressed() {
  if (bubble_widget_ && !bubble_widget_->IsClosed()) {
    bubble_widget_->Close();
    return;
  }
  auto delegate = std::make_unique<LumenDownloadsBubbleDelegate>(this, browser_);
  bubble_delegate_ = delegate.get();
  views::Widget* widget =
      views::BubbleDialogDelegate::CreateBubble(delegate.release()).release();
  bubble_widget_ = widget->GetWeakPtr();
  widget->Show();
}

void LumenDownloadFabView::RefreshBubble() {
  if (bubble_delegate_) {
    bubble_delegate_->RebuildList();
  }
}

void LumenDownloadFabView::OnThemeChanged() {
  views::Button::OnThemeChanged();
  SchedulePaint();
}

void LumenDownloadFabView::PaintButtonContents(gfx::Canvas* canvas) {
  const bool is_dark = IsDarkTheme(this);
  const bool hovered = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
  const SkColor accent = AccentColor(is_dark);

  const gfx::RectF bounds(GetLocalBounds());
  const gfx::PointF center = bounds.CenterPoint();
  constexpr float kRingStroke = 2.5f;
  const float outer_radius =
      (std::min(bounds.width(), bounds.height()) * 0.5f) - kRingStroke;

  // Circular button surface.
  const SkColor bg = is_dark
                         ? (hovered ? SkColorSetRGB(0x1D, 0x20, 0x28)
                                    : SkColorSetRGB(0x15, 0x17, 0x1C))
                         : (hovered ? SkColorSetRGB(0xF4, 0xF5, 0xF7)
                                    : SK_ColorWHITE);
  cc::PaintFlags bg_flags;
  bg_flags.setAntiAlias(true);
  bg_flags.setColor(bg);
  canvas->DrawCircle(center, outer_radius - 1.5f, bg_flags);

  // Subtle inner border.
  const SkColor border_color =
      is_dark ? SkColorSetRGB(0x24, 0x26, 0x2D) : SkColorSetRGB(0xE5, 0xE7, 0xEB);
  cc::PaintFlags border_flags;
  border_flags.setAntiAlias(true);
  border_flags.setStyle(cc::PaintFlags::kStroke_Style);
  border_flags.setStrokeWidth(1.0f);
  border_flags.setColor(border_color);
  canvas->DrawCircle(center, outer_radius - 1.5f, border_flags);

  // Track ring around the circular FAB.
  const gfx::RectF arc_rect(center.x() - outer_radius,
                            center.y() - outer_radius, outer_radius * 2.0f,
                            outer_radius * 2.0f);
  cc::PaintFlags track_flags;
  track_flags.setAntiAlias(true);
  track_flags.setStyle(cc::PaintFlags::kStroke_Style);
  track_flags.setStrokeWidth(kRingStroke);
  track_flags.setColor(SkColorSetA(accent, is_dark ? 48 : 36));
  canvas->DrawCircle(center, outer_radius, track_flags);

  // Active progress arc (or indeterminate spinner arc).
  const float sweep_deg =
      indeterminate_ ? 95.0f
                     : static_cast<float>(std::clamp(progress_, 0.0, 1.0) *
                                          360.0);
  if (sweep_deg > 0.5f) {
    const float start_deg =
        indeterminate_ ? (-90.0f + spinner_angle_deg_) : -90.0f;
    cc::PaintFlags arc_flags;
    arc_flags.setAntiAlias(true);
    arc_flags.setStyle(cc::PaintFlags::kStroke_Style);
    arc_flags.setStrokeCap(cc::PaintFlags::kRound_Cap);
    arc_flags.setStrokeWidth(kRingStroke);
    arc_flags.setColor(accent);
    canvas->sk_canvas()->drawArc(
        SkRect::MakeXYWH(arc_rect.x(), arc_rect.y(), arc_rect.width(),
                         arc_rect.height()),
        start_deg, sweep_deg, arc_flags);
  }

  // Centered download icon.
  constexpr int kIconSize = 18;
  const SkColor icon_color =
      hovered ? accent
              : (is_dark ? SkColorSetRGB(0xF3, 0xF4, 0xF6)
                         : SkColorSetRGB(0x11, 0x18, 0x27));
  const gfx::ImageSkia icon =
      gfx::CreateVectorIcon(kDownloadIcon, kIconSize, icon_color);
  canvas->DrawImageInt(icon, static_cast<int>(center.x() - kIconSize / 2),
                       static_cast<int>(center.y() - kIconSize / 2));
}

BEGIN_METADATA(LumenDownloadFabView)
END_METADATA

}  // namespace lumen

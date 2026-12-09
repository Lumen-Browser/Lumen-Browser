// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_DOWNLOAD_FAB_VIEW_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_DOWNLOAD_FAB_VIEW_H_

#include <memory>
#include <set>
#include <vector>

#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "components/download/public/common/download_item.h"
#include "content/public/browser/download_manager.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/controls/button/button.h"

class BrowserWindowInterface;
class Profile;

namespace tabs {
class VerticalTabStripStateController;
}

namespace views {
class Widget;
}  // namespace views

namespace lumen {

class LumenDownloadsBubbleDelegate;

// Floating action button rendered in the bottom-left of the web contents area
// while downloads are active, showing aggregate circular progress around a
// download icon and opening a live-updating downloads dialog when clicked.
class LumenDownloadFabView : public views::Button,
                             public content::DownloadManager::Observer,
                             public download::DownloadItem::Observer {
  METADATA_HEADER(LumenDownloadFabView, views::Button)

 public:
  static constexpr int kFabSize = 46;

  explicit LumenDownloadFabView(BrowserWindowInterface* browser);
  LumenDownloadFabView(const LumenDownloadFabView&) = delete;
  LumenDownloadFabView& operator=(const LumenDownloadFabView&) = delete;
  ~LumenDownloadFabView() override;

  // views::Button:
  void PaintButtonContents(gfx::Canvas* canvas) override;
  void OnThemeChanged() override;

  // content::DownloadManager::Observer:
  void OnDownloadCreated(content::DownloadManager* manager,
                         download::DownloadItem* item) override;
  void ManagerGoingDown(content::DownloadManager* manager) override;

  // download::DownloadItem::Observer:
  void OnDownloadUpdated(download::DownloadItem* item) override;
  void OnDownloadDestroyed(download::DownloadItem* item) override;

  // Called by the bubble delegate when it closes.
  void OnBubbleClosed();

  std::vector<download::DownloadItem*> GetDisplayItems() const;

 private:
  void InitDownloadManager();
  void ObserveItem(download::DownloadItem* item);
  void UnobserveAll();
  void UpdateState();
  void OnGraceTimerFired();
  void OnSpinnerTick();
  void OnPressed();
  void RefreshBubble();
  bool IsVerticalTabsEnabled() const;
  void OnVerticalTabsModeChanged(
      tabs::VerticalTabStripStateController* controller);

  raw_ptr<BrowserWindowInterface> browser_ = nullptr;
  raw_ptr<Profile> profile_ = nullptr;
  raw_ptr<content::DownloadManager> download_manager_ = nullptr;

  std::set<raw_ptr<download::DownloadItem>> observed_items_;
  std::vector<raw_ptr<download::DownloadItem>> recent_items_;

  double progress_ = 0.0;
  bool indeterminate_ = false;
  int in_progress_count_ = 0;
  float spinner_angle_deg_ = 0.0f;

  base::OneShotTimer grace_timer_;
  base::RepeatingTimer spinner_timer_;

  raw_ptr<LumenDownloadsBubbleDelegate> bubble_delegate_ = nullptr;
  base::WeakPtr<views::Widget> bubble_widget_;
  base::CallbackListSubscription vertical_tab_subscription_;
  base::WeakPtrFactory<LumenDownloadFabView> weak_factory_{this};
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_DOWNLOAD_FAB_VIEW_H_

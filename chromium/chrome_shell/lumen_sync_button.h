// Copyright 2026 Lumen Browser Authors.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SYNC_BUTTON_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SYNC_BUTTON_H_

#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "chrome/browser/ui/kestrel_shell/lumen_sync_service.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/controls/button/button.h"

class Profile;

namespace kestrel {

// Toolbar/tab-strip button for Lumen Self-Hosted Sync.
// Visible only when Lumen Sync is configured; displays a green/red server
// reachability dot and triggers sync when clicked.
class LumenSyncButton : public views::Button,
                        public LumenSyncService::Observer {
  METADATA_HEADER(LumenSyncButton, views::Button)

 public:
  explicit LumenSyncButton(Profile* profile);
  LumenSyncButton(const LumenSyncButton&) = delete;
  LumenSyncButton& operator=(const LumenSyncButton&) = delete;
  ~LumenSyncButton() override;

  // views::Button:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  void PaintButtonContents(gfx::Canvas* canvas) override;
  void OnThemeChanged() override;

  // LumenSyncService::Observer:
  void OnSyncStateChanged() override;

 private:
  void OnPressed();
  void UpdateFromService();

  raw_ptr<Profile> profile_;
  raw_ptr<LumenSyncService> service_ = nullptr;
  base::ScopedObservation<LumenSyncService, LumenSyncService::Observer>
      observation_{this};
};

}  // namespace kestrel

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SYNC_BUTTON_H_

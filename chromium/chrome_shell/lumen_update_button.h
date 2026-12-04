// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_UPDATE_BUTTON_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_UPDATE_BUTTON_H_

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "chrome/browser/ui/kestrel_shell/lumen_update_service.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/controls/button/md_text_button.h"

class BrowserWindowInterface;

namespace views {
class Widget;
}  // namespace views

namespace lumen {

// Outlined "Update Available" button shown in the tab strip whenever
// LumenUpdateService detects a newer GitHub release.
class LumenUpdateButton : public views::MdTextButton,
                          public LumenUpdateService::Observer {
  METADATA_HEADER(LumenUpdateButton, views::MdTextButton)

 public:
  explicit LumenUpdateButton(BrowserWindowInterface* browser);
  LumenUpdateButton(const LumenUpdateButton&) = delete;
  LumenUpdateButton& operator=(const LumenUpdateButton&) = delete;
  ~LumenUpdateButton() override;

  void SetCollapsed(bool collapsed);

  // views::MdTextButton:
  void OnThemeChanged() override;

  // LumenUpdateService::Observer:
  void OnLumenUpdateStateChanged(const LumenUpdateInfo& info) override;

 private:
  void UpdateAppearance();
  void OnPressed();
  void OnDismissed();

  raw_ptr<BrowserWindowInterface> browser_ = nullptr;
  bool collapsed_ = false;
  bool dismissed_ = false;
  LumenUpdateInfo current_info_;
  base::WeakPtr<views::Widget> bubble_widget_;
  base::ScopedObservation<LumenUpdateService, LumenUpdateService::Observer>
      update_observation_{this};
  base::WeakPtrFactory<LumenUpdateButton> weak_factory_{this};
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_UPDATE_BUTTON_H_

// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_AUTO_PIP_CONTROLLER_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_AUTO_PIP_CONTROLLER_H_

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "chrome/browser/picture_in_picture/picture_in_picture_window_manager.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"

class BrowserWindowInterface;
class TabStripModel;

namespace content {
class WebContents;
}  // namespace content

namespace lumen {

// Automatically pops playing video tabs into Picture-in-Picture when the user
// switches to another tab, and exits PiP when returning to that source tab.
// Controlled by the |prefs::kLumenAutoPip| profile preference.
class LumenAutoPipController
    : public TabStripModelObserver,
      public PictureInPictureWindowManager::Observer {
 public:
  explicit LumenAutoPipController(BrowserWindowInterface* browser);
  LumenAutoPipController(const LumenAutoPipController&) = delete;
  LumenAutoPipController& operator=(const LumenAutoPipController&) = delete;
  ~LumenAutoPipController() override;

  void Shutdown();

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;

  // PictureInPictureWindowManager::Observer:
  void OnExitPictureInPicture() override;

 private:
  void TriggerAutoPip(base::WeakPtr<content::WebContents> weak_wc);
  bool IsAutoPipEnabled() const;

  raw_ptr<BrowserWindowInterface> browser_ = nullptr;
  raw_ptr<TabStripModel> tab_strip_model_ = nullptr;
  base::WeakPtr<content::WebContents> auto_pip_wc_;
  bool is_shut_down_ = false;

  base::ScopedObservation<PictureInPictureWindowManager,
                          PictureInPictureWindowManager::Observer>
      pip_observation_{this};
  base::WeakPtrFactory<LumenAutoPipController> weak_factory_{this};
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_AUTO_PIP_CONTROLLER_H_

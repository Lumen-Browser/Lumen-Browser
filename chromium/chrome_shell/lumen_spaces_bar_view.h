// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SPACES_BAR_VIEW_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SPACES_BAR_VIEW_H_

#include <memory>
#include <string>

#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "chrome/browser/ui/kestrel_shell/lumen_spaces_coordinator.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/context_menu_controller.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/layout/flex_layout_view.h"

class BrowserWindowInterface;
class ExpandOnHoverLock;

namespace ui {
class SimpleMenuModel;
}  // namespace ui

namespace views {
class MenuRunner;
}  // namespace views

namespace lumen {

// Compact horizontal row of Space emoji pills + "+" button rendered in the
// vertical sidebar's bottom container.
class LumenSpacesBarView : public views::FlexLayoutView,
                           public LumenSpacesCoordinator::Observer {
  METADATA_HEADER(LumenSpacesBarView, views::FlexLayoutView)

 public:
  explicit LumenSpacesBarView(BrowserWindowInterface* browser);
  LumenSpacesBarView(const LumenSpacesBarView&) = delete;
  LumenSpacesBarView& operator=(const LumenSpacesBarView&) = delete;
  ~LumenSpacesBarView() override;

  void SetCompactMode(bool compact);

  // LumenSpacesCoordinator::Observer:
  void OnActiveSpaceChanged(const LumenSpace& space) override;
  void OnSpacesListChanged() override;

 private:
  void RebuildButtons();
  void OnAddSpacePressed();
  void ShowSpaceContextMenu(const std::string& space_id,
                            views::View* source,
                            const gfx::Point& point,
                            ui::mojom::MenuSourceType source_type);

  raw_ptr<BrowserWindowInterface> browser_;
  raw_ptr<LumenSpacesCoordinator> coordinator_ = nullptr;
  raw_ptr<views::LabelButton> add_button_ = nullptr;
  bool compact_mode_ = false;

  std::unique_ptr<ui::SimpleMenuModel> context_menu_model_;
  std::unique_ptr<views::MenuRunner> context_menu_runner_;
  std::unique_ptr<ExpandOnHoverLock> context_menu_hover_lock_;

  base::ScopedObservation<LumenSpacesCoordinator,
                          LumenSpacesCoordinator::Observer>
      coordinator_observation_{this};
};

// Compact "[emoji] [Space Name]" pill button shown in the horizontal toolbar
// when vertical tabs are disabled.
class LumenSpacesPillButton : public views::LabelButton,
                              public LumenSpacesCoordinator::Observer {
  METADATA_HEADER(LumenSpacesPillButton, views::LabelButton)

 public:
  explicit LumenSpacesPillButton(BrowserWindowInterface* browser);
  LumenSpacesPillButton(const LumenSpacesPillButton&) = delete;
  LumenSpacesPillButton& operator=(const LumenSpacesPillButton&) = delete;
  ~LumenSpacesPillButton() override;

  // LumenSpacesCoordinator::Observer:
  void OnActiveSpaceChanged(const LumenSpace& space) override;
  void OnSpacesListChanged() override;

 private:
  void UpdateLabel();
  void OnButtonPressed();

  raw_ptr<BrowserWindowInterface> browser_;
  raw_ptr<LumenSpacesCoordinator> coordinator_ = nullptr;

  std::unique_ptr<ui::SimpleMenuModel> menu_model_;
  std::unique_ptr<views::MenuRunner> menu_runner_;

  base::ScopedObservation<LumenSpacesCoordinator,
                          LumenSpacesCoordinator::Observer>
      coordinator_observation_{this};
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SPACES_BAR_VIEW_H_

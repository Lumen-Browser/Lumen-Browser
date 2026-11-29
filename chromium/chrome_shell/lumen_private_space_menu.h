// Copyright 2026 Lumen Browser Authors.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_PRIVATE_SPACE_MENU_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_PRIVATE_SPACE_MENU_H_

#include <memory>

#include "ui/views/controls/menu/menu_types.h"

class BrowserWindowInterface;

namespace views {
class View;
class Widget;
}  // namespace views

namespace lumen {

// Shows and toggles the rich Chrome-style Private Space bubble dialog from
// either the horizontal toolbar button or the vertical tab strip bottom button.
class PrivateSpaceMenuController {
 public:
  PrivateSpaceMenuController();
  PrivateSpaceMenuController(const PrivateSpaceMenuController&) = delete;
  PrivateSpaceMenuController& operator=(const PrivateSpaceMenuController&) =
      delete;
  ~PrivateSpaceMenuController();

  void ShowMenu(BrowserWindowInterface* browser,
                views::View* anchor_view,
                views::MenuAnchorPosition anchor_position);

 private:
  std::unique_ptr<views::Widget> bubble_widget_;
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_PRIVATE_SPACE_MENU_H_

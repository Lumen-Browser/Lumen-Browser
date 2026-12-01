// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_PIP_BUBBLE_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_PIP_BUBBLE_H_

#include "ui/views/bubble/bubble_border.h"

class BrowserWindowInterface;

namespace views {
class View;
}  // namespace views

namespace lumen {

// Shows the native Picture-in-Picture control widget anchored to |anchor_view|
// (either in the vertical sidebar Lumen Tools tray or beside the address bar).
class LumenPipBubble {
 public:
  static void ToggleOrShow(BrowserWindowInterface* browser,
                           views::View* anchor_view,
                           views::BubbleBorder::Arrow arrow);
  static void Show(BrowserWindowInterface* browser,
                   views::View* anchor_view,
                   views::BubbleBorder::Arrow arrow);
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_PIP_BUBBLE_H_

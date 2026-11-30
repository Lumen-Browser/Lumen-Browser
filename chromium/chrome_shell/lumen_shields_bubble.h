// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SHIELDS_BUBBLE_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SHIELDS_BUBBLE_H_

#include "ui/views/bubble/bubble_dialog_delegate_view.h"

class BrowserWindowInterface;

namespace views {
class View;
}  // namespace views

namespace lumen {

// Entry point for showing the Lumen Shields bubble anchored to the toolbar.
class LumenShieldsBubbleView {
 public:
  static void Show(BrowserWindowInterface* browser,
                   views::View* anchor,
                   views::BubbleBorder::Arrow arrow =
                       views::BubbleBorder::TOP_LEFT);
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SHIELDS_BUBBLE_H_

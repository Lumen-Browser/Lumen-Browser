// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SPACE_EDITOR_BUBBLE_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SPACE_EDITOR_BUBBLE_H_

#include <optional>
#include <string>

#include "ui/views/bubble/bubble_border.h"

namespace views {
class View;
class Widget;
}  // namespace views

namespace lumen {

class LumenSpacesCoordinator;

// Shows a bubble dialog to create a new Lumen Space or edit an existing
// space's name, emoji, theme, and per-space settings.
class LumenSpaceEditorBubble {
 public:
  static views::Widget* Show(views::View* anchor_view,
                             views::BubbleBorder::Arrow arrow,
                             LumenSpacesCoordinator* coordinator,
                             std::optional<std::string> editing_space_id);
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SPACE_EDITOR_BUBBLE_H_

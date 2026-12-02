// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_DIALOG_STYLE_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_DIALOG_STYLE_H_

#include <optional>

#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/ui_base_types.h"
#include "ui/color/color_id.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/md_text_button.h"
#include "ui/views/view.h"

namespace lumen {

inline void StyleLumenCard(views::View* card, int radius = 12) {
  if (!card) {
    return;
  }
  card->SetBackground(
      views::CreateRoundedRectBackground(ui::kColorBubbleFooterBackground, radius));
  card->SetBorder(
      views::CreateRoundedRectBorder(1, radius, ui::kColorSeparator));
}

inline void StyleLumenButton(views::MdTextButton* btn,
                             bool primary,
                             float radius = 10.0f) {
  if (!btn) {
    return;
  }
  btn->SetCornerRadius(radius);
  btn->SetStyle(ui::ButtonStyle::kDefault);
  btn->SetBgColorOverride(SK_ColorTRANSPARENT);
  if (primary) {
    btn->SetEnabledTextColors(ui::kColorButtonBackgroundProminent);
    btn->SetStrokeColorOverride(ui::kColorButtonBackgroundProminent);
  } else {
    btn->SetEnabledTextColors(ui::kColorLabelForeground);
    btn->SetStrokeColorOverride(ui::kColorSeparator);
  }
}

inline void StyleLumenTextButton(views::MdTextButton* btn,
                                 float radius = 8.0f) {
  if (!btn) {
    return;
  }
  btn->SetStyle(ui::ButtonStyle::kText);
  btn->SetCornerRadius(radius);
  btn->SetEnabledTextColors(ui::kColorLabelForegroundSecondary);
}

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_DIALOG_STYLE_H_

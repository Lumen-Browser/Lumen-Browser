// Copyright 2026 Lumen Browser Authors.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_COLOR_PICKER_CONTROLLER_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_COLOR_PICKER_CONTROLLER_H_

#include <memory>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "content/public/browser/eye_dropper.h"
#include "content/public/browser/eye_dropper_listener.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/views/controls/menu/menu_types.h"

class BrowserWindowInterface;

namespace views {
class View;
class Widget;
}  // namespace views

namespace lumen {

// Coordinates the built-in Color Picker bubble dialog and native EyeDropper
// pixel-sampling session.
class LumenColorPickerController : public content::EyeDropperListener {
 public:
  LumenColorPickerController();
  LumenColorPickerController(const LumenColorPickerController&) = delete;
  LumenColorPickerController& operator=(const LumenColorPickerController&) =
      delete;
  ~LumenColorPickerController() override;

  void ShowBubble(BrowserWindowInterface* browser,
                  views::View* anchor_view,
                  views::MenuAnchorPosition anchor_position);

  void StartPicking(BrowserWindowInterface* browser,
                    views::View* anchor_view,
                    views::MenuAnchorPosition anchor_position);

  // content::EyeDropperListener:
  void ColorSelected(SkColor color) override;
  void ColorSelectionCanceled() override;

 private:
  void FinishPicking(bool reopen_bubble);
  void OpenBubbleInternal();

  raw_ptr<BrowserWindowInterface> browser_ = nullptr;
  raw_ptr<views::View> anchor_view_ = nullptr;
  views::MenuAnchorPosition anchor_position_ =
      views::MenuAnchorPosition::kTopRight;
  std::unique_ptr<content::EyeDropper> eye_dropper_;
  std::unique_ptr<views::Widget> bubble_widget_;
  base::WeakPtrFactory<LumenColorPickerController> weak_factory_{this};
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_COLOR_PICKER_CONTROLLER_H_

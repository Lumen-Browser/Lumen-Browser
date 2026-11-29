// Copyright 2026 Lumen Browser Authors.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_COLOR_PICKER_SERVICE_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_COLOR_PICKER_SERVICE_H_

#include <string>
#include <vector>

#include "third_party/skia/include/core/SkColor.h"

class Profile;

namespace lumen {

// Color conversion, clipboard copy, and recent swatch persistence for the
// built-in Color Picker tool.
class LumenColorPickerService {
 public:
  static std::string FormatHex(SkColor color);
  static std::string FormatRgb(SkColor color);
  static std::string FormatHsl(SkColor color);

  static void CopyToClipboard(const std::string& text);

  static std::vector<SkColor> GetRecentColors(Profile* profile);
  static void RecordPickedColor(Profile* profile, SkColor color);
  static void ClearHistory(Profile* profile);
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_COLOR_PICKER_SERVICE_H_

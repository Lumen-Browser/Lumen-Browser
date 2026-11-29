// Copyright 2026 Lumen Browser Authors.

#include "chrome/browser/ui/kestrel_shell/lumen_color_picker_service.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "base/strings/string_number_conversions.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "ui/base/clipboard/clipboard_buffer.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/gfx/color_utils.h"

namespace lumen {

namespace {
constexpr size_t kMaxRecentColors = 12;
}  // namespace

// static
std::string LumenColorPickerService::FormatHex(SkColor color) {
  return base::StringPrintf("#%02X%02X%02X", SkColorGetR(color),
                            SkColorGetG(color), SkColorGetB(color));
}

// static
std::string LumenColorPickerService::FormatRgb(SkColor color) {
  return base::StringPrintf("rgb(%u, %u, %u)", SkColorGetR(color),
                            SkColorGetG(color), SkColorGetB(color));
}

// static
std::string LumenColorPickerService::FormatHsl(SkColor color) {
  color_utils::HSL hsl;
  color_utils::SkColorToHSL(color, &hsl);
  int h = static_cast<int>(std::lround(hsl.h * 360.0)) % 360;
  int s = static_cast<int>(std::lround(hsl.s * 100.0));
  int l = static_cast<int>(std::lround(hsl.l * 100.0));
  return base::StringPrintf("hsl(%d, %d%%, %d%%)", h, s, l);
}

// static
void LumenColorPickerService::CopyToClipboard(const std::string& text) {
  ui::ScopedClipboardWriter writer(ui::ClipboardBuffer::kCopyPaste);
  writer.WriteText(base::UTF8ToUTF16(text));
}

// static
std::vector<SkColor> LumenColorPickerService::GetRecentColors(
    Profile* profile) {
  std::vector<SkColor> colors;
  if (!profile || !profile->GetPrefs()) {
    return colors;
  }
  const base::ListValue& list =
      profile->GetPrefs()->GetList(prefs::kLumenColorPickerHistory);
  for (const base::Value& v : list) {
    if (const std::string* hex = v.GetIfString()) {
      uint32_t rgb = 0;
      if (hex->size() == 7 && (*hex)[0] == '#' &&
          base::HexStringToUInt(hex->substr(1), &rgb)) {
        colors.push_back(SkColorSetRGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF,
                                       rgb & 0xFF));
      }
    }
  }
  return colors;
}

// static
void LumenColorPickerService::RecordPickedColor(Profile* profile,
                                                SkColor color) {
  if (!profile || !profile->GetPrefs()) {
    return;
  }
  std::string hex = FormatHex(SkColorSetA(color, 0xFF));
  ScopedListPrefUpdate update(profile->GetPrefs(),
                              prefs::kLumenColorPickerHistory);
  base::ListValue& list = update.Get();
  list.EraseIf([&hex](const base::Value& v) {
    const std::string* s = v.GetIfString();
    return s && *s == hex;
  });
  list.Insert(list.begin(), base::Value(hex));
  while (list.size() > kMaxRecentColors) {
    list.erase(list.end() - 1);
  }
}

// static
void LumenColorPickerService::ClearHistory(Profile* profile) {
  if (!profile || !profile->GetPrefs()) {
    return;
  }
  profile->GetPrefs()->ClearPref(prefs::kLumenColorPickerHistory);
}

}  // namespace lumen

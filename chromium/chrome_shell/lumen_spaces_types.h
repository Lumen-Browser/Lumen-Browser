// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SPACES_TYPES_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SPACES_TYPES_H_

#include <optional>
#include <string>
#include <vector>

#include "base/time/time.h"
#include "base/values.h"
#include "components/tab_groups/tab_group_color.h"
#include "third_party/skia/include/core/SkColor.h"

namespace lumen {

struct LumenSpaceTab {
  LumenSpaceTab();
  LumenSpaceTab(const LumenSpaceTab&);
  LumenSpaceTab(LumenSpaceTab&&);
  LumenSpaceTab& operator=(const LumenSpaceTab&);
  LumenSpaceTab& operator=(LumenSpaceTab&&);
  ~LumenSpaceTab();

  bool operator==(const LumenSpaceTab&) const = default;

  base::DictValue ToDict() const;
  static std::optional<LumenSpaceTab> FromDict(const base::DictValue& dict);

  std::string url;
  std::u16string title;
  std::string favicon_url;
  bool is_pinned = false;
  std::optional<std::string> group_id;
  bool is_active = false;
};

struct LumenSpaceTabGroup {
  LumenSpaceTabGroup();
  LumenSpaceTabGroup(const LumenSpaceTabGroup&);
  LumenSpaceTabGroup(LumenSpaceTabGroup&&);
  LumenSpaceTabGroup& operator=(const LumenSpaceTabGroup&);
  LumenSpaceTabGroup& operator=(LumenSpaceTabGroup&&);
  ~LumenSpaceTabGroup();

  bool operator==(const LumenSpaceTabGroup&) const = default;

  base::DictValue ToDict() const;
  static std::optional<LumenSpaceTabGroup> FromDict(
      const base::DictValue& dict);

  std::string id;
  std::u16string title;
  std::u16string emoji;
  tab_groups::TabGroupColorId color = tab_groups::TabGroupColorId::kGrey;
  bool is_collapsed = false;
};

struct LumenSpaceTheme {
  enum class ColorScheme {
    kSystem = 0,
    kLight = 1,
    kDark = 2,
  };

  LumenSpaceTheme();
  LumenSpaceTheme(const LumenSpaceTheme&);
  LumenSpaceTheme(LumenSpaceTheme&&);
  LumenSpaceTheme& operator=(const LumenSpaceTheme&);
  LumenSpaceTheme& operator=(LumenSpaceTheme&&);
  ~LumenSpaceTheme();

  bool operator==(const LumenSpaceTheme&) const = default;

  base::DictValue ToDict() const;
  static LumenSpaceTheme FromDict(const base::DictValue& dict);

  std::optional<SkColor> seed_color;
  bool dynamic_theme_enabled = false;
  bool noise_enabled = false;
  ColorScheme color_scheme = ColorScheme::kSystem;
};

struct LumenSpaceSettings {
  LumenSpaceSettings();
  LumenSpaceSettings(const LumenSpaceSettings&);
  LumenSpaceSettings(LumenSpaceSettings&&);
  LumenSpaceSettings& operator=(const LumenSpaceSettings&);
  LumenSpaceSettings& operator=(LumenSpaceSettings&&);
  ~LumenSpaceSettings();

  bool operator==(const LumenSpaceSettings&) const = default;

  base::DictValue ToDict() const;
  static LumenSpaceSettings FromDict(const base::DictValue& dict);

  bool shields_enabled = true;
  double default_zoom_level = 0.0;
  std::string default_search_engine_keyword;
  bool mute_all_tabs = false;
};

enum class LumenSpaceLockMode {
  kNone = 0,
  kDeviceAuth = 1,
  kCustomPassword = 2,
};

struct LumenSpace {
  LumenSpace();
  LumenSpace(const LumenSpace&);
  LumenSpace(LumenSpace&&);
  LumenSpace& operator=(const LumenSpace&);
  LumenSpace& operator=(LumenSpace&&);
  ~LumenSpace();

  bool operator==(const LumenSpace&) const = default;

  base::DictValue ToDict() const;
  static std::optional<LumenSpace> FromDict(const base::DictValue& dict);

  std::string id;
  std::u16string name;
  std::u16string emoji;
  bool is_default = false;
  std::vector<LumenSpaceTabGroup> groups;
  std::vector<LumenSpaceTab> tabs;
  int active_tab_index = 0;
  LumenSpaceTheme theme;
  LumenSpaceSettings settings;
  LumenSpaceLockMode lock_mode = LumenSpaceLockMode::kNone;
  std::string password_salt;
  std::string password_hash;
  base::Time last_accessed;
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SPACES_TYPES_H_

// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/kestrel_shell/lumen_spaces_types.h"

#include <utility>

#include "base/strings/utf_string_conversions.h"

namespace lumen {

// --- LumenSpaceTab ---

LumenSpaceTab::LumenSpaceTab() = default;
LumenSpaceTab::LumenSpaceTab(const LumenSpaceTab&) = default;
LumenSpaceTab::LumenSpaceTab(LumenSpaceTab&&) = default;
LumenSpaceTab& LumenSpaceTab::operator=(const LumenSpaceTab&) = default;
LumenSpaceTab& LumenSpaceTab::operator=(LumenSpaceTab&&) = default;
LumenSpaceTab::~LumenSpaceTab() = default;

base::DictValue LumenSpaceTab::ToDict() const {
  base::DictValue dict;
  dict.Set("url", url);
  dict.Set("title", base::UTF16ToUTF8(title));
  if (!favicon_url.empty()) {
    dict.Set("favicon_url", favicon_url);
  }
  dict.Set("is_pinned", is_pinned);
  if (group_id.has_value()) {
    dict.Set("group_id", *group_id);
  }
  dict.Set("is_active", is_active);
  return dict;
}

// static
std::optional<LumenSpaceTab> LumenSpaceTab::FromDict(
    const base::DictValue& dict) {
  const std::string* url_str = dict.FindString("url");
  if (!url_str || url_str->empty()) {
    return std::nullopt;
  }
  LumenSpaceTab tab;
  tab.url = *url_str;
  if (const std::string* title_str = dict.FindString("title")) {
    tab.title = base::UTF8ToUTF16(*title_str);
  }
  if (const std::string* favicon_str = dict.FindString("favicon_url")) {
    tab.favicon_url = *favicon_str;
  }
  tab.is_pinned = dict.FindBool("is_pinned").value_or(false);
  if (const std::string* gid = dict.FindString("group_id")) {
    if (!gid->empty()) {
      tab.group_id = *gid;
    }
  }
  tab.is_active = dict.FindBool("is_active").value_or(false);
  return tab;
}

// --- LumenSpaceTabGroup ---

LumenSpaceTabGroup::LumenSpaceTabGroup() = default;
LumenSpaceTabGroup::LumenSpaceTabGroup(const LumenSpaceTabGroup&) = default;
LumenSpaceTabGroup::LumenSpaceTabGroup(LumenSpaceTabGroup&&) = default;
LumenSpaceTabGroup& LumenSpaceTabGroup::operator=(const LumenSpaceTabGroup&) =
    default;
LumenSpaceTabGroup& LumenSpaceTabGroup::operator=(LumenSpaceTabGroup&&) =
    default;
LumenSpaceTabGroup::~LumenSpaceTabGroup() = default;

base::DictValue LumenSpaceTabGroup::ToDict() const {
  base::DictValue dict;
  dict.Set("id", id);
  dict.Set("title", base::UTF16ToUTF8(title));
  if (!emoji.empty()) {
    dict.Set("emoji", base::UTF16ToUTF8(emoji));
  }
  dict.Set("color", static_cast<int>(color));
  dict.Set("is_collapsed", is_collapsed);
  return dict;
}

// static
std::optional<LumenSpaceTabGroup> LumenSpaceTabGroup::FromDict(
    const base::DictValue& dict) {
  const std::string* id_str = dict.FindString("id");
  if (!id_str || id_str->empty()) {
    return std::nullopt;
  }
  LumenSpaceTabGroup group;
  group.id = *id_str;
  if (const std::string* title_str = dict.FindString("title")) {
    group.title = base::UTF8ToUTF16(*title_str);
  }
  if (const std::string* emoji_str = dict.FindString("emoji")) {
    group.emoji = base::UTF8ToUTF16(*emoji_str);
  }
  if (std::optional<int> color_int = dict.FindInt("color")) {
    if (*color_int >= 0 &&
        *color_int < static_cast<int>(tab_groups::TabGroupColorId::kNumEntries)) {
      group.color = static_cast<tab_groups::TabGroupColorId>(*color_int);
    }
  }
  group.is_collapsed = dict.FindBool("is_collapsed").value_or(false);
  return group;
}

// --- LumenSpaceTheme ---

LumenSpaceTheme::LumenSpaceTheme() = default;
LumenSpaceTheme::LumenSpaceTheme(const LumenSpaceTheme&) = default;
LumenSpaceTheme::LumenSpaceTheme(LumenSpaceTheme&&) = default;
LumenSpaceTheme& LumenSpaceTheme::operator=(const LumenSpaceTheme&) = default;
LumenSpaceTheme& LumenSpaceTheme::operator=(LumenSpaceTheme&&) = default;
LumenSpaceTheme::~LumenSpaceTheme() = default;

base::DictValue LumenSpaceTheme::ToDict() const {
  base::DictValue dict;
  if (seed_color.has_value()) {
    dict.Set("seed_color", static_cast<int>(*seed_color));
  }
  dict.Set("dynamic_theme_enabled", dynamic_theme_enabled);
  dict.Set("noise_enabled", noise_enabled);
  dict.Set("color_scheme", static_cast<int>(color_scheme));
  return dict;
}

// static
LumenSpaceTheme LumenSpaceTheme::FromDict(const base::DictValue& dict) {
  LumenSpaceTheme theme;
  if (std::optional<int> color_int = dict.FindInt("seed_color")) {
    theme.seed_color = static_cast<SkColor>(*color_int);
  }
  theme.dynamic_theme_enabled =
      dict.FindBool("dynamic_theme_enabled").value_or(false);
  theme.noise_enabled = dict.FindBool("noise_enabled").value_or(false);
  if (std::optional<int> scheme_int = dict.FindInt("color_scheme")) {
    if (*scheme_int >= static_cast<int>(ColorScheme::kSystem) &&
        *scheme_int <= static_cast<int>(ColorScheme::kDark)) {
      theme.color_scheme = static_cast<ColorScheme>(*scheme_int);
    }
  }
  return theme;
}

// --- LumenSpaceSettings ---

LumenSpaceSettings::LumenSpaceSettings() = default;
LumenSpaceSettings::LumenSpaceSettings(const LumenSpaceSettings&) = default;
LumenSpaceSettings::LumenSpaceSettings(LumenSpaceSettings&&) = default;
LumenSpaceSettings& LumenSpaceSettings::operator=(const LumenSpaceSettings&) =
    default;
LumenSpaceSettings& LumenSpaceSettings::operator=(LumenSpaceSettings&&) =
    default;
LumenSpaceSettings::~LumenSpaceSettings() = default;

base::DictValue LumenSpaceSettings::ToDict() const {
  base::DictValue dict;
  dict.Set("shields_enabled", shields_enabled);
  dict.Set("default_zoom_level", default_zoom_level);
  if (!default_search_engine_keyword.empty()) {
    dict.Set("default_search_engine_keyword", default_search_engine_keyword);
  }
  dict.Set("mute_all_tabs", mute_all_tabs);
  return dict;
}

// static
LumenSpaceSettings LumenSpaceSettings::FromDict(const base::DictValue& dict) {
  LumenSpaceSettings settings;
  settings.shields_enabled = dict.FindBool("shields_enabled").value_or(true);
  settings.default_zoom_level =
      dict.FindDouble("default_zoom_level").value_or(0.0);
  if (const std::string* keyword =
          dict.FindString("default_search_engine_keyword")) {
    settings.default_search_engine_keyword = *keyword;
  }
  settings.mute_all_tabs = dict.FindBool("mute_all_tabs").value_or(false);
  return settings;
}

// --- LumenSpace ---

LumenSpace::LumenSpace() = default;
LumenSpace::LumenSpace(const LumenSpace&) = default;
LumenSpace::LumenSpace(LumenSpace&&) = default;
LumenSpace& LumenSpace::operator=(const LumenSpace&) = default;
LumenSpace& LumenSpace::operator=(LumenSpace&&) = default;
LumenSpace::~LumenSpace() = default;

base::DictValue LumenSpace::ToDict() const {
  base::DictValue dict;
  dict.Set("id", id);
  dict.Set("name", base::UTF16ToUTF8(name));
  if (!emoji.empty()) {
    dict.Set("emoji", base::UTF16ToUTF8(emoji));
  }
  dict.Set("is_default", is_default);

  base::ListValue group_list;
  for (const auto& group : groups) {
    group_list.Append(group.ToDict());
  }
  dict.Set("groups", std::move(group_list));

  base::ListValue tab_list;
  for (const auto& tab : tabs) {
    tab_list.Append(tab.ToDict());
  }
  dict.Set("tabs", std::move(tab_list));

  dict.Set("active_tab_index", active_tab_index);
  dict.Set("theme", theme.ToDict());
  dict.Set("settings", settings.ToDict());
  if (lock_mode != LumenSpaceLockMode::kNone) {
    dict.Set("lock_mode", static_cast<int>(lock_mode));
  }
  if (!password_salt.empty()) {
    dict.Set("password_salt", password_salt);
  }
  if (!password_hash.empty()) {
    dict.Set("password_hash", password_hash);
  }
  if (!last_accessed.is_null()) {
    dict.Set("last_accessed_us",
             static_cast<double>(
                 last_accessed.ToDeltaSinceWindowsEpoch().InMicroseconds()));
  }
  return dict;
}

// static
std::optional<LumenSpace> LumenSpace::FromDict(const base::DictValue& dict) {
  const std::string* id_str = dict.FindString("id");
  if (!id_str || id_str->empty()) {
    return std::nullopt;
  }
  LumenSpace space;
  space.id = *id_str;
  if (const std::string* name_str = dict.FindString("name")) {
    space.name = base::UTF8ToUTF16(*name_str);
  }
  if (const std::string* emoji_str = dict.FindString("emoji")) {
    space.emoji = base::UTF8ToUTF16(*emoji_str);
  }
  space.is_default = dict.FindBool("is_default").value_or(false);

  if (const base::ListValue* group_list = dict.FindList("groups")) {
    for (const auto& item : *group_list) {
      if (const base::DictValue* gdict = item.GetIfDict()) {
        if (auto group = LumenSpaceTabGroup::FromDict(*gdict)) {
          space.groups.push_back(std::move(*group));
        }
      }
    }
  }

  if (const base::ListValue* tab_list = dict.FindList("tabs")) {
    for (const auto& item : *tab_list) {
      if (const base::DictValue* tdict = item.GetIfDict()) {
        if (auto tab = LumenSpaceTab::FromDict(*tdict)) {
          space.tabs.push_back(std::move(*tab));
        }
      }
    }
  }

  space.active_tab_index = dict.FindInt("active_tab_index").value_or(0);
  if (const base::DictValue* theme_dict = dict.FindDict("theme")) {
    space.theme = LumenSpaceTheme::FromDict(*theme_dict);
  }
  if (const base::DictValue* settings_dict = dict.FindDict("settings")) {
    space.settings = LumenSpaceSettings::FromDict(*settings_dict);
  }
  if (std::optional<int> lm = dict.FindInt("lock_mode")) {
    if (*lm >= static_cast<int>(LumenSpaceLockMode::kNone) &&
        *lm <= static_cast<int>(LumenSpaceLockMode::kCustomPassword)) {
      space.lock_mode = static_cast<LumenSpaceLockMode>(*lm);
    }
  }
  if (const std::string* salt = dict.FindString("password_salt")) {
    space.password_salt = *salt;
  }
  if (const std::string* hash = dict.FindString("password_hash")) {
    space.password_hash = *hash;
  }
  if (std::optional<double> us = dict.FindDouble("last_accessed_us")) {
    space.last_accessed = base::Time::FromDeltaSinceWindowsEpoch(
        base::Microseconds(static_cast<int64_t>(*us)));
  }
  return space;
}

}  // namespace lumen

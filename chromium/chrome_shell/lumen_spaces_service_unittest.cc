// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/kestrel_shell/lumen_adblock_service.h"
#include "chrome/browser/ui/kestrel_shell/lumen_spaces_service.h"

#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/test/task_environment.h"
#include "chrome/browser/ui/kestrel_shell/lumen_spaces_types.h"
#include "components/tab_groups/tab_group_color.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkColor.h"

namespace lumen {

namespace {

class TestObserver : public LumenSpacesService::Observer {
 public:
  void OnSpacesChanged() override { ++spaces_changed_count; }
  void OnSpaceUpdated(const std::string& space_id) override {
    ++space_updated_count;
    last_updated_id = space_id;
  }

  int spaces_changed_count = 0;
  int space_updated_count = 0;
  std::string last_updated_id;
};

}  // namespace

class LumenSpacesServiceTest : public testing::Test {
 protected:
  void SetUp() override { ASSERT_TRUE(temp_dir_.CreateUniqueTempDir()); }

  base::FilePath StoragePath() const {
    return temp_dir_.GetPath().Append(FILE_PATH_LITERAL("LumenSpaces.json"));
  }

  base::test::TaskEnvironment task_environment_;
  base::ScopedTempDir temp_dir_;
};

TEST_F(LumenSpacesServiceTest, InitializesDefaultPersonalSpace) {
  LumenSpacesService service(StoragePath());
  ASSERT_EQ(service.spaces().size(), 1u);
  const LumenSpace* def = service.GetDefaultSpace();
  ASSERT_NE(def, nullptr);
  EXPECT_EQ(def->name, u"Personal");
  EXPECT_EQ(def->emoji, u"🏠");
  EXPECT_TRUE(def->is_default);
  EXPECT_EQ(service.last_active_space_id(), def->id);
}

TEST_F(LumenSpacesServiceTest, CreateRenameReorderAndDeleteSpaces) {
  LumenSpacesService service(StoragePath());
  TestObserver observer;
  service.AddObserver(&observer);

  const std::string personal_id = service.spaces()[0].id;
  const std::string work_id = service.CreateSpace(u"Work", u"💼").id;
  const std::string school_id = service.CreateSpace(u"School", u"🎓").id;

  EXPECT_EQ(service.spaces().size(), 3u);
  EXPECT_EQ(observer.spaces_changed_count, 2);

  EXPECT_TRUE(service.RenameSpace(work_id, u"Office", u"🏢"));
  EXPECT_EQ(service.GetSpaceById(work_id)->name, u"Office");
  EXPECT_EQ(service.GetSpaceById(work_id)->emoji, u"🏢");
  EXPECT_EQ(observer.last_updated_id, work_id);

  EXPECT_TRUE(service.ReorderSpace(school_id, 0));
  EXPECT_EQ(service.spaces()[0].id, school_id);
  EXPECT_EQ(service.spaces()[1].id, personal_id);
  EXPECT_EQ(service.spaces()[2].id, work_id);

  // Deleting non-default space succeeds.
  EXPECT_TRUE(service.DeleteSpace(work_id));
  EXPECT_EQ(service.spaces().size(), 2u);
  EXPECT_EQ(service.GetSpaceById(work_id), nullptr);

  // Deleting default space promotes another space to default.
  service.SetLastActiveSpaceId(personal_id);
  EXPECT_TRUE(service.DeleteSpace(personal_id));
  EXPECT_EQ(service.spaces().size(), 1u);
  EXPECT_TRUE(service.spaces()[0].is_default);
  EXPECT_EQ(service.last_active_space_id(), school_id);

  // Guard: cannot delete the last remaining space.
  EXPECT_FALSE(service.DeleteSpace(school_id));
  EXPECT_EQ(service.spaces().size(), 1u);

  service.RemoveObserver(&observer);
}

TEST_F(LumenSpacesServiceTest, PersistsTabsGroupsThemesAndSettingsAcrossReload) {
  std::string work_id;
  {
    LumenSpacesService service(StoragePath());
    work_id = service.CreateSpace(u"Work", u"💼").id;
    service.SetLastActiveSpaceId(work_id);

    LumenSpaceTabGroup group;
    group.id = "grp-1";
    group.title = u"Docs";
    group.emoji = u"📖";
    group.color = tab_groups::TabGroupColorId::kBlue;
    group.is_collapsed = true;

    LumenSpaceTab tab1;
    tab1.url = "https://example.com";
    tab1.title = u"Example";
    tab1.favicon_url = "https://example.com/favicon.ico";
    tab1.is_pinned = true;

    LumenSpaceTab tab2;
    tab2.url = "https://chromium.org";
    tab2.title = u"Chromium";
    tab2.group_id = "grp-1";
    tab2.is_active = true;

    EXPECT_TRUE(
        service.UpdateSpaceTabs(work_id, {tab1, tab2}, {group}, /*active=*/1));

    LumenSpaceTheme theme;
    theme.seed_color = SkColorSetRGB(0x3B, 0x82, 0xF6);
    theme.dynamic_theme_enabled = true;
    theme.noise_enabled = true;
    theme.color_scheme = LumenSpaceTheme::ColorScheme::kDark;
    EXPECT_TRUE(service.UpdateSpaceTheme(work_id, theme));

    LumenSpaceSettings settings;
    settings.shields_enabled = false;
    settings.default_zoom_level = 1.25;
    settings.default_search_engine_keyword = "ddg";
    settings.mute_all_tabs = true;
    EXPECT_TRUE(service.UpdateSpaceSettings(work_id, settings));

    service.FlushNow();
  }

  // Reload from disk in a fresh service instance.
  LumenSpacesService reloaded(StoragePath());
  EXPECT_EQ(reloaded.spaces().size(), 2u);
  EXPECT_EQ(reloaded.last_active_space_id(), work_id);

  const LumenSpace* work = reloaded.GetSpaceById(work_id);
  ASSERT_NE(work, nullptr);
  EXPECT_EQ(work->name, u"Work");
  EXPECT_EQ(work->emoji, u"💼");
  EXPECT_EQ(work->active_tab_index, 1);

  ASSERT_EQ(work->groups.size(), 1u);
  EXPECT_EQ(work->groups[0].title, u"Docs");
  EXPECT_EQ(work->groups[0].emoji, u"📖");
  EXPECT_EQ(work->groups[0].color, tab_groups::TabGroupColorId::kBlue);
  EXPECT_TRUE(work->groups[0].is_collapsed);

  ASSERT_EQ(work->tabs.size(), 2u);
  EXPECT_EQ(work->tabs[0].url, "https://example.com");
  EXPECT_TRUE(work->tabs[0].is_pinned);
  EXPECT_EQ(work->tabs[1].url, "https://chromium.org");
  EXPECT_EQ(work->tabs[1].group_id, std::optional<std::string>("grp-1"));
  EXPECT_TRUE(work->tabs[1].is_active);

  EXPECT_EQ(work->theme.seed_color, SkColorSetRGB(0x3B, 0x82, 0xF6));
  EXPECT_TRUE(work->theme.dynamic_theme_enabled);
  EXPECT_TRUE(work->theme.noise_enabled);
  EXPECT_EQ(work->theme.color_scheme, LumenSpaceTheme::ColorScheme::kDark);

  EXPECT_FALSE(work->settings.shields_enabled);
  EXPECT_DOUBLE_EQ(work->settings.default_zoom_level, 1.25);
  EXPECT_EQ(work->settings.default_search_engine_keyword, "ddg");
  EXPECT_TRUE(work->settings.mute_all_tabs);
}

TEST_F(LumenSpacesServiceTest, RecoversFromCorruptJsonFile) {
  ASSERT_TRUE(base::WriteFile(StoragePath(), "{not valid json!!!"));
  LumenSpacesService service(StoragePath());
  ASSERT_EQ(service.spaces().size(), 1u);
  EXPECT_EQ(service.spaces()[0].name, u"Personal");
}

TEST_F(LumenSpacesServiceTest, NullForNullProfile) {
  EXPECT_EQ(LumenSpacesService::GetForProfile(nullptr), nullptr);
}

TEST_F(LumenSpacesServiceTest, AdblockSpaceShieldsOverride) {
  auto holder = base::MakeRefCounted<AdblockSnapshotHolder>();
  const GURL url("https://example.com/page");

  EXPECT_TRUE(holder->Get().IsSiteEnabled(url));
  EXPECT_EQ(holder->Get().EffectiveLevelFor(url), AdblockLevel::kModerate);

  holder->SetSpaceShieldsEnabled(false);
  EXPECT_FALSE(holder->Get().IsSiteEnabled(url));
  EXPECT_EQ(holder->Get().EffectiveLevelFor(url), AdblockLevel::kNoRestriction);

  holder->SetSpaceShieldsEnabled(true);
  EXPECT_TRUE(holder->Get().IsSiteEnabled(url));
  EXPECT_EQ(holder->Get().EffectiveLevelFor(url), AdblockLevel::kModerate);
}

TEST_F(LumenSpacesServiceTest, InvalidTabGroupColorFallsBackToGrey) {
  base::DictValue group_dict;
  group_dict.Set("id", "g1");
  group_dict.Set("title", "Work");
  group_dict.Set("color", 999);
  auto group = LumenSpaceTabGroup::FromDict(group_dict);
  ASSERT_TRUE(group.has_value());
  EXPECT_EQ(group->color, tab_groups::TabGroupColorId::kGrey);

  group_dict.Set("color", -5);
  auto neg_group = LumenSpaceTabGroup::FromDict(group_dict);
  ASSERT_TRUE(neg_group.has_value());
  EXPECT_EQ(neg_group->color, tab_groups::TabGroupColorId::kGrey);
}

TEST_F(LumenSpacesServiceTest, PinnedTabsAndMultipleGroupsRoundTrip) {
  std::string space_id;
  {
    LumenSpacesService service(StoragePath());
    const LumenSpace& s = service.CreateSpace(u"School", u"🎓");
    space_id = s.id;

    LumenSpaceTabGroup g1;
    g1.id = "g1";
    g1.title = u"Math";
    g1.emoji = u"📐";
    g1.color = tab_groups::TabGroupColorId::kGreen;
    g1.is_collapsed = false;

    LumenSpaceTabGroup g2;
    g2.id = "g2";
    g2.title = u"History";
    g2.emoji = u"🏛️";
    g2.color = tab_groups::TabGroupColorId::kPurple;
    g2.is_collapsed = true;

    LumenSpaceTab t1;
    t1.url = "https://mail.example.com";
    t1.title = u"Mail";
    t1.is_pinned = true;

    LumenSpaceTab t2;
    t2.url = "https://math.example.com";
    t2.title = u"Calculus";
    t2.group_id = "g1";

    LumenSpaceTab t3;
    t3.url = "https://history.example.com";
    t3.title = u"World History";
    t3.group_id = "g2";
    t3.is_active = true;

    EXPECT_TRUE(service.UpdateSpaceTabs(space_id, {t1, t2, t3}, {g1, g2}, 2));
    service.FlushNow();
  }

  LumenSpacesService reloaded(StoragePath());
  const LumenSpace* school = reloaded.GetSpaceById(space_id);
  ASSERT_NE(school, nullptr);
  ASSERT_EQ(school->tabs.size(), 3u);
  ASSERT_EQ(school->groups.size(), 2u);
  EXPECT_EQ(school->active_tab_index, 2);
  EXPECT_TRUE(school->tabs[0].is_pinned);
  EXPECT_EQ(school->tabs[1].group_id, std::optional<std::string>("g1"));
  EXPECT_EQ(school->tabs[2].group_id, std::optional<std::string>("g2"));
  EXPECT_EQ(school->groups[0].color, tab_groups::TabGroupColorId::kGreen);
  EXPECT_FALSE(school->groups[0].is_collapsed);
  EXPECT_EQ(school->groups[1].color, tab_groups::TabGroupColorId::kPurple);
  EXPECT_TRUE(school->groups[1].is_collapsed);
}

TEST_F(LumenSpacesServiceTest, ReorderClampAndDeleteDefaultPromotesNext) {
  LumenSpacesService service(StoragePath());
  const std::string personal_id = service.spaces()[0].id;
  const std::string work_id = service.CreateSpace(u"Work", u"💼").id;

  // Out-of-bounds reorder is rejected safely.
  EXPECT_FALSE(service.ReorderSpace(personal_id, 999));
  EXPECT_TRUE(service.ReorderSpace(personal_id, 1));
  EXPECT_EQ(service.spaces()[0].id, work_id);
  EXPECT_EQ(service.spaces()[1].id, personal_id);

  // Deleting default space promotes the remaining space to default.
  EXPECT_TRUE(service.DeleteSpace(personal_id));
  ASSERT_EQ(service.spaces().size(), 1u);
  EXPECT_EQ(service.spaces()[0].id, work_id);
  EXPECT_TRUE(service.spaces()[0].is_default);
  EXPECT_FALSE(service.DeleteSpace(work_id));
}

TEST_F(LumenSpacesServiceTest, DefaultSpaceDoesNotPersistTabs) {
  std::string personal_id;
  {
    LumenSpacesService service(StoragePath());
    personal_id = service.spaces()[0].id;
    EXPECT_TRUE(service.spaces()[0].is_default);

    LumenSpaceTab t;
    t.url = "https://example.com";
    t.title = u"Example";
    EXPECT_TRUE(service.UpdateSpaceTabs(personal_id, {t}, {}, 0));
    EXPECT_TRUE(service.spaces()[0].tabs.empty());
    service.FlushNow();
  }

  LumenSpacesService reloaded(StoragePath());
  const LumenSpace* personal = reloaded.GetSpaceById(personal_id);
  ASSERT_NE(personal, nullptr);
  EXPECT_TRUE(personal->tabs.empty());
}

}  // namespace lumen

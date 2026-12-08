// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/kestrel_shell/lumen_spaces_service.h"

#include <algorithm>
#include <utility>

#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "chrome/browser/profiles/profile.h"

namespace lumen {

namespace {

const void* const kLumenSpacesServiceKey = &kLumenSpacesServiceKey;
constexpr base::FilePath::CharType kStorageFileName[] =
    FILE_PATH_LITERAL("LumenSpaces.json");
constexpr base::TimeDelta kSaveDebounceDelay = base::Milliseconds(300);

void WriteJsonToFile(const base::FilePath& path, const std::string& json) {
  base::ImportantFileWriter::WriteFileAtomically(path, json);
}

}  // namespace

// static
LumenSpacesService* LumenSpacesService::GetForProfile(Profile* profile) {
  if (!profile || profile->IsOffTheRecord() || profile->IsSystemProfile()) {
    return nullptr;
  }
  auto* existing = static_cast<LumenSpacesService*>(
      profile->GetUserData(kLumenSpacesServiceKey));
  if (existing) {
    return existing;
  }
  auto service = std::make_unique<LumenSpacesService>(
      profile->GetPath().Append(kStorageFileName));
  auto* raw = service.get();
  profile->SetUserData(kLumenSpacesServiceKey, std::move(service));
  return raw;
}

LumenSpacesService::LumenSpacesService(const base::FilePath& storage_path)
    : storage_path_(storage_path),
      file_task_runner_(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::BEST_EFFORT,
           base::TaskShutdownBehavior::BLOCK_SHUTDOWN})) {
  LoadFromDisk();
  EnsureDefaultSpace();
}

LumenSpacesService::~LumenSpacesService() {
  FlushNow();
}

void LumenSpacesService::AddObserver(Observer* observer) {
  observers_.AddObserver(observer);
}

void LumenSpacesService::RemoveObserver(Observer* observer) {
  observers_.RemoveObserver(observer);
}

const LumenSpace* LumenSpacesService::GetSpaceById(
    const std::string& id) const {
  for (const auto& space : spaces_) {
    if (space.id == id) {
      return &space;
    }
  }
  return nullptr;
}

const LumenSpace* LumenSpacesService::GetDefaultSpace() const {
  for (const auto& space : spaces_) {
    if (space.is_default) {
      return &space;
    }
  }
  return spaces_.empty() ? nullptr : &spaces_.front();
}

void LumenSpacesService::SetLastActiveSpaceId(const std::string& space_id) {
  if (last_active_space_id_ == space_id || !GetSpaceById(space_id)) {
    return;
  }
  last_active_space_id_ = space_id;
  if (LumenSpace* space = FindMutableSpace(space_id)) {
    space->last_accessed = base::Time::Now();
  }
  ScheduleSave();
}

const LumenSpace& LumenSpacesService::CreateSpace(const std::u16string& name,
                                                  const std::u16string& emoji) {
  LumenSpace space;
  space.id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  space.name = name.empty() ? u"New Space" : name;
  space.emoji = emoji;
  space.is_default = spaces_.empty();
  space.last_accessed = base::Time::Now();
  spaces_.push_back(std::move(space));
  if (last_active_space_id_.empty()) {
    last_active_space_id_ = spaces_.back().id;
  }
  ScheduleSave();
  for (auto& observer : observers_) {
    observer.OnSpacesChanged();
  }
  return spaces_.back();
}

bool LumenSpacesService::RenameSpace(const std::string& space_id,
                                     const std::u16string& name,
                                     const std::u16string& emoji) {
  LumenSpace* space = FindMutableSpace(space_id);
  if (!space) {
    return false;
  }
  if (!name.empty()) {
    space->name = name;
  }
  space->emoji = emoji;
  ScheduleSave();
  for (auto& observer : observers_) {
    observer.OnSpaceUpdated(space_id);
  }
  return true;
}

bool LumenSpacesService::DeleteSpace(const std::string& space_id) {
  if (spaces_.size() <= 1) {
    return false;
  }
  auto it = std::ranges::find_if(
      spaces_, [&](const LumenSpace& s) { return s.id == space_id; });
  if (it == spaces_.end()) {
    return false;
  }
  const bool was_default = it->is_default;
  spaces_.erase(it);

  if (was_default && !spaces_.empty()) {
    spaces_.front().is_default = true;
  }
  if (last_active_space_id_ == space_id && !spaces_.empty()) {
    last_active_space_id_ = GetDefaultSpace()->id;
  }

  ScheduleSave();
  for (auto& observer : observers_) {
    observer.OnSpacesChanged();
  }
  return true;
}

bool LumenSpacesService::ReorderSpace(const std::string& space_id,
                                      size_t new_index) {
  auto it = std::ranges::find_if(
      spaces_, [&](const LumenSpace& s) { return s.id == space_id; });
  if (it == spaces_.end() || new_index >= spaces_.size()) {
    return false;
  }
  size_t old_index = static_cast<size_t>(std::distance(spaces_.begin(), it));
  if (old_index == new_index) {
    return true;
  }
  LumenSpace moved = std::move(*it);
  spaces_.erase(it);
  spaces_.insert(spaces_.begin() + new_index, std::move(moved));
  ScheduleSave();
  for (auto& observer : observers_) {
    observer.OnSpacesChanged();
  }
  return true;
}

bool LumenSpacesService::UpdateSpaceTabs(
    const std::string& space_id,
    std::vector<LumenSpaceTab> tabs,
    std::vector<LumenSpaceTabGroup> groups,
    int active_tab_index) {
  LumenSpace* space = FindMutableSpace(space_id);
  if (!space) {
    return false;
  }
  if (space->is_default) {
    // Default space follows Chromium's built-in startup preferences and never
    // persists its tabs in LumenSpaces.json.
    space->tabs.clear();
    space->groups.clear();
    space->active_tab_index = 0;
    return true;
  }
  space->tabs = std::move(tabs);
  space->groups = std::move(groups);
  if (space->tabs.empty()) {
    space->active_tab_index = 0;
  } else {
    space->active_tab_index =
        std::clamp(active_tab_index, 0, static_cast<int>(space->tabs.size()) - 1);
  }
  space->last_accessed = base::Time::Now();
  ScheduleSave();
  for (auto& observer : observers_) {
    observer.OnSpaceUpdated(space_id);
  }
  return true;
}

bool LumenSpacesService::UpdateSpaceTheme(const std::string& space_id,
                                          const LumenSpaceTheme& theme) {
  LumenSpace* space = FindMutableSpace(space_id);
  if (!space) {
    return false;
  }
  space->theme = theme;
  ScheduleSave();
  for (auto& observer : observers_) {
    observer.OnSpaceUpdated(space_id);
  }
  return true;
}

bool LumenSpacesService::UpdateSpaceSettings(
    const std::string& space_id,
    const LumenSpaceSettings& settings) {
  LumenSpace* space = FindMutableSpace(space_id);
  if (!space) {
    return false;
  }
  space->settings = settings;
  ScheduleSave();
  for (auto& observer : observers_) {
    observer.OnSpaceUpdated(space_id);
  }
  return true;
}

bool LumenSpacesService::UpdateSpaceLock(const std::string& space_id,
                                           LumenSpaceLockMode lock_mode,
                                           const std::string& password_salt,
                                           const std::string& password_hash) {
  LumenSpace* space = FindMutableSpace(space_id);
  if (!space) {
    return false;
  }
  space->lock_mode = lock_mode;
  space->password_salt = password_salt;
  space->password_hash = password_hash;
  ScheduleSave();
  for (auto& observer : observers_) {
    observer.OnSpaceUpdated(space_id);
  }
  return true;
}

void LumenSpacesService::UpsertSpaceFromSync(LumenSpace space) {
  if (space.id.empty()) {
    return;
  }
  const std::string space_id = space.id;
  auto it = std::ranges::find_if(
      spaces_, [&](const LumenSpace& s) { return s.id == space_id; });
  if (it != spaces_.end()) {
    *it = std::move(space);
    ScheduleSave();
    for (auto& observer : observers_) {
      observer.OnSpaceUpdated(space_id);
      observer.OnSpacesChanged();
    }
    return;
  }

  // If this is a fresh profile that only has the auto-generated default space
  // with no tabs, and we're syncing a default space from another device,
  // avoid duplicate default flags.
  if (space.is_default) {
    for (auto& existing : spaces_) {
      existing.is_default = false;
    }
  }
  spaces_.push_back(std::move(space));
  ScheduleSave();
  for (auto& observer : observers_) {
    observer.OnSpacesChanged();
  }
}

void LumenSpacesService::DeleteSpaceFromSync(const std::string& space_id) {
  DeleteSpace(space_id);
}

void LumenSpacesService::FlushNow() {
  save_timer_.Stop();
  if (!dirty_) {
    return;
  }
  dirty_ = false;
  if (!storage_path_.empty()) {
    WriteJsonToFile(storage_path_, SerializeToJson());
  }
}

void LumenSpacesService::LoadFromDisk() {
  if (storage_path_.empty() || !base::PathExists(storage_path_)) {
    return;
  }
  std::string contents;
  if (!base::ReadFileToString(storage_path_, &contents) || contents.empty()) {
    return;
  }
  std::optional<base::DictValue> root =
      base::JSONReader::ReadDict(contents, base::JSON_PARSE_CHROMIUM_EXTENSIONS);
  if (!root) {
    return;
  }
  if (const std::string* active_id = root->FindString("last_active_space_id")) {
    last_active_space_id_ = *active_id;
  }
  if (const base::ListValue* space_list = root->FindList("spaces")) {
    for (const auto& item : *space_list) {
      if (const base::DictValue* sdict = item.GetIfDict()) {
        if (auto space = LumenSpace::FromDict(*sdict)) {
          if (space->is_default) {
            space->tabs.clear();
            space->groups.clear();
            space->active_tab_index = 0;
          }
          spaces_.push_back(std::move(*space));
        }
      }
    }
  }
}

void LumenSpacesService::EnsureDefaultSpace() {
  if (spaces_.empty()) {
    LumenSpace personal;
    personal.id = base::Uuid::GenerateRandomV4().AsLowercaseString();
    personal.name = u"Personal";
    personal.emoji = u"🏠";
    personal.is_default = true;
    personal.last_accessed = base::Time::Now();
    spaces_.push_back(std::move(personal));
    last_active_space_id_ = spaces_.front().id;
    ScheduleSave();
    return;
  }
  const bool has_default = std::ranges::any_of(
      spaces_, [](const LumenSpace& s) { return s.is_default; });
  if (!has_default) {
    spaces_.front().is_default = true;
    ScheduleSave();
  }
  if (last_active_space_id_.empty() || !GetSpaceById(last_active_space_id_)) {
    last_active_space_id_ = GetDefaultSpace()->id;
    ScheduleSave();
  }
}

LumenSpace* LumenSpacesService::FindMutableSpace(const std::string& space_id) {
  for (auto& space : spaces_) {
    if (space.id == space_id) {
      return &space;
    }
  }
  return nullptr;
}

std::string LumenSpacesService::SerializeToJson() const {
  base::DictValue root;
  root.Set("version", 1);
  root.Set("last_active_space_id", last_active_space_id_);
  base::ListValue space_list;
  for (const auto& space : spaces_) {
    space_list.Append(space.ToDict());
  }
  root.Set("spaces", std::move(space_list));
  std::string json;
  base::JSONWriter::WriteWithOptions(
      root, base::JSONWriter::OPTIONS_PRETTY_PRINT, &json);
  return json;
}

void LumenSpacesService::ScheduleSave() {
  dirty_ = true;
  if (storage_path_.empty()) {
    return;
  }
  if (!save_timer_.IsRunning()) {
    save_timer_.Start(FROM_HERE, kSaveDebounceDelay, this,
                      &LumenSpacesService::WriteToDiskAsync);
  }
}

void LumenSpacesService::WriteToDiskAsync() {
  if (!dirty_ || storage_path_.empty()) {
    return;
  }
  dirty_ = false;
  file_task_runner_->PostTask(
      FROM_HERE,
      base::BindOnce(&WriteJsonToFile, storage_path_, SerializeToJson()));
}

}  // namespace lumen

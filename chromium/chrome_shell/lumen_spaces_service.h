// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SPACES_SERVICE_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SPACES_SERVICE_H_

#include <memory>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "base/supports_user_data.h"
#include "base/task/sequenced_task_runner.h"
#include "base/timer/timer.h"
#include "chrome/browser/ui/kestrel_shell/lumen_spaces_types.h"

class Profile;

namespace lumen {

// Per-profile service managing Lumen Spaces (work, school, personal, etc.),
// including their tabs, tab groups, themes, settings, and atomic disk
// persistence (<ProfilePath>/LumenSpaces.json).
class LumenSpacesService : public base::SupportsUserData::Data {
 public:
  class Observer : public base::CheckedObserver {
   public:
    virtual void OnSpacesChanged() {}
    virtual void OnSpaceUpdated(const std::string& space_id) {}
  };

  // Returns the LumenSpacesService for |profile|, or nullptr for off-the-record
  // (Incognito / Guest / Private Space) and system profiles.
  static LumenSpacesService* GetForProfile(Profile* profile);

  explicit LumenSpacesService(const base::FilePath& storage_path);
  LumenSpacesService(const LumenSpacesService&) = delete;
  LumenSpacesService& operator=(const LumenSpacesService&) = delete;
  ~LumenSpacesService() override;

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

  const std::vector<LumenSpace>& spaces() const { return spaces_; }
  const LumenSpace* GetSpaceById(const std::string& id) const;
  const LumenSpace* GetDefaultSpace() const;
  const std::string& last_active_space_id() const {
    return last_active_space_id_;
  }

  void SetLastActiveSpaceId(const std::string& space_id);

  // Space lifecycle mutations.
  const LumenSpace& CreateSpace(const std::u16string& name,
                                const std::u16string& emoji = u"");
  bool RenameSpace(const std::string& space_id,
                   const std::u16string& name,
                   const std::u16string& emoji);
  // Deletes |space_id|. Returns false if |space_id| is not found or is the last
  // remaining space.
  bool DeleteSpace(const std::string& space_id);
  bool ReorderSpace(const std::string& space_id, size_t new_index);

  // Per-space state mutations.
  bool UpdateSpaceTabs(const std::string& space_id,
                       std::vector<LumenSpaceTab> tabs,
                       std::vector<LumenSpaceTabGroup> groups,
                       int active_tab_index);
  bool UpdateSpaceTheme(const std::string& space_id,
                        const LumenSpaceTheme& theme);
  bool UpdateSpaceSettings(const std::string& space_id,
                           const LumenSpaceSettings& settings);
  bool UpdateSpaceLock(const std::string& space_id,
                       LumenSpaceLockMode lock_mode,
                       const std::string& password_salt,
                       const std::string& password_hash);

  // Sync integration: upserts or deletes a space received from Lumen Sync.
  void UpsertSpaceFromSync(LumenSpace space);
  void DeleteSpaceFromSync(const std::string& space_id);

  // Immediately writes any pending changes to disk synchronously.
  void FlushNow();

 private:
  void LoadFromDisk();
  void EnsureDefaultSpace();
  LumenSpace* FindMutableSpace(const std::string& space_id);
  std::string SerializeToJson() const;
  void ScheduleSave();
  void WriteToDiskAsync();

  const base::FilePath storage_path_;
  scoped_refptr<base::SequencedTaskRunner> file_task_runner_;
  std::vector<LumenSpace> spaces_;
  std::string last_active_space_id_;
  bool dirty_ = false;
  base::OneShotTimer save_timer_;
  base::ObserverList<Observer> observers_;
  base::WeakPtrFactory<LumenSpacesService> weak_factory_{this};
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_SPACES_SERVICE_H_

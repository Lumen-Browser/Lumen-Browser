// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_ADBLOCK_SERVICE_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_ADBLOCK_SERVICE_H_

#include <cstdint>
#include <list>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/memory/ref_counted.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/supports_user_data.h"
#include "base/synchronization/lock.h"
#include "chrome/browser/ui/kestrel_shell/lumen_adblock_engine.h"
#include "components/prefs/pref_change_registrar.h"
#include "url/gurl.h"

class Profile;

namespace network {
class SimpleURLLoader;
}

namespace lumen {

struct AdblockStats {
  int64_t total_blocked = 0;
  int64_t ads_blocked = 0;
  int64_t trackers_blocked = 0;
  int64_t params_stripped = 0;
};

// Thread-safe snapshot used by URLLoaderThrottles on IO/worker threads.
struct AdblockSnapshot {
  scoped_refptr<const LumenAdblockEngine> engine;
  AdblockLevel global_level = AdblockLevel::kModerate;
  std::unordered_map<std::string, bool> site_enabled_overrides;
  bool space_shields_enabled = true;
  bool is_incognito = false;
  bool cosmetic_filtering = true;
  bool scriptlets = true;
  bool strip_tracking_params = true;
  bool send_gpc = true;
  bool block_first_party_trackers = false;

  AdblockSnapshot();
  AdblockSnapshot(const AdblockSnapshot&);
  AdblockSnapshot& operator=(const AdblockSnapshot&);
  ~AdblockSnapshot();

  bool IsSiteEnabled(const GURL& origin_url) const;
  AdblockLevel EffectiveLevelFor(const GURL& origin_url) const;
};

// Thread-safe holder shared with URLLoaderThrottles so they always observe
// the latest compiled engine and Shields toggles without holding raw Profile
// or service pointers.
class AdblockSnapshotHolder
    : public base::RefCountedThreadSafe<AdblockSnapshotHolder> {
 public:
  AdblockSnapshotHolder();

  AdblockSnapshot Get() const;
  void UpdateConfig(AdblockLevel level,
                    std::unordered_map<std::string, bool> overrides,
                    bool is_incognito,
                    bool cosmetic_filtering,
                    bool scriptlets,
                    bool strip_tracking_params,
                    bool send_gpc,
                    bool block_first_party_trackers);
  void UpdateSiteOverride(const std::string& key, bool enabled);
  void SetSpaceShieldsEnabled(bool enabled);
  void UpdateEngine(scoped_refptr<LumenAdblockEngine> engine);

 private:
  friend class base::RefCountedThreadSafe<AdblockSnapshotHolder>;
  ~AdblockSnapshotHolder();

  mutable base::Lock lock_;
  AdblockSnapshot snapshot_;
};

// Per-profile Adblocker service managing preferences, compiled engine,
// per-site Shields UP/DOWN overrides, and blocking statistics.
class LumenAdblockService : public base::SupportsUserData::Data {
 public:
  static LumenAdblockService* GetForProfile(Profile* profile);

  explicit LumenAdblockService(Profile* profile);
  LumenAdblockService(const LumenAdblockService&) = delete;
  LumenAdblockService& operator=(const LumenAdblockService&) = delete;
  ~LumenAdblockService() override;

  // Thread-safe: may be called from any thread (including IO/URLLoaderThrottle).
  AdblockSnapshot GetSnapshot() const;
  scoped_refptr<const AdblockSnapshotHolder> GetSnapshotHolder() const;

  // UI-thread API:
  AdblockLevel GetLevel() const;
  void SetLevel(AdblockLevel level);
  void SetSpaceShieldsEnabled(bool enabled);

  bool IsSiteEnabled(const GURL& url) const;
  void SetSiteEnabled(const GURL& url, bool enabled);

  void RecordBlocked(AdblockCategory category);
  void RecordParamStripped();
  AdblockStats GetStats() const;

 private:
  void OnPrefsChanged();
  void RebuildSnapshotLocked();
  void TriggerAsyncRecompile();
  void FetchAndCompileFilterLists();
  void OnFilterListDownloaded(
      std::list<std::unique_ptr<network::SimpleURLLoader>>::iterator it,
      std::shared_ptr<std::vector<std::string>> downloaded_rules,
      std::shared_ptr<int> remaining_count,
      std::optional<std::string> body);
  void OnEngineCompiled(scoped_refptr<LumenAdblockEngine> new_engine);

  raw_ptr<Profile> profile_;
  PrefChangeRegistrar pref_registrar_;
  std::list<std::unique_ptr<network::SimpleURLLoader>> filter_list_loaders_;
  std::vector<std::string> cached_remote_rules_;

  scoped_refptr<AdblockSnapshotHolder> snapshot_holder_;

  base::WeakPtrFactory<LumenAdblockService> weak_factory_{this};
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_ADBLOCK_SERVICE_H_

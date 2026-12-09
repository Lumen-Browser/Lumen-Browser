// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/kestrel_shell/lumen_adblock_service.h"

#include <algorithm>

#include "base/functional/bind.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/task/thread_pool.h"
#include "base/values.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/browser/storage_partition.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "url/origin.h"

namespace lumen {

namespace {

const void* const kLumenAdblockServiceKey = &kLumenAdblockServiceKey;

AdblockLevel ClampLevel(int val) {
  if (val <= 0) {
    return AdblockLevel::kNoRestriction;
  }
  if (val >= 2) {
    return AdblockLevel::kStrict;
  }
  return AdblockLevel::kModerate;
}

std::string OriginKeyForUrl(const GURL& url) {
  if (!url.is_valid() || url.host().empty()) {
    return std::string();
  }
  return base::ToLowerASCII(url.host());
}

}  // namespace

AdblockSnapshot::AdblockSnapshot() = default;
AdblockSnapshot::AdblockSnapshot(const AdblockSnapshot&) = default;
AdblockSnapshot& AdblockSnapshot::operator=(const AdblockSnapshot&) = default;
AdblockSnapshot::~AdblockSnapshot() = default;

AdblockSnapshotHolder::AdblockSnapshotHolder() = default;
AdblockSnapshotHolder::~AdblockSnapshotHolder() = default;

AdblockSnapshot AdblockSnapshotHolder::Get() const {
  base::AutoLock lock(lock_);
  return snapshot_;
}

void AdblockSnapshotHolder::UpdateConfig(
    AdblockLevel level,
    std::unordered_map<std::string, bool> overrides,
    bool is_incognito,
    bool cosmetic_filtering,
    bool scriptlets,
    bool strip_tracking_params,
    bool send_gpc,
    bool block_first_party_trackers) {
  base::AutoLock lock(lock_);
  snapshot_.global_level = level;
  snapshot_.site_enabled_overrides = std::move(overrides);
  snapshot_.is_incognito = is_incognito;
  snapshot_.cosmetic_filtering = cosmetic_filtering;
  snapshot_.scriptlets = scriptlets;
  snapshot_.strip_tracking_params = strip_tracking_params;
  snapshot_.send_gpc = send_gpc;
  snapshot_.block_first_party_trackers = block_first_party_trackers;
}

void AdblockSnapshotHolder::UpdateSiteOverride(const std::string& key,
                                               bool enabled) {
  base::AutoLock lock(lock_);
  if (enabled) {
    snapshot_.site_enabled_overrides.erase(key);
  } else {
    snapshot_.site_enabled_overrides[key] = false;
  }
}

void AdblockSnapshotHolder::SetSpaceShieldsEnabled(bool enabled) {
  base::AutoLock lock(lock_);
  snapshot_.space_shields_enabled = enabled;
}

void AdblockSnapshotHolder::UpdateEngine(
    scoped_refptr<LumenAdblockEngine> engine) {
  base::AutoLock lock(lock_);
  snapshot_.engine = std::move(engine);
}

bool AdblockSnapshot::IsSiteEnabled(const GURL& origin_url) const {
  if (!space_shields_enabled) {
    return false;
  }
  std::string key = OriginKeyForUrl(origin_url);
  if (key.empty()) {
    return true;
  }
  auto it = site_enabled_overrides.find(key);
  if (it != site_enabled_overrides.end()) {
    return it->second;
  }
  return true;
}

AdblockLevel AdblockSnapshot::EffectiveLevelFor(const GURL& origin_url) const {
  if (!IsSiteEnabled(origin_url)) {
    return AdblockLevel::kNoRestriction;
  }
  return global_level;
}

// static
LumenAdblockService* LumenAdblockService::GetForProfile(Profile* profile) {
  if (!profile || profile->IsSystemProfile()) {
    return nullptr;
  }
  PrefService* prefs = profile->GetPrefs();
  if (!prefs || !prefs->FindPreference(prefs::kLumenAdblockLevel)) {
    return nullptr;
  }
  auto* existing = static_cast<LumenAdblockService*>(
      profile->GetUserData(kLumenAdblockServiceKey));
  if (existing) {
    return existing;
  }
  auto service = std::make_unique<LumenAdblockService>(profile);
  auto* raw = service.get();
  profile->SetUserData(kLumenAdblockServiceKey, std::move(service));
  return raw;
}

LumenAdblockService::LumenAdblockService(Profile* profile)
    : profile_(profile),
      snapshot_holder_(base::MakeRefCounted<AdblockSnapshotHolder>()) {
  RebuildSnapshotLocked();
  TriggerAsyncRecompile();
  FetchAndCompileFilterLists();

  if (PrefService* prefs = profile_->GetPrefs()) {
    pref_registrar_.Init(prefs);
    pref_registrar_.Add(
        prefs::kLumenAdblockLevel,
        base::BindRepeating(&LumenAdblockService::OnPrefsChanged,
                            weak_factory_.GetWeakPtr()));
    pref_registrar_.Add(
        prefs::kLumenAdblockSiteExceptions,
        base::BindRepeating(&LumenAdblockService::OnPrefsChanged,
                            weak_factory_.GetWeakPtr()));
    pref_registrar_.Add(
        prefs::kLumenAdblockCosmeticFiltering,
        base::BindRepeating(&LumenAdblockService::OnPrefsChanged,
                            weak_factory_.GetWeakPtr()));
    pref_registrar_.Add(
        prefs::kLumenAdblockScriptlets,
        base::BindRepeating(&LumenAdblockService::OnPrefsChanged,
                            weak_factory_.GetWeakPtr()));
    pref_registrar_.Add(
        prefs::kLumenAdblockStripTrackingParams,
        base::BindRepeating(&LumenAdblockService::OnPrefsChanged,
                            weak_factory_.GetWeakPtr()));
    pref_registrar_.Add(
        prefs::kLumenAdblockSendGpc,
        base::BindRepeating(&LumenAdblockService::OnPrefsChanged,
                            weak_factory_.GetWeakPtr()));
    pref_registrar_.Add(
        prefs::kLumenAdblockBlockFirstPartyTrackers,
        base::BindRepeating(&LumenAdblockService::OnPrefsChanged,
                            weak_factory_.GetWeakPtr()));
    pref_registrar_.Add(
        prefs::kLumenAdblockCustomFilters,
        base::BindRepeating(&LumenAdblockService::TriggerAsyncRecompile,
                            weak_factory_.GetWeakPtr()));
    pref_registrar_.Add(
        prefs::kLumenAdblockFilterListUrls,
        base::BindRepeating(&LumenAdblockService::FetchAndCompileFilterLists,
                            weak_factory_.GetWeakPtr()));
    pref_registrar_.Add(
        prefs::kLumenAdblockRefreshListsTrigger,
        base::BindRepeating(&LumenAdblockService::FetchAndCompileFilterLists,
                            weak_factory_.GetWeakPtr()));
  }
}

LumenAdblockService::~LumenAdblockService() = default;

AdblockSnapshot LumenAdblockService::GetSnapshot() const {
  return snapshot_holder_->Get();
}

scoped_refptr<const AdblockSnapshotHolder>
LumenAdblockService::GetSnapshotHolder() const {
  return snapshot_holder_;
}

AdblockLevel LumenAdblockService::GetLevel() const {
  if (PrefService* prefs = profile_->GetPrefs()) {
    return ClampLevel(prefs->GetInteger(prefs::kLumenAdblockLevel));
  }
  return AdblockLevel::kModerate;
}

void LumenAdblockService::SetLevel(AdblockLevel level) {
  if (PrefService* prefs = profile_->GetPrefs()) {
    prefs->SetInteger(prefs::kLumenAdblockLevel, static_cast<int>(level));
  }
}

void LumenAdblockService::SetSpaceShieldsEnabled(bool enabled) {
  snapshot_holder_->SetSpaceShieldsEnabled(enabled);
}

bool LumenAdblockService::IsSiteEnabled(const GURL& url) const {
  return snapshot_holder_->Get().IsSiteEnabled(url);
}

void LumenAdblockService::SetSiteEnabled(const GURL& url, bool enabled) {
  std::string key = OriginKeyForUrl(url);
  if (key.empty()) {
    return;
  }
  // Incognito profiles keep exceptions in memory only (never persisted to disk).
  if (profile_->IsOffTheRecord()) {
    snapshot_holder_->UpdateSiteOverride(key, enabled);
    return;
  }

  if (PrefService* prefs = profile_->GetPrefs()) {
    ScopedDictPrefUpdate update(prefs, prefs::kLumenAdblockSiteExceptions);
    if (enabled) {
      update->Remove(key);
    } else {
      base::DictValue entry;
      entry.Set("enabled", false);
      update->Set(key, std::move(entry));
    }
  }
}

void LumenAdblockService::RecordBlocked(AdblockCategory category) {
  // Never persist stats to disk in Incognito.
  if (profile_->IsOffTheRecord()) {
    return;
  }
  PrefService* prefs = profile_->GetPrefs();
  if (!prefs) {
    return;
  }
  ScopedDictPrefUpdate update(prefs, prefs::kLumenAdblockStats);
  int64_t total = update->FindDouble("total_blocked").value_or(0) + 1;
  update->Set("total_blocked", static_cast<double>(total));
  if (category == AdblockCategory::kTracker) {
    int64_t trackers = update->FindDouble("trackers_blocked").value_or(0) + 1;
    update->Set("trackers_blocked", static_cast<double>(trackers));
  } else {
    int64_t ads = update->FindDouble("ads_blocked").value_or(0) + 1;
    update->Set("ads_blocked", static_cast<double>(ads));
  }
}

void LumenAdblockService::RecordParamStripped() {
  if (profile_->IsOffTheRecord()) {
    return;
  }
  PrefService* prefs = profile_->GetPrefs();
  if (!prefs) {
    return;
  }
  ScopedDictPrefUpdate update(prefs, prefs::kLumenAdblockStats);
  int64_t stripped = update->FindDouble("params_stripped").value_or(0) + 1;
  update->Set("params_stripped", static_cast<double>(stripped));
}

AdblockStats LumenAdblockService::GetStats() const {
  AdblockStats stats;
  PrefService* prefs = profile_->GetPrefs();
  if (!prefs) {
    return stats;
  }
  const base::DictValue& dict = prefs->GetDict(prefs::kLumenAdblockStats);
  stats.total_blocked =
      static_cast<int64_t>(dict.FindDouble("total_blocked").value_or(0));
  stats.ads_blocked =
      static_cast<int64_t>(dict.FindDouble("ads_blocked").value_or(0));
  stats.trackers_blocked =
      static_cast<int64_t>(dict.FindDouble("trackers_blocked").value_or(0));
  stats.params_stripped =
      static_cast<int64_t>(dict.FindDouble("params_stripped").value_or(0));
  return stats;
}

void LumenAdblockService::OnPrefsChanged() {
  RebuildSnapshotLocked();
}

void LumenAdblockService::RebuildSnapshotLocked() {
  PrefService* prefs = profile_->GetPrefs();
  if (!prefs) {
    return;
  }
  AdblockLevel level =
      ClampLevel(prefs->GetInteger(prefs::kLumenAdblockLevel));
  std::unordered_map<std::string, bool> overrides;
  const base::DictValue& dict =
      prefs->GetDict(prefs::kLumenAdblockSiteExceptions);
  for (const auto [key, val] : dict) {
    if (val.is_dict()) {
      std::optional<bool> enabled = val.GetDict().FindBool("enabled");
      if (enabled.has_value()) {
        overrides[key] = *enabled;
      }
    } else if (val.is_bool()) {
      overrides[key] = val.GetBool();
    }
  }

  snapshot_holder_->UpdateConfig(
      level, std::move(overrides), profile_->IsOffTheRecord(),
      prefs->GetBoolean(prefs::kLumenAdblockCosmeticFiltering),
      prefs->GetBoolean(prefs::kLumenAdblockScriptlets),
      prefs->GetBoolean(prefs::kLumenAdblockStripTrackingParams),
      prefs->GetBoolean(prefs::kLumenAdblockSendGpc),
      prefs->GetBoolean(prefs::kLumenAdblockBlockFirstPartyTrackers));
}

void LumenAdblockService::TriggerAsyncRecompile() {
  PrefService* prefs = profile_->GetPrefs();
  if (!prefs) {
    return;
  }
  std::vector<std::string> custom_filters = cached_remote_rules_;
  for (const base::Value& v : prefs->GetList(prefs::kLumenAdblockCustomFilters)) {
    if (v.is_string()) {
      custom_filters.push_back(v.GetString());
    }
  }
  base::FilePath adblock_dir =
      profile_->GetPath().AppendASCII("LumenAdblock");
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&LumenAdblockEngine::LoadAndCompile, adblock_dir,
                     std::move(custom_filters)),
      base::BindOnce(&LumenAdblockService::OnEngineCompiled,
                     weak_factory_.GetWeakPtr()));
}

void LumenAdblockService::FetchAndCompileFilterLists() {
  PrefService* prefs = profile_->GetPrefs();
  if (!prefs || !profile_->GetDefaultStoragePartition()) {
    return;
  }
  const base::ListValue& url_list =
      prefs->GetList(prefs::kLumenAdblockFilterListUrls);
  std::vector<GURL> urls;
  for (const base::Value& v : url_list) {
    if (v.is_string()) {
      GURL u(v.GetString());
      if (u.is_valid() && u.SchemeIsHTTPOrHTTPS()) {
        urls.push_back(std::move(u));
      }
    }
  }
  filter_list_loaders_.clear();
  if (urls.empty()) {
    if (!cached_remote_rules_.empty()) {
      cached_remote_rules_.clear();
      TriggerAsyncRecompile();
    }
    return;
  }

  auto downloaded_rules = std::make_shared<std::vector<std::string>>();
  auto remaining_count = std::make_shared<int>(static_cast<int>(urls.size()));
  auto factory = profile_->GetDefaultStoragePartition()
                     ->GetURLLoaderFactoryForBrowserProcess();
  if (!factory) {
    return;
  }

  constexpr net::NetworkTrafficAnnotationTag kFilterListAnnotation =
      net::DefineNetworkTrafficAnnotation("lumen_adblock_filter_list", R"(
        semantics {
          sender: "Lumen Shields Filter List Updater"
          description: "Fetches user-configured custom adblock filter lists."
          trigger: "User adds or refreshes custom filter list URLs."
          data: "None (GET request to user-provided filter list URL)."
          destination: OTHER
        }
        policy {
          cookies_allowed: NO
          setting: "Configured in Settings -> Lumen Shields."
        })");

  for (const GURL& url : urls) {
    auto req = std::make_unique<network::ResourceRequest>();
    req->url = url;
    req->method = "GET";
    req->credentials_mode = network::mojom::CredentialsMode::kOmit;
    auto loader =
        network::SimpleURLLoader::Create(std::move(req), kFilterListAnnotation);
    auto* loader_ptr = loader.get();
    auto it =
        filter_list_loaders_.insert(filter_list_loaders_.end(), std::move(loader));
    loader_ptr->DownloadToString(
        factory.get(),
        base::BindOnce(&LumenAdblockService::OnFilterListDownloaded,
                       weak_factory_.GetWeakPtr(), it, downloaded_rules,
                       remaining_count),
        8 * 1024 * 1024);
  }
}

void LumenAdblockService::OnFilterListDownloaded(
    std::list<std::unique_ptr<network::SimpleURLLoader>>::iterator it,
    std::shared_ptr<std::vector<std::string>> downloaded_rules,
    std::shared_ptr<int> remaining_count,
    std::optional<std::string> body) {
  filter_list_loaders_.erase(it);
  if (body && !body->empty()) {
    std::vector<std::string> lines = base::SplitString(
        *body, "\n", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
    for (std::string& line : lines) {
      if (!line.empty() && line[0] != '!') {
        downloaded_rules->push_back(std::move(line));
      }
    }
  }
  --(*remaining_count);
  if (*remaining_count <= 0) {
    cached_remote_rules_ = std::move(*downloaded_rules);
    TriggerAsyncRecompile();
  }
}

void LumenAdblockService::OnEngineCompiled(
    scoped_refptr<LumenAdblockEngine> new_engine) {
  snapshot_holder_->UpdateEngine(std::move(new_engine));
}

}  // namespace lumen

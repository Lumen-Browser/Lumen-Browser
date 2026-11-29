// Copyright 2026 Lumen Browser Authors.

#include "chrome/browser/ui/kestrel_shell/lumen_private_space_service.h"

#include <algorithm>
#include <deque>
#include <utility>

#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/task/single_thread_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/uuid.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/browsing_data_filter_builder.h"
#include "content/public/browser/browsing_data_remover.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "net/base/net_errors.h"
#include "ui/base/page_transition_types.h"

namespace lumen {

namespace {

constexpr char kPartitionDomain[] = "lumen_private_space";
constexpr char kPartitionName[] = "default";
constexpr size_t kMaxConcurrentPreloads = 2;

class PreloadJob : public content::WebContentsObserver {
 public:
  PreloadJob(Profile* profile,
             const GURL& url,
             base::OnceCallback<void(PreloadJob*)> on_done)
      : on_done_(std::move(on_done)) {
    content::StoragePartitionConfig config =
        LumenPrivateSpaceService::GetStoragePartitionConfig(profile);
    scoped_refptr<content::SiteInstance> site_instance =
        content::SiteInstance::CreateForFixedStoragePartition(profile, url,
                                                              config);
    content::WebContents::CreateParams params(profile,
                                              std::move(site_instance));
    web_contents_ = content::WebContents::Create(params);
    web_contents_->SetAudioMuted(true);
    Observe(web_contents_.get());

    content::NavigationController::LoadURLParams load_params(url);
    load_params.transition_type = ui::PAGE_TRANSITION_AUTO_BOOKMARK;
    web_contents_->GetController().LoadURLWithParams(load_params);
  }

  ~PreloadJob() override = default;

  void DocumentOnLoadCompletedInPrimaryMainFrame() override { Finish(); }

  void DidFinishNavigation(
      content::NavigationHandle* navigation_handle) override {
    if (navigation_handle && navigation_handle->IsInPrimaryMainFrame() &&
        navigation_handle->GetNetErrorCode() != net::OK) {
      Finish();
    }
  }

 private:
  void Finish() {
    if (finished_) {
      return;
    }
    finished_ = true;
    Observe(nullptr);
    if (on_done_) {
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(std::move(on_done_), this));
    }
  }

  bool finished_ = false;
  std::unique_ptr<content::WebContents> web_contents_;
  base::OnceCallback<void(PreloadJob*)> on_done_;
};

class PreloadManager {
 public:
  static PreloadManager* GetInstance() {
    static base::NoDestructor<PreloadManager> instance;
    return instance.get();
  }

  void Enqueue(Profile* profile, const GURL& url) {
    if (!profile || !url.is_valid()) {
      return;
    }
    queue_.emplace_back(profile, url);
    Pump();
  }

 private:
  void Pump() {
    while (active_.size() < kMaxConcurrentPreloads && !queue_.empty()) {
      auto [profile, url] = queue_.front();
      queue_.pop_front();
      auto job = std::make_unique<PreloadJob>(
          profile, url,
          base::BindOnce(&PreloadManager::OnJobDone, base::Unretained(this)));
      active_.push_back(std::move(job));
    }
  }

  void OnJobDone(PreloadJob* done_job) {
    std::erase_if(active_,
                  [done_job](const auto& j) { return j.get() == done_job; });
    Pump();
  }

  std::deque<std::pair<Profile*, GURL>> queue_;
  std::vector<std::unique_ptr<PreloadJob>> active_;
};

class BrowsingDataWaiter : public content::BrowsingDataRemover::Observer {
 public:
  BrowsingDataWaiter(content::BrowsingDataRemover* remover,
                     base::OnceClosure done)
      : remover_(remover), done_(std::move(done)) {
    remover_->AddObserver(this);
  }

  ~BrowsingDataWaiter() override { remover_->RemoveObserver(this); }

  void OnBrowsingDataRemoverDone(uint64_t failed_data_types) override {
    if (done_) {
      std::move(done_).Run();
    }
    delete this;
  }

 private:
  raw_ptr<content::BrowsingDataRemover> remover_;
  base::OnceClosure done_;
};

}  // namespace

// static
content::StoragePartitionConfig
LumenPrivateSpaceService::GetStoragePartitionConfig(Profile* profile) {
  return content::StoragePartitionConfig::Create(
      profile, kPartitionDomain, kPartitionName, /*in_memory=*/false);
}

// static
content::StoragePartition* LumenPrivateSpaceService::GetStoragePartition(
    Profile* profile) {
  if (!profile) {
    return nullptr;
  }
  return profile->GetStoragePartition(GetStoragePartitionConfig(profile),
                                      /*can_create=*/true);
}

// static
std::vector<PrivateSpaceSite> LumenPrivateSpaceService::GetSites(
    Profile* profile) {
  std::vector<PrivateSpaceSite> sites;
  if (!profile || !profile->GetPrefs()) {
    return sites;
  }
  const base::ListValue& list =
      profile->GetPrefs()->GetList(prefs::kLumenPrivateSpaceSites);
  for (const base::Value& item : list) {
    const base::DictValue* dict = item.GetIfDict();
    if (!dict) {
      continue;
    }
    const std::string* id = dict->FindString("id");
    const std::string* title = dict->FindString("title");
    const std::string* url = dict->FindString("url");
    if (!id || !url) {
      continue;
    }
    sites.push_back(PrivateSpaceSite{
        .id = *id,
        .title = title ? *title : *url,
        .url = *url,
        .preload = dict->FindBool("preload").value_or(true),
    });
  }
  return sites;
}

// static
base::ListValue LumenPrivateSpaceService::GetSitesAsValue(Profile* profile) {
  base::ListValue out;
  for (const auto& site : GetSites(profile)) {
    base::DictValue d;
    d.Set("id", site.id);
    d.Set("title", site.title);
    d.Set("url", site.url);
    d.Set("preload", site.preload);
    out.Append(std::move(d));
  }
  return out;
}

// static
void LumenPrivateSpaceService::AddSite(Profile* profile,
                                       const std::string& title,
                                       const std::string& url,
                                       bool preload) {
  if (!profile || !profile->GetPrefs()) {
    return;
  }
  GURL parsed(url);
  std::string normalized_url =
      parsed.is_valid() ? parsed.spec() : ("https://" + url);
  GURL final_url(normalized_url);
  if (!final_url.is_valid()) {
    return;
  }

  ScopedListPrefUpdate update(profile->GetPrefs(),
                              prefs::kLumenPrivateSpaceSites);
  base::DictValue entry;
  entry.Set("id", base::Uuid::GenerateRandomV4().AsLowercaseString());
  entry.Set("title", title.empty() ? std::string(final_url.host()) : title);
  entry.Set("url", final_url.spec());
  entry.Set("preload", preload);
  update->Append(std::move(entry));

  if (preload && profile->GetPrefs()->GetBoolean(
                     prefs::kLumenPrivateSpacePreloadEnabled)) {
    PreloadUrl(profile, final_url);
  }
}

// static
void LumenPrivateSpaceService::RemoveSite(Profile* profile,
                                          const std::string& id) {
  if (!profile || !profile->GetPrefs()) {
    return;
  }
  ScopedListPrefUpdate update(profile->GetPrefs(),
                              prefs::kLumenPrivateSpaceSites);
  update->EraseIf([&id](const base::Value& v) {
    const base::DictValue* d = v.GetIfDict();
    const std::string* entry_id = d ? d->FindString("id") : nullptr;
    return entry_id && *entry_id == id;
  });
}

// static
void LumenPrivateSpaceService::MoveSite(Profile* profile,
                                        const std::string& id,
                                        int delta) {
  if (!profile || !profile->GetPrefs() || delta == 0) {
    return;
  }
  ScopedListPrefUpdate update(profile->GetPrefs(),
                              prefs::kLumenPrivateSpaceSites);
  base::ListValue& list = update.Get();
  for (size_t i = 0; i < list.size(); ++i) {
    const base::DictValue* d = list[i].GetIfDict();
    const std::string* entry_id = d ? d->FindString("id") : nullptr;
    if (entry_id && *entry_id == id) {
      int target = static_cast<int>(i) + delta;
      if (target >= 0 && target < static_cast<int>(list.size())) {
        std::swap(list[i], list[static_cast<size_t>(target)]);
      }
      break;
    }
  }
}

// static
void LumenPrivateSpaceService::SetSitePreload(Profile* profile,
                                              const std::string& id,
                                              bool preload) {
  if (!profile || !profile->GetPrefs()) {
    return;
  }
  ScopedListPrefUpdate update(profile->GetPrefs(),
                              prefs::kLumenPrivateSpaceSites);
  for (base::Value& v : update.Get()) {
    base::DictValue* d = v.GetIfDict();
    const std::string* entry_id = d ? d->FindString("id") : nullptr;
    if (entry_id && *entry_id == id) {
      d->Set("preload", preload);
      if (preload) {
        if (const std::string* u = d->FindString("url")) {
          PreloadUrl(profile, GURL(*u));
        }
      }
      break;
    }
  }
}

// static
void LumenPrivateSpaceService::OpenUrlInPrivateSpace(
    BrowserWindowInterface* browser,
    const GURL& url) {
  if (!browser || !browser->GetProfile() || !browser->GetTabStripModel() ||
      !url.is_valid()) {
    return;
  }
  Profile* profile = browser->GetProfile();
  content::StoragePartitionConfig config = GetStoragePartitionConfig(profile);
  scoped_refptr<content::SiteInstance> site_instance =
      content::SiteInstance::CreateForFixedStoragePartition(profile, url,
                                                            config);
  content::WebContents::CreateParams params(profile, std::move(site_instance));
  std::unique_ptr<content::WebContents> wc =
      content::WebContents::Create(params);

  content::NavigationController::LoadURLParams load_params(url);
  load_params.transition_type = ui::PAGE_TRANSITION_AUTO_BOOKMARK;
  wc->GetController().LoadURLWithParams(load_params);

  browser->GetTabStripModel()->AppendWebContents(std::move(wc),
                                                /*foreground=*/true);
}

// static
void LumenPrivateSpaceService::PreloadSites(Profile* profile) {
  if (!profile || !profile->GetPrefs() ||
      !profile->GetPrefs()->GetBoolean(prefs::kLumenPrivateSpacePreloadEnabled)) {
    return;
  }
  for (const auto& site : GetSites(profile)) {
    if (site.preload) {
      PreloadUrl(profile, GURL(site.url));
    }
  }
}

// static
void LumenPrivateSpaceService::PreloadUrl(Profile* profile, const GURL& url) {
  PreloadManager::GetInstance()->Enqueue(profile, url);
}

// static
void LumenPrivateSpaceService::GetStorageUsageBytes(
    Profile* profile,
    base::OnceCallback<void(int64_t bytes)> callback) {
  content::StoragePartition* partition = GetStoragePartition(profile);
  if (!partition) {
    std::move(callback).Run(0);
    return;
  }
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&base::ComputeDirectorySize, partition->GetPath()),
      std::move(callback));
}

// static
void LumenPrivateSpaceService::ClearCache(Profile* profile,
                                          base::OnceClosure done) {
  content::StoragePartition* partition = GetStoragePartition(profile);
  if (!partition) {
    if (done) std::move(done).Run();
    return;
  }
  partition->ClearData(
      content::StoragePartition::REMOVE_DATA_MASK_SHADER_CACHE,
      /*filter_builder=*/nullptr,
      content::StoragePartition::StorageKeyPolicyMatcherFunction(), nullptr,
      false, base::Time(), base::Time::Max(), std::move(done));
}

// static
void LumenPrivateSpaceService::ClearAllData(Profile* profile,
                                            base::OnceClosure done) {
  content::StoragePartition* partition = GetStoragePartition(profile);
  if (!partition) {
    if (done) std::move(done).Run();
    return;
  }
  partition->ClearData(
      content::StoragePartition::REMOVE_DATA_MASK_ALL,
      /*filter_builder=*/nullptr,
      content::StoragePartition::StorageKeyPolicyMatcherFunction(), nullptr,
      false, base::Time(), base::Time::Max(), std::move(done));
}

}  // namespace lumen

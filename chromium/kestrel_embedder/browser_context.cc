// Copyright 2026 Kestrel Browser Authors.

#include "chromium/kestrel_embedder/browser_context.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "base/files/file_util.h"
#include "chromium/kestrel_embedder/window_shell.h"
#include "components/download/public/common/download_item.h"
#include "components/download/public/common/download_target_info.h"
#include "components/keyed_service/content/browser_context_dependency_manager.h"
#include "components/keyed_service/core/simple_dependency_manager.h"
#include "components/keyed_service/core/simple_factory_key.h"
#include "components/keyed_service/core/simple_key_map.h"
#include "content/public/browser/download_manager.h"
#include "content/public/browser/download_manager_delegate.h"
#include "content/public/browser/permission_request_description.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/common/permissions/permission_utils.h"
#include "third_party/blink/public/mojom/permissions/permission.mojom.h"
#include "url/gurl.h"
#include "url/origin.h"

#if defined(KESTREL_ENABLE_EXTENSIONS)
#include "extensions/browser/extension_system.h"
#endif

namespace kestrel {

class KestrelDownloadManagerDelegate : public content::DownloadManagerDelegate {
 public:
  explicit KestrelDownloadManagerDelegate(
      const KestrelEmbedderCallbacks* callbacks)
      : callbacks_(callbacks) {}
  ~KestrelDownloadManagerDelegate() override = default;

  bool DetermineDownloadTarget(
      download::DownloadItem* item,
      download::DownloadTargetCallback* callback) override {
    if (callbacks_ && callbacks_->on_download_started && item) {
      callbacks_->on_download_started(
          callbacks_->user_data, item->GetId(), item->GetURL().spec().c_str(),
          item->GetSuggestedFilename().c_str(), item->GetMimeType().c_str(),
          item->GetTotalBytes());
    }
    return false;
  }

 private:
  raw_ptr<const KestrelEmbedderCallbacks> callbacks_;
};

namespace {

const char* PermissionKeyFromDescriptor(
    const blink::mojom::PermissionDescriptorPtr& desc) {
  if (!desc) {
    return "unknown";
  }
  switch (desc->name) {
    case blink::mojom::PermissionName::GEOLOCATION:
      return "geolocation";
    case blink::mojom::PermissionName::NOTIFICATIONS:
      return "notifications";
    case blink::mojom::PermissionName::VIDEO_CAPTURE:
      return "camera";
    case blink::mojom::PermissionName::AUDIO_CAPTURE:
      return "microphone";
    case blink::mojom::PermissionName::CLIPBOARD_READ:
    case blink::mojom::PermissionName::CLIPBOARD_WRITE:
      return "clipboard";
    case blink::mojom::PermissionName::MIDI:
      return "midi";
    default:
      return "unknown";
  }
}

}  // namespace

KestrelPermissionDelegate::KestrelPermissionDelegate(
    bool off_the_record,
    const KestrelEmbedderCallbacks* callbacks)
    : off_the_record_(off_the_record), callbacks_(callbacks) {}

KestrelPermissionDelegate::~KestrelPermissionDelegate() = default;

blink::mojom::PermissionStatus KestrelPermissionDelegate::EvaluateOrigin(
    const blink::mojom::PermissionDescriptorPtr& permission,
    const GURL& origin) {
  if (!callbacks_ || !callbacks_->on_evaluate_permission) {
    return blink::mojom::PermissionStatus::ASK;
  }
  const int32_t decision = callbacks_->on_evaluate_permission(
      callbacks_->user_data, 0, origin.spec().c_str(),
      PermissionKeyFromDescriptor(permission), off_the_record_);
  switch (decision) {
    case 0:
      return blink::mojom::PermissionStatus::GRANTED;
    case 1:
      return blink::mojom::PermissionStatus::DENIED;
    default:
      return blink::mojom::PermissionStatus::ASK;
  }
}

void KestrelPermissionDelegate::RequestPermissionsFromCurrentDocument(
    content::RenderFrameHost* render_frame_host,
    const content::PermissionRequestDescription& request_description,
    base::OnceCallback<void(const std::vector<content::PermissionResult>&)>
        callback) {
  std::vector<content::PermissionResult> results;
  std::vector<size_t> ask_indices;
  std::vector<std::string> ask_keys;
  const GURL origin =
      render_frame_host ? render_frame_host->GetLastCommittedOrigin().GetURL()
                        : request_description.requesting_origin;
  for (size_t i = 0; i < request_description.permissions.size(); ++i) {
    const auto& perm = request_description.permissions[i];
    const auto status = EvaluateOrigin(perm, origin);
    results.emplace_back(status, content::PermissionStatusSource::UNSPECIFIED);
    if (status == blink::mojom::PermissionStatus::ASK) {
      ask_indices.push_back(i);
      const std::string key = PermissionKeyFromDescriptor(perm);
      if (std::find(ask_keys.begin(), ask_keys.end(), key) == ask_keys.end()) {
        ask_keys.push_back(key);
      }
    }
  }
  if (ask_indices.empty()) {
    std::move(callback).Run(results);
    return;
  }
  content::WebContents* wc =
      render_frame_host
          ? content::WebContents::FromRenderFrameHost(render_frame_host)
          : nullptr;
  RequestSitePermissionPrompt(
      wc, origin.spec(), ask_keys,
      base::BindOnce(
          [](std::vector<content::PermissionResult> results,
             std::vector<size_t> ask_indices,
             base::OnceCallback<void(
                 const std::vector<content::PermissionResult>&)> callback,
             int32_t decision) {
            const auto resolved_status =
                decision == 0   ? blink::mojom::PermissionStatus::GRANTED
                : decision == 1 ? blink::mojom::PermissionStatus::DENIED
                                : blink::mojom::PermissionStatus::ASK;
            for (size_t idx : ask_indices) {
              results[idx] = content::PermissionResult(
                  resolved_status,
                  content::PermissionStatusSource::UNSPECIFIED);
            }
            std::move(callback).Run(results);
          },
          std::move(results), std::move(ask_indices), std::move(callback)));
}

content::PermissionStatus KestrelPermissionDelegate::GetPermissionStatus(
    const blink::mojom::PermissionDescriptorPtr& permission,
    const GURL& requesting_origin,
    const GURL& embedding_origin) {
  return EvaluateOrigin(permission, requesting_origin);
}

content::PermissionResult
KestrelPermissionDelegate::GetPermissionResultForOriginWithoutContext(
    const blink::mojom::PermissionDescriptorPtr& permission_descriptor,
    const url::Origin& requesting_origin,
    const url::Origin& embedding_origin) {
  return content::PermissionResult(
      EvaluateOrigin(permission_descriptor, requesting_origin.GetURL()),
      content::PermissionStatusSource::UNSPECIFIED);
}

content::PermissionResult
KestrelPermissionDelegate::GetPermissionResultForCurrentDocument(
    const blink::mojom::PermissionDescriptorPtr& permission_descriptor,
    content::RenderFrameHost* render_frame_host,
    bool should_include_device_status) {
  const GURL origin =
      render_frame_host ? render_frame_host->GetLastCommittedOrigin().GetURL()
                        : GURL();
  return content::PermissionResult(
      EvaluateOrigin(permission_descriptor, origin),
      content::PermissionStatusSource::UNSPECIFIED);
}

content::PermissionResult KestrelPermissionDelegate::GetPermissionResultForWorker(
    const blink::mojom::PermissionDescriptorPtr& permission_descriptor,
    content::RenderProcessHost* render_process_host,
    const GURL& worker_origin) {
  return content::PermissionResult(
      EvaluateOrigin(permission_descriptor, worker_origin),
      content::PermissionStatusSource::UNSPECIFIED);
}

content::PermissionResult
KestrelPermissionDelegate::GetPermissionResultForEmbeddedRequester(
    const blink::mojom::PermissionDescriptorPtr& permission_descriptor,
    content::RenderFrameHost* render_frame_host,
    const url::Origin& requesting_origin) {
  return content::PermissionResult(
      EvaluateOrigin(permission_descriptor, requesting_origin.GetURL()),
      content::PermissionStatusSource::UNSPECIFIED);
}

void KestrelPermissionDelegate::ResetPermission(
    blink::PermissionType permission,
    const GURL& requesting_origin,
    const GURL& embedding_origin) {}

bool KestrelPermissionDelegate::IsPermissionOverridable(
    blink::PermissionType permission,
    base::optional_ref<const url::Origin> requesting_origin,
    base::optional_ref<const url::Origin> embedding_origin) {
  return true;
}

KestrelBrowserContext::KestrelBrowserContext(
    std::string profile_id,
    bool off_the_record,
    base::FilePath storage_path,
    const KestrelEmbedderCallbacks* callbacks)
    : profile_id_(std::move(profile_id)),
      off_the_record_(off_the_record),
      // AGENTS.md §9.6: Extensions are disabled by default in Incognito.
      extensions_enabled_(!off_the_record),
      path_(off_the_record ? base::FilePath() : std::move(storage_path)),
      permission_delegate_(
          std::make_unique<KestrelPermissionDelegate>(off_the_record,
                                                      callbacks)),
      download_delegate_(
          std::make_unique<KestrelDownloadManagerDelegate>(callbacks)) {
  if (!off_the_record_ && !path_.empty()) {
    base::CreateDirectory(path_);
  }
  key_ = std::make_unique<SimpleFactoryKey>(path_, off_the_record_);
  SimpleKeyMap::GetInstance()->Associate(this, key_.get());
  BrowserContextDependencyManager::GetInstance()->CreateBrowserContextServices(
      this);

#if defined(KESTREL_ENABLE_EXTENSIONS)
  if (extensions_enabled_) {
    if (auto* ext_sys = extensions::ExtensionSystem::Get(this)) {
      ext_sys->InitForRegularProfile(/*extensions_enabled=*/true);
    }
  }
#endif
}

KestrelBrowserContext::~KestrelBrowserContext() {
  NotifyWillBeDestroyed();
  DependencyManager::PerformInterlockedTwoPhaseShutdown(
      BrowserContextDependencyManager::GetInstance(), this,
      SimpleDependencyManager::GetInstance(), key_.get());
  SimpleKeyMap::GetInstance()->Dissociate(this);
  ShutdownStoragePartitions();
}

base::FilePath KestrelBrowserContext::GetPath() const {
  return path_;
}

std::unique_ptr<content::ZoomLevelDelegate>
KestrelBrowserContext::CreateZoomLevelDelegate(
    const base::FilePath& partition_path) {
  return nullptr;
}

bool KestrelBrowserContext::IsOffTheRecord() {
  return off_the_record_;
}

content::DownloadManagerDelegate*
KestrelBrowserContext::GetDownloadManagerDelegate() {
  if (auto* dm = GetDownloadManager()) {
    dm->SetDelegate(download_delegate_.get());
  }
  return download_delegate_.get();
}

content::BrowserPluginGuestManager* KestrelBrowserContext::GetGuestManager() {
  return nullptr;
}

storage::SpecialStoragePolicy*
KestrelBrowserContext::GetSpecialStoragePolicy() {
  return nullptr;
}

content::PlatformNotificationService*
KestrelBrowserContext::GetPlatformNotificationService() {
  return nullptr;
}

content::PushMessagingService* KestrelBrowserContext::GetPushMessagingService() {
  return nullptr;
}

content::StorageNotificationService*
KestrelBrowserContext::GetStorageNotificationService() {
  return nullptr;
}

content::SSLHostStateDelegate* KestrelBrowserContext::GetSSLHostStateDelegate() {
  return nullptr;
}

content::PermissionControllerDelegate*
KestrelBrowserContext::GetPermissionControllerDelegate() {
  return permission_delegate_.get();
}

content::BackgroundFetchDelegate*
KestrelBrowserContext::GetBackgroundFetchDelegate() {
  return nullptr;
}

content::BackgroundSyncController*
KestrelBrowserContext::GetBackgroundSyncController() {
  return nullptr;
}

content::BrowsingDataRemoverDelegate*
KestrelBrowserContext::GetBrowsingDataRemoverDelegate() {
  return nullptr;
}

content::ContentIndexProvider* KestrelBrowserContext::GetContentIndexProvider() {
  return nullptr;
}

content::ClientHintsControllerDelegate*
KestrelBrowserContext::GetClientHintsControllerDelegate() {
  return nullptr;
}

content::ReduceAcceptLanguageControllerDelegate*
KestrelBrowserContext::GetReduceAcceptLanguageControllerDelegate() {
  return nullptr;
}

content::OriginTrialsControllerDelegate*
KestrelBrowserContext::GetOriginTrialsControllerDelegate() {
  return nullptr;
}

}  // namespace kestrel

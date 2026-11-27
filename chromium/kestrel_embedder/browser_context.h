// Copyright 2026 Kestrel Browser Authors.
// Phase B & D: `content::BrowserContext` per ProfileId (persistent & Incognito)
// + `content::PermissionControllerDelegate` routed to `kestrel_security`.

#ifndef KESTREL_EMBEDDER_BROWSER_CONTEXT_H_
#define KESTREL_EMBEDDER_BROWSER_CONTEXT_H_

#include <memory>
#include <string>

#include "base/files/file_path.h"
#include "base/memory/raw_ptr.h"
#include "chromium/kestrel_embedder/kestrel_chromium_api.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/permission_controller_delegate.h"

class SimpleFactoryKey;

namespace kestrel {

class KestrelDownloadManagerDelegate;

class KestrelPermissionDelegate : public content::PermissionControllerDelegate {
 public:
  KestrelPermissionDelegate(bool off_the_record,
                            const KestrelEmbedderCallbacks* callbacks);
  ~KestrelPermissionDelegate() override;

  void RequestPermissionsFromCurrentDocument(
      content::RenderFrameHost* render_frame_host,
      const content::PermissionRequestDescription& request_description,
      base::OnceCallback<void(const std::vector<content::PermissionResult>&)>
          callback) override;

  content::PermissionStatus GetPermissionStatus(
      const blink::mojom::PermissionDescriptorPtr& permission,
      const GURL& requesting_origin,
      const GURL& embedding_origin) override;

  content::PermissionResult GetPermissionResultForOriginWithoutContext(
      const blink::mojom::PermissionDescriptorPtr& permission_descriptor,
      const url::Origin& requesting_origin,
      const url::Origin& embedding_origin) override;

  content::PermissionResult GetPermissionResultForCurrentDocument(
      const blink::mojom::PermissionDescriptorPtr& permission_descriptor,
      content::RenderFrameHost* render_frame_host,
      bool should_include_device_status) override;

  content::PermissionResult GetPermissionResultForWorker(
      const blink::mojom::PermissionDescriptorPtr& permission_descriptor,
      content::RenderProcessHost* render_process_host,
      const GURL& worker_origin) override;

  content::PermissionResult GetPermissionResultForEmbeddedRequester(
      const blink::mojom::PermissionDescriptorPtr& permission_descriptor,
      content::RenderFrameHost* render_frame_host,
      const url::Origin& requesting_origin) override;

  void ResetPermission(blink::PermissionType permission,
                       const GURL& requesting_origin,
                       const GURL& embedding_origin) override;

  bool IsPermissionOverridable(
      blink::PermissionType permission,
      base::optional_ref<const url::Origin> requesting_origin,
      base::optional_ref<const url::Origin> embedding_origin) override;

 private:
  blink::mojom::PermissionStatus EvaluateOrigin(
      const blink::mojom::PermissionDescriptorPtr& permission,
      const GURL& origin);

  bool off_the_record_;
  raw_ptr<const KestrelEmbedderCallbacks> callbacks_;
};

class KestrelBrowserContext : public content::BrowserContext {
 public:
  KestrelBrowserContext(std::string profile_id,
                        bool off_the_record,
                        base::FilePath storage_path,
                        const KestrelEmbedderCallbacks* callbacks);
  KestrelBrowserContext(const KestrelBrowserContext&) = delete;
  KestrelBrowserContext& operator=(const KestrelBrowserContext&) = delete;
  ~KestrelBrowserContext() override;

  const std::string& profile_id() const { return profile_id_; }
  bool extensions_enabled() const { return extensions_enabled_; }

  // content::BrowserContext overrides:
  base::FilePath GetPath() const override;
  std::unique_ptr<content::ZoomLevelDelegate> CreateZoomLevelDelegate(
      const base::FilePath& partition_path) override;
  bool IsOffTheRecord() override;
  content::DownloadManagerDelegate* GetDownloadManagerDelegate() override;
  content::BrowserPluginGuestManager* GetGuestManager() override;
  storage::SpecialStoragePolicy* GetSpecialStoragePolicy() override;
  content::PlatformNotificationService* GetPlatformNotificationService() override;
  content::PushMessagingService* GetPushMessagingService() override;
  content::StorageNotificationService* GetStorageNotificationService() override;
  content::SSLHostStateDelegate* GetSSLHostStateDelegate() override;
  content::PermissionControllerDelegate* GetPermissionControllerDelegate() override;
  content::BackgroundFetchDelegate* GetBackgroundFetchDelegate() override;
  content::BackgroundSyncController* GetBackgroundSyncController() override;
  content::BrowsingDataRemoverDelegate* GetBrowsingDataRemoverDelegate() override;
  content::ContentIndexProvider* GetContentIndexProvider() override;
  content::ClientHintsControllerDelegate* GetClientHintsControllerDelegate() override;
  content::ReduceAcceptLanguageControllerDelegate*
  GetReduceAcceptLanguageControllerDelegate() override;
  content::OriginTrialsControllerDelegate* GetOriginTrialsControllerDelegate() override;

 private:
  std::string profile_id_;
  bool off_the_record_;
  bool extensions_enabled_;
  base::FilePath path_;
  std::unique_ptr<SimpleFactoryKey> key_;
  std::unique_ptr<KestrelPermissionDelegate> permission_delegate_;
  std::unique_ptr<KestrelDownloadManagerDelegate> download_delegate_;
};

}  // namespace kestrel

#endif  // KESTREL_EMBEDDER_BROWSER_CONTEXT_H_

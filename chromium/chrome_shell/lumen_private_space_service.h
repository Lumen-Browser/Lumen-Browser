// Copyright 2026 Lumen Browser Authors.
// Private Space service: isolated StoragePartition, site list, preloading,
// and storage/cache management using Chromium's built-in subsystems.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_PRIVATE_SPACE_SERVICE_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_PRIVATE_SPACE_SERVICE_H_

#include <memory>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/values.h"
#include "content/public/browser/storage_partition_config.h"
#include "url/gurl.h"

class BrowserWindowInterface;
class Profile;

namespace content {
class StoragePartition;
class WebContents;
}  // namespace content

namespace lumen {

struct PrivateSpaceSite {
  std::string id;
  std::string title;
  std::string url;
  bool preload = true;
};

class LumenPrivateSpaceService {
 public:
  static content::StoragePartitionConfig GetStoragePartitionConfig(
      Profile* profile);
  static content::StoragePartition* GetStoragePartition(Profile* profile);

  static std::vector<PrivateSpaceSite> GetSites(Profile* profile);
  static base::ListValue GetSitesAsValue(Profile* profile);
  static void AddSite(Profile* profile,
                      const std::string& title,
                      const std::string& url,
                      bool preload);
  static void RemoveSite(Profile* profile, const std::string& id);
  static void MoveSite(Profile* profile, const std::string& id, int delta);
  static void SetSitePreload(Profile* profile,
                             const std::string& id,
                             bool preload);

  static void OpenUrlInPrivateSpace(BrowserWindowInterface* browser,
                                    const GURL& url);

  static void PreloadSites(Profile* profile);
  static void PreloadUrl(Profile* profile, const GURL& url);

  static void GetStorageUsageBytes(
      Profile* profile,
      base::OnceCallback<void(int64_t bytes)> callback);
  static void ClearCache(Profile* profile, base::OnceClosure done);
  static void ClearAllData(Profile* profile, base::OnceClosure done);
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_PRIVATE_SPACE_SERVICE_H_

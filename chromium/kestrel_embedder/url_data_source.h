// Copyright 2026 Kestrel Browser Authors.
// Phase B.3: `content::URLDataSource` serving `kestrel://` internal pages and
// routing `kestrel://chrome` / `kestrel://popover` / `kestrel://*` IPC.

#ifndef KESTREL_EMBEDDER_URL_DATA_SOURCE_H_
#define KESTREL_EMBEDDER_URL_DATA_SOURCE_H_

#include <string>

#include "base/memory/raw_ptr.h"
#include "chromium/kestrel_embedder/kestrel_chromium_api.h"
#include "content/public/browser/url_data_source.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"

namespace kestrel {

class KestrelURLDataSource : public content::URLDataSource {
 public:
  explicit KestrelURLDataSource(const KestrelEmbedderCallbacks* callbacks);
  ~KestrelURLDataSource() override;

  // content::URLDataSource overrides:
  std::string GetSource() override;
  void StartDataRequest(const GURL& url,
                        const content::WebContents::Getter& wc_getter,
                        GotDataCallback callback) override;
  std::string GetMimeType(const GURL& url) override;
  bool AllowCaching() override;
  bool ShouldAddContentSecurityPolicy() override;
  std::string GetContentSecurityPolicy(
      network::mojom::CSPDirectiveName directive) override;
  bool ShouldServiceRequest(const GURL& url,
                            content::BrowserContext* browser_context,
                            int render_process_id) override;
  bool ShouldServeMimeTypeAsContentTypeHeader() override;

 private:
  raw_ptr<const KestrelEmbedderCallbacks> callbacks_;
};

}  // namespace kestrel

#endif  // KESTREL_EMBEDDER_URL_DATA_SOURCE_H_

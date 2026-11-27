// Copyright 2026 Kestrel Browser Authors.
// Phase D.3: `blink::URLLoaderThrottle` wired to `kestrel-privacy`
// (`adblock`, HTTPS-only upgrades, tracking param stripping, Sec-GPC header).

#ifndef KESTREL_EMBEDDER_URL_LOADER_THROTTLE_H_
#define KESTREL_EMBEDDER_URL_LOADER_THROTTLE_H_

#include "base/memory/raw_ptr.h"
#include "chromium/kestrel_embedder/kestrel_chromium_api.h"
#include "third_party/blink/public/common/loader/url_loader_throttle.h"

namespace kestrel {

class KestrelURLLoaderThrottle : public blink::URLLoaderThrottle {
 public:
  KestrelURLLoaderThrottle(bool is_incognito,
                           const KestrelEmbedderCallbacks* callbacks);
  ~KestrelURLLoaderThrottle() override;

  // blink::URLLoaderThrottle overrides:
  void WillStartRequest(network::ResourceRequest* request,
                        bool* defer) override;
  void WillRedirectRequest(
      net::RedirectInfo* redirect_info,
      const network::mojom::URLResponseHead& response_head,
      bool* defer,
      network::HttpRequestHeadersUpdateParams* headers_update_params) override;

 private:
  bool is_incognito_;
  raw_ptr<const KestrelEmbedderCallbacks> callbacks_;
};

}  // namespace kestrel

#endif  // KESTREL_EMBEDDER_URL_LOADER_THROTTLE_H_

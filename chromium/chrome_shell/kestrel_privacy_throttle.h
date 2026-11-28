// Copyright 2026 Kestrel Browser Authors.
// `blink::URLLoaderThrottle` wired to `kestrel_privacy_ffi` (`adblock-rust`,
// HTTPS-Only upgrades, tracking parameter stripping, and `Sec-GPC: 1`).

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_KESTREL_PRIVACY_THROTTLE_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_KESTREL_PRIVACY_THROTTLE_H_

#include <string>

#include "third_party/blink/public/common/loader/url_loader_throttle.h"

namespace kestrel {

class KestrelPrivacyThrottle : public blink::URLLoaderThrottle {
 public:
  explicit KestrelPrivacyThrottle(bool is_incognito);
  KestrelPrivacyThrottle(const KestrelPrivacyThrottle&) = delete;
  KestrelPrivacyThrottle& operator=(const KestrelPrivacyThrottle&) = delete;
  ~KestrelPrivacyThrottle() override = default;

  // blink::URLLoaderThrottle:
  void WillStartRequest(network::ResourceRequest* request,
                        bool* defer) override;
  void WillRedirectRequest(
      net::RedirectInfo* redirect_info,
      const network::mojom::URLResponseHead& response_head,
      bool* defer,
      std::vector<std::string>* to_be_removed_headers,
      net::HttpRequestHeaders* modified_headers,
      net::HttpRequestHeaders* modified_cors_exempt_headers) override;

 private:
  bool is_incognito_;
};

}  // namespace kestrel

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_KESTREL_PRIVACY_THROTTLE_H_

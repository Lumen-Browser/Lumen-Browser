// Copyright 2026 Kestrel Browser Authors.

#include "chromium/kestrel_embedder/url_loader_throttle.h"

#include "net/base/net_errors.h"
#include "net/url_request/redirect_info.h"
#include "services/network/public/cpp/resource_request.h"
#include "url/gurl.h"

namespace kestrel {

KestrelURLLoaderThrottle::KestrelURLLoaderThrottle(
    bool is_incognito,
    const KestrelEmbedderCallbacks* callbacks)
    : is_incognito_(is_incognito), callbacks_(callbacks) {}

KestrelURLLoaderThrottle::~KestrelURLLoaderThrottle() = default;

void KestrelURLLoaderThrottle::WillStartRequest(
    network::ResourceRequest* request,
    bool* defer) {
  if (!request || !request->url.SchemeIsHTTPOrHTTPS() || !callbacks_ ||
      !callbacks_->on_evaluate_url_request) {
    return;
  }

  const std::string url_str = request->url.spec();
  const std::string first_party =
      request->site_for_cookies.RepresentativeUrl().spec();
  char* redirect_url = nullptr;
  bool add_gpc = false;

  const bool block = callbacks_->on_evaluate_url_request(
      callbacks_->user_data, url_str.c_str(), first_party.c_str(), "other",
      is_incognito_, &redirect_url, &add_gpc);

  if (add_gpc) {
    request->headers.SetHeader("Sec-GPC", "1");
  }

  if (redirect_url) {
    GURL next(redirect_url);
    if (callbacks_->on_free_buffer) {
      callbacks_->on_free_buffer(callbacks_->user_data, redirect_url);
    }
    if (next.is_valid()) {
      request->url = next;
    }
  }

  if (block && delegate_) {
    delegate_->CancelWithError(net::ERR_BLOCKED_BY_CLIENT,
                               "Blocked by Kestrel Privacy");
  }
}

void KestrelURLLoaderThrottle::WillRedirectRequest(
    net::RedirectInfo* redirect_info,
    const network::mojom::URLResponseHead& response_head,
    bool* defer,
    network::HttpRequestHeadersUpdateParams* headers_update_params) {
  if (!redirect_info || !redirect_info->new_url.SchemeIsHTTPOrHTTPS() ||
      !callbacks_ || !callbacks_->on_evaluate_url_request) {
    return;
  }

  const std::string url_str = redirect_info->new_url.spec();
  const std::string first_party = redirect_info->new_site_for_cookies.RepresentativeUrl().spec();
  char* redirect_url = nullptr;
  bool add_gpc = false;

  const bool block = callbacks_->on_evaluate_url_request(
      callbacks_->user_data, url_str.c_str(), first_party.c_str(), "other",
      is_incognito_, &redirect_url, &add_gpc);

  if (redirect_url) {
    GURL next(redirect_url);
    if (callbacks_->on_free_buffer) {
      callbacks_->on_free_buffer(callbacks_->user_data, redirect_url);
    }
    if (next.is_valid()) {
      redirect_info->new_url = next;
    }
  }

  if (block && delegate_) {
    delegate_->CancelWithError(net::ERR_BLOCKED_BY_CLIENT,
                               "Blocked by Kestrel Privacy");
  }
}

}  // namespace kestrel

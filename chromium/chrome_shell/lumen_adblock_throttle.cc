// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/kestrel_shell/lumen_adblock_throttle.h"

#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/ui/kestrel_shell/lumen_adblock_tab_helper.h"
#include "content/public/browser/browser_thread.h"
#include "net/base/net_errors.h"
#include "services/network/public/cpp/http_request_headers_update_params.h"
#include "services/network/public/cpp/resource_request.h"

namespace lumen {

namespace {

GURL InitiatorForRequest(const network::ResourceRequest& request) {
  if (request.request_initiator.has_value() &&
      !request.request_initiator->opaque()) {
    return request.request_initiator->GetURL();
  }
  if (!request.site_for_cookies.IsNull()) {
    return request.site_for_cookies.RepresentativeUrl();
  }
  return request.url;
}

}  // namespace

LumenAdblockURLLoaderThrottle::LumenAdblockURLLoaderThrottle(
    scoped_refptr<const AdblockSnapshotHolder> snapshot_holder,
    content::FrameTreeNodeId frame_tree_node_id)
    : snapshot_holder_(std::move(snapshot_holder)),
      frame_tree_node_id_(frame_tree_node_id) {}

LumenAdblockURLLoaderThrottle::~LumenAdblockURLLoaderThrottle() = default;

void LumenAdblockURLLoaderThrottle::WillStartRequest(
    network::ResourceRequest* request,
    bool* defer) {
  if (!request->url.SchemeIsHTTPOrHTTPS() || !snapshot_holder_) {
    return;
  }
  const AdblockSnapshot snapshot = snapshot_holder_->Get();
  if (!snapshot.engine) {
    return;
  }

  const GURL initiator = InitiatorForRequest(*request);
  const AdblockLevel level = snapshot.EffectiveLevelFor(initiator);
  if (level == AdblockLevel::kNoRestriction) {
    return;
  }

  // Strip tracking query parameters in Moderate & Strict modes.
  if (snapshot.strip_tracking_params) {
    if (std::optional<GURL> cleaned =
            LumenAdblockEngine::StripTrackingParams(request->url, level)) {
      request->url = *cleaned;
      content::GetUIThreadTaskRunner({})->PostTask(
          FROM_HERE,
          base::BindOnce(&LumenAdblockTabHelper::RecordParamStrippedOnUI,
                         frame_tree_node_id_));
    }
  }

  // Inject Global Privacy Control header in Strict mode.
  if (snapshot.send_gpc && level == AdblockLevel::kStrict) {
    request->headers.SetHeader("Sec-GPC", "1");
  }

  auto resource_type =
      static_cast<blink::mojom::ResourceType>(request->resource_type);
  AdblockMatchResult match = snapshot.engine->MatchNetwork(
      request->url, initiator, resource_type, level);
  if (match.blocked) {
    content::GetUIThreadTaskRunner({})->PostTask(
        FROM_HERE,
        base::BindOnce(&LumenAdblockTabHelper::RecordBlockedOnUI,
                       frame_tree_node_id_, std::string(request->url.host()),
                       match.category));
    // Defer cancellation to the next turn of the current task runner so
    // callers like KeepAliveURLLoader::StartInternal finish storing
    // ThrottlingURLLoader before CancelWithStatus deletes `this`.
    *defer = true;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&LumenAdblockURLLoaderThrottle::CancelDeferred,
                       weak_factory_.GetWeakPtr()));
    return;
  }
}

void LumenAdblockURLLoaderThrottle::CancelDeferred() {
  if (delegate_) {
    delegate_->CancelWithError(net::ERR_BLOCKED_BY_CLIENT, "LumenAdblock");
  }
}

void LumenAdblockURLLoaderThrottle::WillRedirectRequest(
    net::RedirectInfo* redirect_info,
    const network::mojom::URLResponseHead& response_head,
    bool* defer,
    network::HttpRequestHeadersUpdateParams* headers_update_params) {
  if (!redirect_info->new_url.SchemeIsHTTPOrHTTPS() || !snapshot_holder_) {
    return;
  }
  const AdblockSnapshot snapshot = snapshot_holder_->Get();
  if (!snapshot.engine) {
    return;
  }

  const AdblockLevel level =
      snapshot.EffectiveLevelFor(redirect_info->new_site_for_cookies.RepresentativeUrl());
  if (level == AdblockLevel::kNoRestriction) {
    return;
  }

  if (level == AdblockLevel::kStrict && headers_update_params) {
    headers_update_params->modified_headers.SetHeader("Sec-GPC", "1");
  }

  AdblockMatchResult match = snapshot.engine->MatchNetwork(
      redirect_info->new_url,
      redirect_info->new_site_for_cookies.RepresentativeUrl(),
      blink::mojom::ResourceType::kSubResource, level);
  if (match.blocked) {
    content::GetUIThreadTaskRunner({})->PostTask(
        FROM_HERE,
        base::BindOnce(&LumenAdblockTabHelper::RecordBlockedOnUI,
                       frame_tree_node_id_,
                       std::string(redirect_info->new_url.host()),
                       match.category));
    *defer = true;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&LumenAdblockURLLoaderThrottle::CancelDeferred,
                       weak_factory_.GetWeakPtr()));
  }
}

}  // namespace lumen

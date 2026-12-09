// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/kestrel_shell/lumen_adblock_url_loader_factory.h"

#include <optional>
#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/kestrel_shell/lumen_adblock_tab_helper.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/render_frame_host.h"
#include "net/base/net_errors.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/url_loader_completion_status.h"
#include "services/network/public/mojom/url_loader.mojom.h"
#include "third_party/blink/public/mojom/loader/resource_load_info.mojom-shared.h"

namespace lumen {

namespace {

GURL InitiatorForSubresource(const network::ResourceRequest& request) {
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

LumenAdblockProxyingURLLoaderFactory::LumenAdblockProxyingURLLoaderFactory(
    mojo::PendingReceiver<network::mojom::URLLoaderFactory> loader_receiver,
    mojo::PendingRemote<network::mojom::URLLoaderFactory> target_factory_remote,
    scoped_refptr<const AdblockSnapshotHolder> snapshot_holder,
    content::FrameTreeNodeId frame_tree_node_id,
    base::SelfDeletingPassKey pass_key)
    : network::SelfDeletingURLLoaderFactory(std::move(loader_receiver),
                                            pass_key),
      snapshot_holder_(std::move(snapshot_holder)),
      frame_tree_node_id_(frame_tree_node_id) {
  target_factory_.Bind(std::move(target_factory_remote));
  target_factory_.set_disconnect_handler(base::BindOnce(
      &LumenAdblockProxyingURLLoaderFactory::OnTargetFactoryError,
      base::Unretained(this)));
}

LumenAdblockProxyingURLLoaderFactory::~LumenAdblockProxyingURLLoaderFactory() =
    default;

// static
void LumenAdblockProxyingURLLoaderFactory::MaybeProxyRequest(
    content::BrowserContext* browser_context,
    content::RenderFrameHost* frame,
    network::URLLoaderFactoryBuilder& factory_builder) {
  if (!browser_context) {
    return;
  }
  Profile* profile = Profile::FromBrowserContext(browser_context);
  auto* service = LumenAdblockService::GetForProfile(profile);
  if (!service) {
    return;
  }

  content::FrameTreeNodeId ftn_id =
      frame ? frame->GetFrameTreeNodeId() : content::FrameTreeNodeId();
  auto [receiver, remote] = factory_builder.Append();
  base::MakeSelfDeleting<LumenAdblockProxyingURLLoaderFactory>(
      std::move(receiver), std::move(remote), service->GetSnapshotHolder(),
      ftn_id);
}

void LumenAdblockProxyingURLLoaderFactory::CreateLoaderAndStart(
    mojo::PendingReceiver<network::mojom::URLLoader> loader_receiver,
    int32_t request_id,
    uint32_t options,
    const network::ResourceRequest& request,
    mojo::PendingRemote<network::mojom::URLLoaderClient> client,
    const net::MutableNetworkTrafficAnnotationTag& traffic_annotation) {
  if (request.url.SchemeIsHTTPOrHTTPS() && snapshot_holder_) {
    const AdblockSnapshot snapshot = snapshot_holder_->Get();
    if (snapshot.engine) {
      const GURL initiator = InitiatorForSubresource(request);
      const AdblockLevel level = snapshot.EffectiveLevelFor(initiator);
      if (level != AdblockLevel::kNoRestriction) {
        std::optional<GURL> cleaned =
            snapshot.strip_tracking_params
                ? LumenAdblockEngine::StripTrackingParams(request.url, level)
                : std::nullopt;
        const GURL& effective_url = cleaned ? *cleaned : request.url;

        auto resource_type =
            static_cast<blink::mojom::ResourceType>(request.resource_type);
        AdblockMatchResult match = snapshot.engine->MatchNetwork(
            effective_url, initiator, resource_type, level);
        if (match.blocked) {
          if (cleaned) {
            LumenAdblockTabHelper::RecordParamStrippedOnUI(frame_tree_node_id_);
          }
          LumenAdblockTabHelper::RecordBlockedOnUI(
              frame_tree_node_id_, std::string(effective_url.host()),
              match.category);
          mojo::Remote<network::mojom::URLLoaderClient> client_remote(
              std::move(client));
          client_remote->OnComplete(
              network::URLLoaderCompletionStatus(net::ERR_BLOCKED_BY_CLIENT));
          return;
        }

        if (cleaned || (snapshot.send_gpc && level == AdblockLevel::kStrict)) {
          network::ResourceRequest modified_request = request;
          if (cleaned) {
            modified_request.url = *cleaned;
            LumenAdblockTabHelper::RecordParamStrippedOnUI(frame_tree_node_id_);
          }
          if (snapshot.send_gpc && level == AdblockLevel::kStrict) {
            modified_request.headers.SetHeader("Sec-GPC", "1");
          }
          target_factory_->CreateLoaderAndStart(
              std::move(loader_receiver), request_id, options, modified_request,
              std::move(client), traffic_annotation);
          return;
        }
      }
    }
  }

  target_factory_->CreateLoaderAndStart(std::move(loader_receiver), request_id,
                                        options, request, std::move(client),
                                        traffic_annotation);
}

void LumenAdblockProxyingURLLoaderFactory::OnTargetFactoryError() {
  DisconnectReceiversAndDestroy();
}

}  // namespace lumen

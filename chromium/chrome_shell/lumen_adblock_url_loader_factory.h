// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_ADBLOCK_URL_LOADER_FACTORY_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_ADBLOCK_URL_LOADER_FACTORY_H_

#include "base/memory/scoped_refptr.h"
#include "chrome/browser/ui/kestrel_shell/lumen_adblock_service.h"
#include "content/public/browser/frame_tree_node_id.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/remote.h"
#include "services/network/public/cpp/self_deleting_url_loader_factory.h"
#include "services/network/public/cpp/url_loader_factory_builder.h"
#include "services/network/public/mojom/url_loader_factory.mojom.h"

namespace content {
class BrowserContext;
class RenderFrameHost;
}  // namespace content

namespace lumen {

// Proxies Renderer/Worker subresource URLLoaderFactory instances so every
// subresource request (scripts, images, XHR/fetch, frames, beacons) is
// checked against Brave's adblock-rust engine, stripped of tracking params,
// and tagged with Sec-GPC in Strict mode.
class LumenAdblockProxyingURLLoaderFactory
    : public network::SelfDeletingURLLoaderFactory {
 public:
  LumenAdblockProxyingURLLoaderFactory(
      mojo::PendingReceiver<network::mojom::URLLoaderFactory> loader_receiver,
      mojo::PendingRemote<network::mojom::URLLoaderFactory>
          target_factory_remote,
      scoped_refptr<const AdblockSnapshotHolder> snapshot_holder,
      content::FrameTreeNodeId frame_tree_node_id,
      base::SelfDeletingPassKey pass_key);
  LumenAdblockProxyingURLLoaderFactory(
      const LumenAdblockProxyingURLLoaderFactory&) = delete;
  LumenAdblockProxyingURLLoaderFactory& operator=(
      const LumenAdblockProxyingURLLoaderFactory&) = delete;

  static void MaybeProxyRequest(
      content::BrowserContext* browser_context,
      content::RenderFrameHost* frame,
      network::URLLoaderFactoryBuilder& factory_builder);

  // network::mojom::URLLoaderFactory:
  void CreateLoaderAndStart(
      mojo::PendingReceiver<network::mojom::URLLoader> loader_receiver,
      int32_t request_id,
      uint32_t options,
      const network::ResourceRequest& request,
      mojo::PendingRemote<network::mojom::URLLoaderClient> client,
      const net::MutableNetworkTrafficAnnotationTag& traffic_annotation)
      override;

 private:
  ~LumenAdblockProxyingURLLoaderFactory() override;

  void OnTargetFactoryError();

  mojo::Remote<network::mojom::URLLoaderFactory> target_factory_;
  scoped_refptr<const AdblockSnapshotHolder> snapshot_holder_;
  content::FrameTreeNodeId frame_tree_node_id_;
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_ADBLOCK_URL_LOADER_FACTORY_H_

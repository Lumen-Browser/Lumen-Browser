// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_ADBLOCK_THROTTLE_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_ADBLOCK_THROTTLE_H_

#include "base/memory/weak_ptr.h"
#include "chrome/browser/ui/kestrel_shell/lumen_adblock_service.h"
#include "content/public/browser/frame_tree_node_id.h"
#include "third_party/blink/public/common/loader/url_loader_throttle.h"

namespace lumen {

// URLLoaderThrottle that intercepts HTTP/HTTPS requests for network adblocking,
// tracking parameter stripping, and Sec-GPC header injection.
class LumenAdblockURLLoaderThrottle : public blink::URLLoaderThrottle {
 public:
  LumenAdblockURLLoaderThrottle(
      scoped_refptr<const AdblockSnapshotHolder> snapshot_holder,
      content::FrameTreeNodeId frame_tree_node_id);
  LumenAdblockURLLoaderThrottle(const LumenAdblockURLLoaderThrottle&) = delete;
  LumenAdblockURLLoaderThrottle& operator=(
      const LumenAdblockURLLoaderThrottle&) = delete;
  ~LumenAdblockURLLoaderThrottle() override;

  // blink::URLLoaderThrottle:
  void WillStartRequest(network::ResourceRequest* request,
                        bool* defer) override;
  void WillRedirectRequest(
      net::RedirectInfo* redirect_info,
      const network::mojom::URLResponseHead& response_head,
      bool* defer,
      network::HttpRequestHeadersUpdateParams* headers_update_params) override;

 private:
  void CancelDeferred();

  scoped_refptr<const AdblockSnapshotHolder> snapshot_holder_;
  content::FrameTreeNodeId frame_tree_node_id_;
  base::WeakPtrFactory<LumenAdblockURLLoaderThrottle> weak_factory_{this};
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_ADBLOCK_THROTTLE_H_

// Copyright 2026 Kestrel Browser Authors.
// DevTools manager delegate & frontend bindings for docked Inspect Element.

#ifndef KESTREL_EMBEDDER_DEVTOOLS_H_
#define KESTREL_EMBEDDER_DEVTOOLS_H_

#include <cstdint>
#include <memory>
#include <string>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/values.h"
#include "content/public/browser/devtools_agent_host.h"
#include "content/public/browser/devtools_agent_host_client.h"
#include "content/public/browser/devtools_frontend_host.h"
#include "content/public/browser/devtools_manager_delegate.h"
#include "content/public/browser/web_contents_observer.h"
#include "url/gurl.h"

namespace content {
class BrowserContext;
class NavigationHandle;
class WebContents;
}  // namespace content

namespace kestrel {

class KestrelDevToolsManagerDelegate : public content::DevToolsManagerDelegate {
 public:
  KestrelDevToolsManagerDelegate();
  ~KestrelDevToolsManagerDelegate() override;

  static void EnsureHttpHandlerStarted(content::BrowserContext* context);
  static GURL GetFrontendURL();

  // content::DevToolsManagerDelegate:
  bool HasBundledFrontendResources() override;
};

class KestrelDevToolsBindings : public content::WebContentsObserver,
                                public content::DevToolsAgentHostClient {
 public:
  using InspectedBoundsCallback = base::RepeatingCallback<void(int, int, int, int)>;

  KestrelDevToolsBindings(content::WebContents* devtools_contents,
                          content::WebContents* inspected_contents,
                          base::OnceClosure on_close,
                          InspectedBoundsCallback on_inspected_bounds = {});
  KestrelDevToolsBindings(const KestrelDevToolsBindings&) = delete;
  KestrelDevToolsBindings& operator=(const KestrelDevToolsBindings&) = delete;
  ~KestrelDevToolsBindings() override;

  void InspectElementAt(int x, int y);
  void SetDarkMode(bool dark);
  content::WebContents* inspected_contents() const {
    return inspected_contents_;
  }

 private:
  // content::WebContentsObserver:
  void ReadyToCommitNavigation(
      content::NavigationHandle* navigation_handle) override;
  void PrimaryMainDocumentElementAvailable() override;
  void WebContentsDestroyed() override;

  // content::DevToolsAgentHostClient:
  void AgentHostClosed(content::DevToolsAgentHost* agent_host) override;
  void DispatchProtocolMessage(content::DevToolsAgentHost* agent_host,
                               base::span<const uint8_t> message) override;

  void HandleMessageFromDevToolsFrontend(base::DictValue message);
  void CallClientFunction(const std::string& object_name,
                          const std::string& method_name,
                          base::Value arg1 = {},
                          base::Value arg2 = {});
  void SendMessageAck(int request_id, base::DictValue arg);
  void Attach();

  raw_ptr<content::WebContents> inspected_contents_;
  base::OnceClosure on_close_;
  InspectedBoundsCallback on_inspected_bounds_;
  scoped_refptr<content::DevToolsAgentHost> agent_host_;
  std::unique_ptr<content::DevToolsFrontendHost> frontend_host_;
  base::DictValue preferences_;
  int inspect_x_ = -1;
  int inspect_y_ = -1;
};

}  // namespace kestrel

#endif  // KESTREL_EMBEDDER_DEVTOOLS_H_

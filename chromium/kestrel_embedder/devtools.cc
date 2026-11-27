// Copyright 2026 Kestrel Browser Authors.

#include "chromium/kestrel_embedder/devtools.h"

#include <atomic>
#include <string_view>
#include <utility>

#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/devtools_socket_factory.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "net/base/ip_endpoint.h"
#include "net/base/net_errors.h"
#include "net/socket/tcp_server_socket.h"

namespace kestrel {

namespace {

std::atomic<int> g_devtools_port{0};
std::atomic<bool> g_devtools_started{false};
constexpr size_t kMaxChunkSize = 16 * 1024 * 1024;

class KestrelDevToolsSocketFactory : public content::DevToolsSocketFactory {
 public:
  KestrelDevToolsSocketFactory() = default;
  ~KestrelDevToolsSocketFactory() override = default;

 private:
  std::unique_ptr<net::ServerSocket> CreateForHttpServer() override {
    auto socket = std::make_unique<net::TCPServerSocket>(
        nullptr, net::NetLogSource());
    if (socket->ListenWithAddressAndPort("127.0.0.1", 0, 10) != net::OK) {
      return nullptr;
    }
    net::IPEndPoint endpoint;
    if (socket->GetLocalAddress(&endpoint) == net::OK) {
      g_devtools_port.store(endpoint.port());
    }
    return socket;
  }

  std::unique_ptr<net::ServerSocket> CreateForTethering(
      std::string* out_name) override {
    return nullptr;
  }
};

}  // namespace

KestrelDevToolsManagerDelegate::KestrelDevToolsManagerDelegate() = default;
KestrelDevToolsManagerDelegate::~KestrelDevToolsManagerDelegate() = default;

// static
void KestrelDevToolsManagerDelegate::EnsureHttpHandlerStarted(
    content::BrowserContext* context) {
  if (!context || g_devtools_started.exchange(true)) {
    return;
  }
  content::DevToolsAgentHost::StartRemoteDebuggingServer(
      std::make_unique<KestrelDevToolsSocketFactory>(), context->GetPath(),
      base::FilePath());
}

// static
GURL KestrelDevToolsManagerDelegate::GetFrontendURL() {
  const int port = g_devtools_port.load();
  if (port <= 0) {
    return GURL("about:blank");
  }
  return GURL("http://127.0.0.1:" + base::NumberToString(port) +
              "/devtools/devtools_app.html?targetType=tab");
}

bool KestrelDevToolsManagerDelegate::HasBundledFrontendResources() {
  return true;
}

KestrelDevToolsBindings::KestrelDevToolsBindings(
    content::WebContents* devtools_contents,
    content::WebContents* inspected_contents,
    base::OnceClosure on_close)
    : content::WebContentsObserver(devtools_contents),
      inspected_contents_(inspected_contents),
      on_close_(std::move(on_close)) {}

KestrelDevToolsBindings::~KestrelDevToolsBindings() {
  if (agent_host_) {
    agent_host_->DetachClient(this);
    agent_host_ = nullptr;
  }
}

void KestrelDevToolsBindings::InspectElementAt(int x, int y) {
  if (agent_host_ && inspected_contents_) {
    agent_host_->InspectElement(inspected_contents_->GetFocusedFrame(), x, y);
  } else {
    inspect_x_ = x;
    inspect_y_ = y;
  }
}

void KestrelDevToolsBindings::ReadyToCommitNavigation(
    content::NavigationHandle* navigation_handle) {
  if (!navigation_handle || !navigation_handle->IsInPrimaryMainFrame()) {
    return;
  }
  frontend_host_ = content::DevToolsFrontendHost::Create(
      navigation_handle->GetRenderFrameHost(),
      base::BindRepeating(
          &KestrelDevToolsBindings::HandleMessageFromDevToolsFrontend,
          base::Unretained(this)));
}

void KestrelDevToolsBindings::PrimaryMainDocumentElementAvailable() {
  Attach();
}

void KestrelDevToolsBindings::WebContentsDestroyed() {
  if (agent_host_) {
    agent_host_->DetachClient(this);
    agent_host_ = nullptr;
  }
}

void KestrelDevToolsBindings::Attach() {
  if (!inspected_contents_) return;
  if (agent_host_) {
    agent_host_->DetachClient(this);
  }
  agent_host_ =
      content::DevToolsAgentHost::GetOrCreateForTab(inspected_contents_);
  agent_host_->AttachClient(this);
  if (inspect_x_ >= 0 && inspect_y_ >= 0) {
    agent_host_->InspectElement(inspected_contents_->GetFocusedFrame(),
                                inspect_x_, inspect_y_);
    inspect_x_ = -1;
    inspect_y_ = -1;
  }
}

void KestrelDevToolsBindings::AgentHostClosed(
    content::DevToolsAgentHost* agent_host) {
  agent_host_ = nullptr;
  if (on_close_) {
    std::move(on_close_).Run();
  }
}

void KestrelDevToolsBindings::DispatchProtocolMessage(
    content::DevToolsAgentHost* agent_host,
    base::span<const uint8_t> message) {
  std::string_view str_message(reinterpret_cast<const char*>(message.data()),
                               message.size());
  if (str_message.length() < kMaxChunkSize) {
    CallClientFunction("DevToolsAPI", "dispatchMessage",
                       base::Value(std::string(str_message)));
  } else {
    size_t total_size = str_message.length();
    for (size_t pos = 0; pos < total_size; pos += kMaxChunkSize) {
      std::string_view chunk = str_message.substr(pos, kMaxChunkSize);
      CallClientFunction(
          "DevToolsAPI", "dispatchMessageChunk",
          base::Value(std::string(chunk)),
          base::Value(base::NumberToString(pos ? 0 : total_size)));
    }
  }
}

void KestrelDevToolsBindings::HandleMessageFromDevToolsFrontend(
    base::DictValue message) {
  const std::string* method = message.FindString("method");
  if (!method) return;

  int request_id = message.FindInt("id").value_or(0);
  base::ListValue* params_value = message.FindList("params");
  base::ListValue params;
  if (params_value) {
    params = std::move(*params_value);
  }

  if (*method == "dispatchProtocolMessage" && params.size() == 1) {
    const std::string* protocol_message = params[0].GetIfString();
    if (agent_host_ && protocol_message) {
      agent_host_->DispatchProtocolMessage(
          this, base::as_byte_span(*protocol_message));
    }
  } else if (*method == "loadCompleted") {
    CallClientFunction("DevToolsAPI", "setUseSoftMenu", base::Value(true));
  } else if (*method == "getPreferences") {
    SendMessageAck(request_id, preferences_.Clone());
    return;
  } else if (*method == "getHostConfig") {
    SendMessageAck(request_id, {});
    return;
  } else if (*method == "setPreference" && params.size() >= 2) {
    const std::string* name = params[0].GetIfString();
    if (name && params[1].is_string()) {
      preferences_.Set(*name, params[1].Clone());
    }
  } else if (*method == "removePreference" && !params.empty()) {
    const std::string* name = params[0].GetIfString();
    if (name) {
      preferences_.Remove(*name);
    }
  } else if (*method == "requestFileSystems") {
    CallClientFunction("DevToolsAPI", "fileSystemsLoaded",
                       base::Value(base::Value::Type::LIST));
  } else if (*method == "reattach") {
    if (agent_host_) {
      agent_host_->DetachClient(this);
      agent_host_->AttachClient(this);
    }
  } else if (*method == "closeWindow") {
    if (on_close_) {
      std::move(on_close_).Run();
    }
    return;
  }

  if (request_id) {
    SendMessageAck(request_id, {});
  }
}

void KestrelDevToolsBindings::CallClientFunction(
    const std::string& object_name,
    const std::string& method_name,
    base::Value arg1,
    base::Value arg2) {
  if (!web_contents() || !web_contents()->GetPrimaryMainFrame()) {
    return;
  }
  auto* rfh = web_contents()->GetPrimaryMainFrame();
  rfh->AllowInjectingJavaScript();
  base::ListValue arguments;
  if (!arg1.is_none()) {
    arguments.Append(std::move(arg1));
    if (!arg2.is_none()) {
      arguments.Append(std::move(arg2));
    }
  }
  rfh->ExecuteJavaScriptMethod(base::ASCIIToUTF16(object_name),
                               base::ASCIIToUTF16(method_name),
                               std::move(arguments), base::NullCallback());
}

void KestrelDevToolsBindings::SendMessageAck(int request_id,
                                             base::DictValue arg) {
  CallClientFunction("DevToolsAPI", "embedderMessageAck",
                     base::Value(request_id), base::Value(std::move(arg)));
}

}  // namespace kestrel

// Copyright 2026 Kestrel Browser Authors.

#include "chromium/kestrel_embedder/url_data_source.h"

#include <utility>

#include "base/memory/ref_counted_memory.h"
#include "url/gurl.h"

namespace kestrel {

KestrelURLDataSource::KestrelURLDataSource(
    const KestrelEmbedderCallbacks* callbacks)
    : callbacks_(callbacks) {}

KestrelURLDataSource::~KestrelURLDataSource() = default;

std::string KestrelURLDataSource::GetSource() {
  return "kestrel://";
}

void KestrelURLDataSource::StartDataRequest(
    const GURL& url,
    const content::WebContents::Getter& wc_getter,
    GotDataCallback callback) {
  if (!callbacks_ || !callbacks_->on_internal_resource_request) {
    std::move(callback).Run(nullptr);
    return;
  }

  uint16_t status = 404;
  char* mime = nullptr;
  char* csp = nullptr;
  uint8_t* body = nullptr;
  size_t body_len = 0;

  const bool handled = callbacks_->on_internal_resource_request(
      callbacks_->user_data, url.spec().c_str(), &status, &mime, &csp, &body,
      &body_len);

  scoped_refptr<base::RefCountedBytes> bytes;
  if (handled && body != nullptr && body_len > 0) {
    std::vector<uint8_t> vec(body, body + body_len);
    bytes = base::MakeRefCounted<base::RefCountedBytes>(std::move(vec));
  }

  if (callbacks_->on_free_buffer) {
    if (mime) callbacks_->on_free_buffer(callbacks_->user_data, mime);
    if (csp) callbacks_->on_free_buffer(callbacks_->user_data, csp);
    if (body) callbacks_->on_free_buffer(callbacks_->user_data, body);
  }

  std::move(callback).Run(bytes);
}

std::string KestrelURLDataSource::GetMimeType(const GURL& url) {
  if (url.host() == "ipc") {
    return "application/json";
  }
  return "text/html";
}

bool KestrelURLDataSource::AllowCaching() {
  return false;
}

bool KestrelURLDataSource::ShouldAddContentSecurityPolicy() {
  return true;
}

std::string KestrelURLDataSource::GetContentSecurityPolicy(
    network::mojom::CSPDirectiveName directive) {
  switch (directive) {
    case network::mojom::CSPDirectiveName::DefaultSrc:
      return "default-src 'self';";
    case network::mojom::CSPDirectiveName::ScriptSrc:
      return "script-src 'self' 'unsafe-inline';";
    case network::mojom::CSPDirectiveName::StyleSrc:
      return "style-src 'self' 'unsafe-inline';";
    case network::mojom::CSPDirectiveName::ImgSrc:
      return "img-src 'self' data:;";
    case network::mojom::CSPDirectiveName::ObjectSrc:
      return "object-src 'none';";
    case network::mojom::CSPDirectiveName::BaseURI:
      return "base-uri 'none';";
    default:
      return content::URLDataSource::GetContentSecurityPolicy(directive);
  }
}

bool KestrelURLDataSource::ShouldServiceRequest(
    const GURL& url,
    content::BrowserContext* browser_context,
    int render_process_id) {
  // AGENTS.md §9.2: Strictly service only kestrel:// scheme requests.
  return url.SchemeIs("kestrel");
}

bool KestrelURLDataSource::ShouldServeMimeTypeAsContentTypeHeader() {
  return true;
}

}  // namespace kestrel

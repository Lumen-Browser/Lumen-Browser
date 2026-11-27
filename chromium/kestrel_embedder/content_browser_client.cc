// Copyright 2026 Kestrel Browser Authors.

#include "chromium/kestrel_embedder/content_browser_client.h"

#include <utility>

#include <atomic>

#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "build/build_config.h"
#include "chromium/kestrel_embedder/devtools.h"
#include "chromium/kestrel_embedder/url_loader_throttle.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/browser_task_traits.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/certificate_request_result_type.h"
#include "content/public/browser/login_delegate.h"
#include "net/cert/x509_certificate.h"
#include "net/http/http_response_headers.h"
#include "net/ssl/ssl_info.h"
#include "third_party/blink/public/common/web_preferences/web_preferences.h"
#include "third_party/blink/public/mojom/css/preferred_color_scheme.mojom-shared.h"
#include "url/gurl.h"

namespace kestrel {

namespace {

class KestrelLoginDelegate : public content::LoginDelegate {
 public:
  KestrelLoginDelegate(LoginAuthRequiredCallback callback) {
    // Never supply credentials implicitly; cancel asynchronously so
    // Browser/Login prompt can be wired interactively without reentrancy.
    content::GetUIThreadTaskRunner({})->PostTask(
        FROM_HERE,
        base::BindOnce(
            [](LoginAuthRequiredCallback cb) {
              std::move(cb).Run(std::nullopt);
            },
            std::move(callback)));
  }
  ~KestrelLoginDelegate() override = default;
};

}  // namespace

KestrelContentBrowserClient::KestrelContentBrowserClient(
    const KestrelEmbedderCallbacks* callbacks)
    : callbacks_(callbacks) {}

KestrelContentBrowserClient::~KestrelContentBrowserClient() = default;

void KestrelContentBrowserClient::GetAdditionalWebUISchemes(
    std::vector<std::string>* additional_schemes) {
  if (additional_schemes) {
    additional_schemes->push_back("kestrel");
  }
}

bool KestrelContentBrowserClient::IsInternalScheme(const GURL& url) {
  return url.SchemeIs("kestrel");
}

std::string KestrelContentBrowserClient::GetProduct() {
  return "Chrome/158.0.0.0";
}

std::string KestrelContentBrowserClient::GetUserAgent() {
#if BUILDFLAG(IS_MAC)
  return "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/537.36 "
         "(KHTML, like Gecko) Chrome/158.0.0.0 Safari/537.36";
#elif BUILDFLAG(IS_WIN)
  return "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
         "(KHTML, like Gecko) Chrome/158.0.0.0 Safari/537.36";
#else
  return "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 "
         "(KHTML, like Gecko) Chrome/158.0.0.0 Safari/537.36";
#endif
}

blink::UserAgentMetadata KestrelContentBrowserClient::GetUserAgentMetadata() {
  blink::UserAgentMetadata metadata;
  metadata.brand_version_list.emplace_back("Chromium", "158");
  metadata.brand_version_list.emplace_back("Google Chrome", "158");
  metadata.brand_version_list.emplace_back("Not:A-Brand", "99");
  metadata.brand_full_version_list.emplace_back("Chromium", "158.0.0.0");
  metadata.brand_full_version_list.emplace_back("Google Chrome", "158.0.0.0");
  metadata.brand_full_version_list.emplace_back("Not:A-Brand", "99.0.0.0");
  metadata.full_version = "158.0.0.0";
#if BUILDFLAG(IS_MAC)
  metadata.platform = "macOS";
  metadata.platform_version = "15.0.0";
#elif BUILDFLAG(IS_WIN)
  metadata.platform = "Windows";
  metadata.platform_version = "10.0.0";
#else
  metadata.platform = "Linux";
  metadata.platform_version = "6.0.0";
#endif
#if defined(__aarch64__) || defined(_M_ARM64)
  metadata.architecture = "arm";
#else
  metadata.architecture = "x86";
#endif
  metadata.bitness = "64";
  metadata.wow64 = false;
  metadata.form_factors = {"Desktop"};
  return metadata;
}

std::string KestrelContentBrowserClient::GetAcceptLangs(
    content::BrowserContext* context) {
  return "en-US,en";
}

void KestrelContentBrowserClient::ConfigureNetworkContextParams(
    content::BrowserContext* context,
    bool in_memory,
    const base::FilePath& relative_partition_path,
    network::mojom::NetworkContextParams* network_context_params,
    cert_verifier::mojom::CertVerifierCreationParams*
        cert_verifier_creation_params) {
  if (network_context_params) {
    network_context_params->user_agent = GetUserAgent();
    network_context_params->accept_language = "en-US,en;q=0.9";
    network_context_params->enable_zstd = true;
  }
}

namespace {

std::atomic<bool> g_global_dark_mode{false};

}  // namespace

void KestrelContentBrowserClient::SetGlobalDarkMode(bool dark) {
  g_global_dark_mode.store(dark);
}

bool KestrelContentBrowserClient::IsGlobalDarkMode() {
  return g_global_dark_mode.load();
}

void KestrelContentBrowserClient::OverrideWebPreferences(
    content::WebContents* web_contents,
    content::SiteInstance& main_frame_site,
    blink::web_pref::WebPreferences* prefs) {
  if (prefs) {
    prefs->preferred_color_scheme =
        g_global_dark_mode.load()
            ? blink::mojom::PreferredColorScheme::kDark
            : blink::mojom::PreferredColorScheme::kLight;
  }
}

std::unique_ptr<content::DevToolsManagerDelegate>
KestrelContentBrowserClient::CreateDevToolsManagerDelegate() {
  return std::make_unique<KestrelDevToolsManagerDelegate>();
}

void KestrelContentBrowserClient::AllowCertificateError(
    content::WebContents* web_contents,
    int cert_error,
    const net::SSLInfo& ssl_info,
    const GURL& request_url,
    bool is_primary_main_frame_request,
    bool strict_enforcement,
    base::OnceCallback<void(content::CertificateRequestResultType)> callback) {
  // AGENTS.md §9.4: Never auto-bypass certificate errors; HSTS is non-bypassable.
  if (!callbacks_ || !callbacks_->on_evaluate_certificate_error ||
      !ssl_info.cert) {
    std::move(callback).Run(content::CERTIFICATE_REQUEST_RESULT_TYPE_DENY);
    return;
  }

  const net::SHA256HashValue fp =
      net::X509Certificate::CalculateFingerprint256(
          ssl_info.cert->cert_buffer());
  const std::string fp_hex = base::HexEncode(fp);
  const std::string host(request_url.host());
  const int32_t decision = callbacks_->on_evaluate_certificate_error(
      callbacks_->user_data, 0, host.c_str(), fp_hex.c_str(),
      strict_enforcement);

  if (decision == 0 && !strict_enforcement) {
    std::move(callback).Run(content::CERTIFICATE_REQUEST_RESULT_TYPE_CONTINUE);
  } else {
    std::move(callback).Run(content::CERTIFICATE_REQUEST_RESULT_TYPE_DENY);
  }
}

std::unique_ptr<content::LoginDelegate>
KestrelContentBrowserClient::CreateLoginDelegate(
    const net::AuthChallengeInfo& auth_info,
    content::WebContents* web_contents,
    content::BrowserContext* browser_context,
    const content::GlobalRequestID& request_id,
    bool is_request_for_primary_main_frame_navigation,
    bool is_request_for_navigation,
    const GURL& url,
    scoped_refptr<net::HttpResponseHeaders> response_headers,
    bool first_auth_attempt,
    content::GuestPageHolder* guest_page_holder,
    content::LoginDelegate::LoginAuthRequiredCallback auth_required_callback) {
  return std::make_unique<KestrelLoginDelegate>(
      std::move(auth_required_callback));
}

std::vector<std::unique_ptr<blink::URLLoaderThrottle>>
KestrelContentBrowserClient::CreateURLLoaderThrottles(
    const network::ResourceRequest& request,
    content::BrowserContext* browser_context,
    const base::RepeatingCallback<content::WebContents*()>& wc_getter,
    content::NavigationUIData* navigation_ui_data,
    content::FrameTreeNodeId frame_tree_node_id,
    std::optional<int64_t> navigation_id) {
  std::vector<std::unique_ptr<blink::URLLoaderThrottle>> throttles;
  const bool incognito = browser_context && browser_context->IsOffTheRecord();
  throttles.push_back(
      std::make_unique<KestrelURLLoaderThrottle>(incognito, callbacks_));
  return throttles;
}

}  // namespace kestrel

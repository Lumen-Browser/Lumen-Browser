// Copyright 2026 Kestrel Browser Authors.

#include "chromium/kestrel_embedder/window_shell.h"
#include "content/public/browser/render_widget_host_view.h"
#include "ui/compositor/layer.h"

#include <algorithm>
#include <utility>

#include "base/base64.h"
#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/strings/escape.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/values.h"
#include "build/build_config.h"
#include "chromium/kestrel_embedder/devtools.h"
#include "content/public/browser/browser_context.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/ssl_status.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/common/isolated_world_ids.h"
#include "net/cert/asn1_util.h"
#include "net/cert/x509_certificate.h"
#include "net/cert/x509_util.h"
#include "third_party/blink/public/mojom/devtools/console_message.mojom.h"
#include "third_party/boringssl/src/pki/signature_algorithm.h"

#if BUILDFLAG(IS_MAC)
#include <CommonCrypto/CommonDigest.h>
#endif
#include "ui/base/hit_test.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/window/frame_view.h"
#include "url/gurl.h"

#if defined(KESTREL_WITH_CHROME_DEVTOOLS)
#include "chrome/browser/devtools/devtools_window.h"
#endif

namespace kestrel {

namespace {

// Phase C.2: Custom FrameView providing frameless caption drag region on the
// top 42px tabstrip across macOS, Windows (WM_NCHITTEST / HTCAPTION), and Linux.
class KestrelFrameView : public views::FrameView {
 public:
  explicit KestrelFrameView(views::Widget* widget) : widget_(widget) {}
  ~KestrelFrameView() override = default;

  gfx::Rect GetBoundsForClientView() const override { return bounds(); }

  gfx::Rect GetWindowBoundsForClientBounds(
      const gfx::Rect& client_bounds) const override {
    return client_bounds;
  }

  int NonClientHitTest(const gfx::Point& point) override {
    return widget_->client_view()->NonClientHitTest(point);
  }

  void GetWindowMask(const gfx::Size& size, SkPath* window_mask) override {}
  void ResetWindowControls() override {}
  void UpdateWindowIcon() override {}
  void UpdateWindowTitle() override {}
  void SizeConstraintsChanged() override {}

 private:
  raw_ptr<views::Widget> widget_;
};

}  // namespace

class ChromeIpcObserver : public content::WebContentsObserver {
 public:
  ChromeIpcObserver(content::WebContents* web_contents,
                    uint64_t window_id,
                    const KestrelEmbedderCallbacks* callbacks)
      : content::WebContentsObserver(web_contents),
        window_id_(window_id),
        callbacks_(callbacks) {}
  ~ChromeIpcObserver() override = default;

  void OnDidAddMessageToConsole(
      content::RenderFrameHost* source_frame,
      blink::mojom::ConsoleMessageLevel log_level,
      const std::u16string& message,
      int32_t line_no,
      const std::u16string& source_id,
      const std::optional<std::u16string>& untrusted_stack_trace) override {
    static constexpr char16_t kPrefix[] = u"__KESTREL_IPC__:";
    if (!source_frame || !callbacks_ || !callbacks_->on_shell_ipc) {
      return;
    }
    if (!source_frame->GetLastCommittedURL().SchemeIs("kestrel")) {
      return;
    }
    if (message.rfind(kPrefix, 0) != 0) {
      return;
    }
    const std::string payload =
        base::UTF16ToUTF8(message.substr(std::char_traits<char16_t>::length(kPrefix)));
    const std::string origin = source_frame->GetLastCommittedURL().spec();
    callbacks_->on_shell_ipc(callbacks_->user_data, window_id_, 0,
                             origin.c_str(), payload.c_str());
  }

  void DidStopLoading() override {
    if (!callbacks_ || !callbacks_->on_shell_ipc || !web_contents()) {
      return;
    }
    auto* rfh = web_contents()->GetPrimaryMainFrame();
    if (!rfh || !rfh->GetLastCommittedURL().SchemeIs("kestrel")) {
      return;
    }
    const std::string origin = rfh->GetLastCommittedURL().spec();
    const std::string payload =
        "{\"type\":\"chrome_ready\",\"window_id\":" +
        std::to_string(window_id_) + "}";
    callbacks_->on_shell_ipc(callbacks_->user_data, window_id_, 0,
                             origin.c_str(), payload.c_str());
  }

 private:
  uint64_t window_id_;
  raw_ptr<const KestrelEmbedderCallbacks> callbacks_;
};

KestrelWindowShell::KestrelWindowShell(
    uint64_t window_id,
    content::BrowserContext* chrome_context,
    const KestrelEmbedderCallbacks* callbacks)
    : window_id_(window_id),
      chrome_context_(chrome_context),
      callbacks_(callbacks) {
  auto root_view = std::make_unique<views::View>();
  auto* root_layout =
      root_view->SetLayoutManager(std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kVertical));
  root_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kStretch);

  auto chrome_view = std::make_unique<views::WebView>(chrome_context_);
  chrome_view->SetPreferredSize(gfx::Size(1280, kChromeHeaderHeightPx));
  const std::string os_name =
#if BUILDFLAG(IS_MAC)
      "macos";
#elif BUILDFLAG(IS_WIN)
      "windows";
#else
      "linux";
#endif
  chrome_view->LoadInitialURL(
      GURL("kestrel://chrome?win=" + std::to_string(window_id_) +
           "&os=" + os_name));
  chrome_ipc_observer_ = std::make_unique<ChromeIpcObserver>(
      chrome_view->GetWebContents(), window_id_, callbacks_);
  chrome_webview_ = root_view->AddChildView(std::move(chrome_view));

  auto body_container = std::make_unique<views::View>();
  auto* body_layout =
      body_container->SetLayoutManager(std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kHorizontal));
  body_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kStretch);

  auto content_view = std::make_unique<views::WebView>(chrome_context_);
  content_webview_ = body_container->AddChildView(std::move(content_view));
  body_layout->SetFlexForView(content_webview_, 1);

  auto devtools_view = std::make_unique<views::WebView>(chrome_context_);
  devtools_view->SetPreferredSize(gfx::Size(420, 400));
  devtools_view->SetVisible(false);
  devtools_webview_ = body_container->AddChildView(std::move(devtools_view));

  auto* body_ptr = root_view->AddChildView(std::move(body_container));
  root_layout->SetFlexForView(body_ptr, 1);
  root_view_ = SetContentsView(std::move(root_view));
}

KestrelWindowShell::~KestrelWindowShell() {
  ClosePopover();
  CloseCertificateViewer();
}

void KestrelWindowShell::InitAndShow() {
  widget_ = std::make_unique<views::Widget>();
  views::Widget::InitParams params(
      views::Widget::InitParams::CLIENT_OWNS_WIDGET,
      views::Widget::InitParams::TYPE_WINDOW);
  params.delegate = this;
  params.bounds = gfx::Rect(100, 100, 1280, 820);
  widget_->Init(std::move(params));
  widget_->Show();
  widget_->Activate();
#if BUILDFLAG(IS_MAC)
  ConfigureMacOSFramelessWindow(widget_.get());
#endif
}

std::unique_ptr<views::FrameView> KestrelWindowShell::CreateFrameView(
    views::Widget* widget) {
  return std::make_unique<KestrelFrameView>(widget);
}

void KestrelWindowShell::CloseWindow() {
  if (widget_) {
    widget_->Close();
  }
}

void KestrelWindowShell::MinimizeWindow() {
  if (widget_) {
    widget_->Minimize();
  }
}

void KestrelWindowShell::ToggleMaximizeWindow() {
  if (!widget_) return;
  if (widget_->IsMaximized()) {
    widget_->Restore();
  } else {
    widget_->Maximize();
  }
}

void KestrelWindowShell::StartWindowDrag() {
  if (!widget_) return;
#if BUILDFLAG(IS_MAC)
  StartMacOSWindowDrag(widget_.get());
#else
  widget_->RunMoveLoop(gfx::Vector2d(), views::Widget::MoveLoopSource::kMouse,
                       views::Widget::MoveLoopEscapeBehavior::kDontHide);
#endif
}

void KestrelWindowShell::ShowTabstripContextMenu() {
  if (!widget_) return;
#if BUILDFLAG(IS_MAC)
  ShowMacOSTabstripContextMenu(widget_.get());
#endif
}

void KestrelWindowShell::ShowProfileMenu(int x,
                                         int y,
                                         const std::string& profiles_json) {
  if (!widget_) return;
#if BUILDFLAG(IS_MAC)
  ShowMacOSProfileMenu(widget_.get(), x, y, profiles_json);
#else
  (void)x;
  (void)y;
  (void)profiles_json;
#endif
}

void KestrelWindowShell::ShowSiteInfoPopover(int x,
                                             int y,
                                             const std::string& url,
                                             const std::string& blocker_level,
                                             uint64_t blocked_count,
                                             bool dark) {
  if (!widget_) return;
  if (popover_widget_ && popover_widget_->IsVisible()) {
    ClosePopover();
    return;
  }

  std::string secure = "insecure";
  if (url.rfind("kestrel://", 0) == 0) {
    secure = "internal";
  } else if (url.rfind("https://", 0) == 0) {
    secure = "secure";
  }

  std::string cert_summary;
  bool cert_valid = false;
  if (content_webview_ && content_webview_->GetWebContents()) {
    auto* entry = content_webview_->GetWebContents()
                      ->GetController()
                      .GetVisibleEntry();
    if (entry && entry->GetSSL().certificate) {
      const auto& cert = entry->GetSSL().certificate;
      const bool has_errors =
          net::IsCertStatusError(entry->GetSSL().cert_status);
      if (has_errors) {
        secure = "insecure";
      } else {
        cert_valid = true;
      }
      cert_summary = "Issued to: " + cert->subject().GetDisplayName() +
                     "\nIssuer: " + cert->issuer().GetDisplayName();
      if (has_errors) {
        cert_summary = "Certificate Error\n" + cert_summary;
      }
    }
  }

  const gfx::Rect client_bounds = widget_->GetClientAreaBoundsInScreen();
  const int pop_w = 344;
  const int pop_h = 496;

  popover_widget_ = std::make_unique<views::Widget>();
  views::Widget::InitParams params(
      views::Widget::InitParams::CLIENT_OWNS_WIDGET,
      views::Widget::InitParams::TYPE_WINDOW_FRAMELESS);
  params.parent = widget_->GetNativeView();
  params.opacity = views::Widget::InitParams::WindowOpacity::kTranslucent;
  params.shadow_type = views::Widget::InitParams::ShadowType::kDrop;
  params.bounds =
      gfx::Rect(client_bounds.x() + x, client_bounds.y() + y, pop_w, pop_h);
  popover_widget_->Init(std::move(params));

  auto pop_view = std::make_unique<views::WebView>(chrome_context_);
  const std::string pop_url =
      "kestrel://popover?mode=siteinfo&win=" + std::to_string(window_id_) +
      "&origin=" + base::EscapeQueryParamValue(url, true) +
      "&secure=" + secure + "&blocker=" + blocker_level +
      "&blocked=" + base::NumberToString(blocked_count) +
      "&dark=" + (dark ? "1" : "0") +
      "&cert_valid=" + (cert_valid ? "1" : "0") +
      "&cert=" + base::EscapeQueryParamValue(cert_summary, true);
  pop_view->LoadInitialURL(GURL(pop_url));
  if (auto* rwhv = pop_view->GetWebContents()->GetRenderWidgetHostView()) {
    rwhv->SetBackgroundColor(SK_ColorTRANSPARENT);
  }
  popover_ipc_observer_ = std::make_unique<ChromeIpcObserver>(
      pop_view->GetWebContents(), window_id_, callbacks_);
  popover_webview_ = popover_widget_->SetContentsView(std::move(pop_view));
  if (auto* layer = popover_widget_->GetLayer()) {
    layer->SetRoundedCornerRadius(gfx::RoundedCornersF(16));
    layer->SetIsFastRoundedCorner(true);
  }
  popover_observation_.Observe(popover_widget_.get());
  popover_widget_->Show();
  popover_widget_->Activate();
}

void KestrelWindowShell::OnWidgetActivationChanged(views::Widget* widget,
                                                   bool active) {
  if (widget == popover_widget_.get() && !active) {
    ClosePopover();
  }
}

void KestrelWindowShell::ClosePopover() {
  popover_observation_.Reset();
  popover_webview_ = nullptr;
  if (popover_widget_) {
    popover_widget_->Hide();
  }
  if (popover_ipc_observer_ || popover_widget_) {
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(
            [](std::unique_ptr<ChromeIpcObserver>,
               std::unique_ptr<views::Widget>) {},
            std::move(popover_ipc_observer_), std::move(popover_widget_)));
  }
}

void KestrelWindowShell::ResizePopover(int32_t width, int32_t height) {
  if (!popover_widget_) return;
  const int w = std::clamp(width, 300, 420);
  const int h = std::clamp(height, 150, 680);
  const gfx::Rect bounds = popover_widget_->GetWindowBoundsInScreen();
  popover_widget_->SetBounds(gfx::Rect(bounds.x(), bounds.y(), w, h));
}

namespace {

std::string JoinNames(const std::vector<std::string>& names) {
  return base::JoinString(names, ", ");
}

std::string FormatPrincipal(const net::CertPrincipal& p) {
  std::vector<std::string> parts;
  if (!p.common_name.empty()) parts.push_back("CN=" + p.common_name);
  if (!p.organization_names.empty()) {
    parts.push_back("O=" + JoinNames(p.organization_names));
  }
  if (!p.organization_unit_names.empty()) {
    parts.push_back("OU=" + JoinNames(p.organization_unit_names));
  }
  if (!p.locality_name.empty()) parts.push_back("L=" + p.locality_name);
  if (!p.state_or_province_name.empty()) {
    parts.push_back("ST=" + p.state_or_province_name);
  }
  if (!p.country_name.empty()) parts.push_back("C=" + p.country_name);
  return base::JoinString(parts, ", ");
}

std::string SignatureAlgorithmName(
    std::optional<bssl::SignatureAlgorithm> alg) {
  if (!alg.has_value()) return "Unknown";
  switch (*alg) {
    case bssl::SignatureAlgorithm::kRsaPkcs1Sha1:
      return "SHA-1 with RSA Encryption";
    case bssl::SignatureAlgorithm::kRsaPkcs1Sha256:
      return "SHA-256 with RSA Encryption";
    case bssl::SignatureAlgorithm::kRsaPkcs1Sha384:
      return "SHA-384 with RSA Encryption";
    case bssl::SignatureAlgorithm::kRsaPkcs1Sha512:
      return "SHA-512 with RSA Encryption";
    case bssl::SignatureAlgorithm::kEcdsaSha1:
      return "ECDSA with SHA-1";
    case bssl::SignatureAlgorithm::kEcdsaSha256:
      return "ECDSA with SHA-256";
    case bssl::SignatureAlgorithm::kEcdsaSha384:
      return "ECDSA with SHA-384";
    case bssl::SignatureAlgorithm::kEcdsaSha512:
      return "ECDSA with SHA-512";
    case bssl::SignatureAlgorithm::kRsaPssSha256:
      return "RSA-PSS with SHA-256";
    case bssl::SignatureAlgorithm::kRsaPssSha384:
      return "RSA-PSS with SHA-384";
    case bssl::SignatureAlgorithm::kRsaPssSha512:
      return "RSA-PSS with SHA-512";
    default:
      return "X.509 Signature Algorithm";
  }
}

std::string FormatColonHex(base::span<const uint8_t> bytes) {
  std::vector<std::string> parts;
  parts.reserve(bytes.size());
  for (uint8_t b : bytes) {
    parts.push_back(base::ToLowerASCII(base::HexEncode(base::span_from_ref(b))));
  }
  return base::JoinString(parts, ":");
}

base::DictValue BuildCertDict(const net::X509Certificate* cert,
                                CRYPTO_BUFFER* buf,
                                bool is_leaf) {
  base::DictValue d;
  d.Set("display_name", cert->subject().GetDisplayName());

  base::DictValue subj;
  subj.Set("cn", cert->subject().common_name);
  subj.Set("o", JoinNames(cert->subject().organization_names));
  subj.Set("ou", JoinNames(cert->subject().organization_unit_names));
  subj.Set("dn", FormatPrincipal(cert->subject()));
  d.Set("subject", std::move(subj));

  base::DictValue iss;
  iss.Set("cn", cert->issuer().common_name);
  iss.Set("o", JoinNames(cert->issuer().organization_names));
  iss.Set("ou", JoinNames(cert->issuer().organization_unit_names));
  iss.Set("dn", FormatPrincipal(cert->issuer()));
  d.Set("issuer", std::move(iss));

  d.Set("valid_start_ms",
        static_cast<double>(cert->valid_start().InMillisecondsSinceUnixEpoch()));
  d.Set("valid_expiry_ms",
        static_cast<double>(cert->valid_expiry().InMillisecondsSinceUnixEpoch()));
  d.Set("serial", FormatColonHex(cert->serial_number()));
  d.Set("sig_alg", SignatureAlgorithmName(cert->signature_algorithm()));

  const net::SHA256HashValue cert_fp =
      net::X509Certificate::CalculateFingerprint256(buf);
  d.Set("sha256_cert", base::ToLowerASCII(base::HexEncode(cert_fp)));

  std::string spki_hex;
  std::string_view spki_view;
  if (net::asn1::ExtractSPKIFromDERCert(
          net::x509_util::CryptoBufferAsStringPiece(buf), &spki_view)) {
#if BUILDFLAG(IS_MAC)
    uint8_t digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(spki_view.data(), static_cast<CC_LONG>(spki_view.size()), digest);
    spki_hex = base::ToLowerASCII(base::HexEncode(digest));
#endif
  }
  d.Set("sha256_spki", spki_hex);

  size_t key_bits = 0;
  net::X509Certificate::PublicKeyType key_type =
      net::X509Certificate::kPublicKeyTypeUnknown;
  net::X509Certificate::GetPublicKeyInfo(buf, &key_bits, &key_type);
  std::string key_desc = "Unknown";
  if (key_type == net::X509Certificate::kPublicKeyTypeRSA) {
    key_desc = "RSA (" + base::NumberToString(key_bits) + " bits)";
  } else if (key_type == net::X509Certificate::kPublicKeyTypeECDSA) {
    key_desc = "ECDSA (" + base::NumberToString(key_bits) + " bits)";
  }
  d.Set("key_info", key_desc);

  if (is_leaf) {
    std::vector<std::string> dns_names;
    std::vector<std::string> ip_addrs;
    cert->GetSubjectAltName(&dns_names, &ip_addrs);
    std::vector<std::string> sans;
    for (const auto& n : dns_names) sans.push_back("DNS: " + n);
    for (const auto& ip : ip_addrs) sans.push_back("IP: " + ip);
    d.Set("san", base::JoinString(sans, "\n"));
  }
  return d;
}

}  // namespace

void KestrelWindowShell::ShowCertificateViewer(bool dark) {
  if (!widget_) return;
  ClosePopover();
  CloseCertificateViewer();

  scoped_refptr<net::X509Certificate> leaf;
  if (content_webview_ && content_webview_->GetWebContents()) {
    auto* entry = content_webview_->GetWebContents()
                      ->GetController()
                      .GetVisibleEntry();
    if (entry) {
      leaf = entry->GetSSL().certificate;
    }
  }
  if (!leaf) return;

  cached_cert_pems_.clear();
  cached_cert_cns_.clear();

  base::ListValue certs_list;
  certs_list.Append(BuildCertDict(leaf.get(), leaf->cert_buffer(), true));
  std::string leaf_pem;
  if (net::X509Certificate::GetPEMEncoded(leaf->cert_buffer(), &leaf_pem)) {
    cached_cert_pems_.push_back(std::move(leaf_pem));
  } else {
    cached_cert_pems_.push_back("");
  }
  cached_cert_cns_.push_back(leaf->subject().GetDisplayName());

  for (const auto& inter_buf : leaf->intermediate_buffers()) {
    auto inter_cert = net::X509Certificate::CreateFromBytes(
        net::x509_util::CryptoBufferAsSpan(inter_buf.get()));
    if (inter_cert) {
      certs_list.Append(
          BuildCertDict(inter_cert.get(), inter_cert->cert_buffer(), false));
      std::string inter_pem;
      if (net::X509Certificate::GetPEMEncoded(inter_cert->cert_buffer(),
                                              &inter_pem)) {
        cached_cert_pems_.push_back(std::move(inter_pem));
      } else {
        cached_cert_pems_.push_back("");
      }
      cached_cert_cns_.push_back(inter_cert->subject().GetDisplayName());
    }
  }

  base::DictValue root;
  root.Set("certs", std::move(certs_list));
  const std::string json_str = base::WriteJson(root).value_or("{}");
  const std::string b64 = base::Base64Encode(json_str);

  const gfx::Rect parent_bounds = widget_->GetWindowBoundsInScreen();
  const int dlg_w = 520;
  const int dlg_h = 620;
  const int dlg_x = parent_bounds.x() + (parent_bounds.width() - dlg_w) / 2;
  const int dlg_y = parent_bounds.y() + (parent_bounds.height() - dlg_h) / 2;

  cert_widget_ = std::make_unique<views::Widget>();
  views::Widget::InitParams params(
      views::Widget::InitParams::CLIENT_OWNS_WIDGET,
      views::Widget::InitParams::TYPE_WINDOW_FRAMELESS);
  params.parent = widget_->GetNativeView();
  params.bounds = gfx::Rect(dlg_x, dlg_y, dlg_w, dlg_h);
  cert_widget_->Init(std::move(params));

  auto cert_view = std::make_unique<views::WebView>(chrome_context_);
  const std::string cert_url =
      "kestrel://popover?mode=cert&win=" + std::to_string(window_id_) +
      "&dark=" + (dark ? "1" : "0") +
      "&data=" + base::EscapeQueryParamValue(b64, true);
  cert_view->LoadInitialURL(GURL(cert_url));
  cert_ipc_observer_ = std::make_unique<ChromeIpcObserver>(
      cert_view->GetWebContents(), window_id_, callbacks_);
  cert_webview_ = cert_widget_->SetContentsView(std::move(cert_view));
  cert_widget_->Show();
  cert_widget_->Activate();
}

void KestrelWindowShell::CloseCertificateViewer() {
  cert_webview_ = nullptr;
  if (cert_widget_) {
    cert_widget_->Hide();
  }
  if (cert_ipc_observer_ || cert_widget_) {
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(
            [](std::unique_ptr<ChromeIpcObserver>,
               std::unique_ptr<views::Widget>) {},
            std::move(cert_ipc_observer_), std::move(cert_widget_)));
  }
}

void KestrelWindowShell::ResizeCertificateViewer(int32_t width,
                                                 int32_t height) {
  if (!cert_widget_) return;
  const int w = std::clamp(width, 460, 640);
  const int h = std::clamp(height, 340, 760);
  if (widget_) {
    const gfx::Rect parent_bounds = widget_->GetWindowBoundsInScreen();
    const int dlg_x = parent_bounds.x() + (parent_bounds.width() - w) / 2;
    const int dlg_y = parent_bounds.y() + (parent_bounds.height() - h) / 2;
    cert_widget_->SetBounds(gfx::Rect(dlg_x, dlg_y, w, h));
  } else {
    cert_widget_->SetSize(gfx::Size(w, h));
  }
}

void KestrelWindowShell::ExportActiveCertPem(int32_t cert_index) {
  if (cached_cert_pems_.empty()) return;
  size_t idx = 0;
  if (cert_index >= 0 &&
      static_cast<size_t>(cert_index) < cached_cert_pems_.size()) {
    idx = static_cast<size_t>(cert_index);
  }
  const std::string& pem = cached_cert_pems_[idx];
  if (pem.empty()) return;
  std::string base_name =
      idx < cached_cert_cns_.size() ? cached_cert_cns_[idx] : "certificate";
  std::string sanitized;
  for (char c : base_name) {
    if (base::IsAsciiAlpha(c) || base::IsAsciiDigit(c) || c == '-' ||
        c == '_' || c == '.') {
      sanitized.push_back(c);
    } else if (c == '*') {
      sanitized.append("wildcard");
    } else {
      sanitized.push_back('_');
    }
  }
  if (sanitized.empty()) sanitized = "certificate";
  const std::string filename = sanitized + ".pem";
#if BUILDFLAG(IS_MAC)
  ExportPemWithMacOSDialog(cert_widget_ ? cert_widget_.get() : widget_.get(),
                           filename, pem);
#else
  (void)filename;
#endif
}

void KestrelWindowShell::SetTabFullscreen(bool fullscreen) {
  if (chrome_webview_) {
    chrome_webview_->SetVisible(!fullscreen);
  }
  if (root_view_) {
    root_view_->InvalidateLayout();
  }
  if (widget_) {
    widget_->SetFullscreen(fullscreen);
  }
}

void KestrelWindowShell::SetActiveTabWebContents(
    content::WebContents* contents) {
  if (content_webview_) {
    content_webview_->SetWebContents(contents);
  }
}

void KestrelWindowShell::UpdateChromeStateJson(const std::string& json) {
  if (!chrome_webview_ || !chrome_webview_->GetWebContents()) {
    return;
  }
  if (auto* rfh = chrome_webview_->GetWebContents()->GetPrimaryMainFrame()) {
    const std::u16string script =
        u"window.__kestrelUpdateState && window.__kestrelUpdateState(" +
        base::UTF8ToUTF16(json) + u");";
    rfh->ExecuteJavaScriptForTests(script, base::NullCallback(),
                                   content::ISOLATED_WORLD_ID_GLOBAL);
  }
}

void KestrelWindowShell::FocusOmnibox() {
  if (!chrome_webview_ || !chrome_webview_->GetWebContents()) {
    return;
  }
  chrome_webview_->RequestFocus();
  if (auto* rfh = chrome_webview_->GetWebContents()->GetPrimaryMainFrame()) {
    rfh->ExecuteJavaScriptForTests(
        u"window.__kestrelFocusOmnibox && window.__kestrelFocusOmnibox();",
        base::NullCallback(), content::ISOLATED_WORLD_ID_GLOBAL);
  }
}

void KestrelWindowShell::OpenDevToolsForWebContents(
    content::WebContents* contents,
    int inspect_x,
    int inspect_y) {
  if (!contents || !devtools_webview_) return;
  if (inspect_x < 0 && inspect_y < 0 && devtools_webview_->GetVisible() &&
      devtools_inspected_ == contents) {
    devtools_webview_->SetVisible(false);
    if (root_view_) {
      root_view_->InvalidateLayout();
    }
    return;
  }

  KestrelDevToolsManagerDelegate::EnsureHttpHandlerStarted(chrome_context_);
  const GURL frontend_url = KestrelDevToolsManagerDelegate::GetFrontendURL();

  devtools_inspected_ = contents;
  devtools_bindings_.reset();
  auto* dt_wc = devtools_webview_->GetWebContents();
  devtools_bindings_ = std::make_unique<KestrelDevToolsBindings>(
      dt_wc, contents,
      base::BindOnce(
          [](views::WebView* dt_view, views::View* root) {
            if (dt_view) dt_view->SetVisible(false);
            if (root) root->InvalidateLayout();
          },
          devtools_webview_.get(), root_view_.get()));

  if (inspect_x >= 0 && inspect_y >= 0) {
    devtools_bindings_->InspectElementAt(inspect_x, inspect_y);
  }
  devtools_webview_->LoadInitialURL(frontend_url);
  devtools_webview_->SetVisible(true);
  if (root_view_) {
    root_view_->InvalidateLayout();
  }
}

}  // namespace kestrel

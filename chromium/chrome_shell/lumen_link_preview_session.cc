// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/kestrel_shell/lumen_link_preview_session.h"

#include <utility>

#include "chrome/browser/profiles/profile.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"
#include "net/base/net_errors.h"
#include "net/cert/cert_status_flags.h"
#include "net/ssl/ssl_info.h"
#include "ui/base/page_transition_types.h"

namespace lumen {

PreviewJavaScriptDialogManager::PreviewJavaScriptDialogManager() = default;
PreviewJavaScriptDialogManager::~PreviewJavaScriptDialogManager() = default;

void PreviewJavaScriptDialogManager::RunJavaScriptDialog(
    content::WebContents* web_contents,
    content::RenderFrameHost* render_frame_host,
    content::JavaScriptDialogType dialog_type,
    const std::u16string& message_text,
    const std::u16string& default_prompt_text,
    DialogClosedCallback callback,
    bool* did_suppress_message) {
  ++suppressed_dialog_count_;
  if (did_suppress_message) {
    *did_suppress_message = true;
  }
  if (callback) {
    std::move(callback).Run(false, std::u16string());
  }
}

void PreviewJavaScriptDialogManager::RunBeforeUnloadDialog(
    content::WebContents* web_contents,
    content::RenderFrameHost* render_frame_host,
    bool is_reload,
    DialogClosedCallback callback) {
  if (callback) {
    std::move(callback).Run(true, std::u16string());
  }
}

bool PreviewJavaScriptDialogManager::HandleJavaScriptDialog(
    content::WebContents* web_contents,
    bool accept,
    const std::u16string* prompt_override) {
  return false;
}

void PreviewJavaScriptDialogManager::CancelDialogs(
    content::WebContents* web_contents,
    bool reset_state) {}

PreviewWebContentsDelegate::PreviewWebContentsDelegate(
    content::WebContents* preview_contents)
    : preview_contents_(preview_contents) {}

PreviewWebContentsDelegate::~PreviewWebContentsDelegate() = default;

content::WebContents* PreviewWebContentsDelegate::OpenURLFromTab(
    content::WebContents* source,
    const content::OpenURLParams& params,
    base::OnceCallback<void(content::NavigationHandle&)>
        navigation_handle_callback) {
  if (!preview_contents_ || !params.url.is_valid() ||
      !params.url.SchemeIsHTTPOrHTTPS()) {
    return nullptr;
  }

  content::NavigationController::LoadURLParams load_params(params.url);
  load_params.referrer = params.referrer;
  load_params.transition_type = params.transition;
  load_params.extra_headers = params.extra_headers;
  load_params.post_data = params.post_data;
  load_params.initiator_origin = params.initiator_origin;
  load_params.is_renderer_initiated = params.is_renderer_initiated;
  preview_contents_->GetController().LoadURLWithParams(load_params);
  return preview_contents_.get();
}

content::WebContents* PreviewWebContentsDelegate::AddNewContents(
    content::WebContents* source,
    std::unique_ptr<content::WebContents> new_contents,
    const GURL& target_url,
    WindowOpenDisposition disposition,
    const blink::mojom::WindowFeatures& window_features,
    bool user_gesture,
    bool* was_blocked) {
  ++blocked_popup_count_;
  if (was_blocked) {
    *was_blocked = true;
  }
  return nullptr;
}

content::JavaScriptDialogManager*
PreviewWebContentsDelegate::GetJavaScriptDialogManager(
    content::WebContents* source) {
  return &dialog_manager_;
}

void PreviewWebContentsDelegate::CanDownload(
    const GURL& url,
    const std::string& request_method,
    base::OnceCallback<void(bool)> callback) {
  ++blocked_download_count_;
  if (callback) {
    std::move(callback).Run(false);
  }
}

LumenLinkPreviewSession::State::State() = default;
LumenLinkPreviewSession::State::State(const State&) = default;
LumenLinkPreviewSession::State& LumenLinkPreviewSession::State::operator=(
    const State&) = default;
LumenLinkPreviewSession::State::~State() = default;

LumenLinkPreviewSession::LumenLinkPreviewSession(
    Profile* profile,
    StateChangedCallback state_changed_callback)
    : profile_(profile),
      state_changed_callback_(std::move(state_changed_callback)) {
  if (profile_) {
    content::WebContents::CreateParams params(profile_);
    web_contents_ = content::WebContents::Create(params);
    delegate_ =
        std::make_unique<PreviewWebContentsDelegate>(web_contents_.get());
    web_contents_->SetDelegate(delegate_.get());
    Observe(web_contents_.get());
  }
}

LumenLinkPreviewSession::~LumenLinkPreviewSession() {
  Observe(nullptr);
  if (web_contents_) {
    web_contents_->SetDelegate(nullptr);
    web_contents_.reset();
  }
  delegate_.reset();
}

void LumenLinkPreviewSession::Navigate(const GURL& url) {
  if (!web_contents_ || !url.is_valid() || !url.SchemeIsHTTPOrHTTPS()) {
    return;
  }

  state_ = State();
  state_.initial_url = url;
  state_.current_url = url;
  state_.redirect_chain.push_back(url);
  state_.is_loading = true;
  state_.load_progress = 0.0;
  state_.is_secure = url.SchemeIsCryptographic();
  NotifyStateChanged();

  content::NavigationController::LoadURLParams load_params(url);
  load_params.transition_type = ui::PAGE_TRANSITION_LINK;
  web_contents_->GetController().LoadURLWithParams(load_params);
}

void LumenLinkPreviewSession::DidStartNavigation(
    content::NavigationHandle* navigation_handle) {
  if (!navigation_handle || !navigation_handle->IsInPrimaryMainFrame()) {
    return;
  }
  const GURL& url = navigation_handle->GetURL();
  state_.current_url = url;
  state_.is_loading = true;
  state_.has_navigation_error = false;
  state_.net_error_code = 0;
  state_.is_secure = url.SchemeIsCryptographic();
  if (state_.redirect_chain.empty() || state_.redirect_chain.back() != url) {
    state_.redirect_chain.push_back(url);
  }
  NotifyStateChanged();
}

void LumenLinkPreviewSession::DidRedirectNavigation(
    content::NavigationHandle* navigation_handle) {
  if (!navigation_handle || !navigation_handle->IsInPrimaryMainFrame()) {
    return;
  }
  const GURL& url = navigation_handle->GetURL();
  state_.current_url = url;
  state_.is_secure = url.SchemeIsCryptographic();
  if (state_.redirect_chain.empty() || state_.redirect_chain.back() != url) {
    state_.redirect_chain.push_back(url);
  }
  NotifyStateChanged();
}

void LumenLinkPreviewSession::DidFinishNavigation(
    content::NavigationHandle* navigation_handle) {
  if (!navigation_handle || !navigation_handle->IsInPrimaryMainFrame()) {
    return;
  }
  const GURL& url = navigation_handle->GetURL();
  state_.current_url = url;
  state_.is_loading = false;

  const net::Error net_error = navigation_handle->GetNetErrorCode();
  if (navigation_handle->IsErrorPage() ||
      (net_error != net::OK && net_error != net::ERR_ABORTED)) {
    state_.has_navigation_error = true;
    state_.net_error_code = static_cast<int>(net_error);
  } else {
    state_.has_navigation_error = false;
    state_.net_error_code = 0;
  }

  bool secure = url.SchemeIsCryptographic() && !state_.has_navigation_error;
  if (secure) {
    if (const auto& ssl_info = navigation_handle->GetSSLInfo();
        ssl_info.has_value() &&
        net::IsCertStatusError(ssl_info->cert_status)) {
      secure = false;
    }
  }
  state_.is_secure = secure;
  if (web_contents_) {
    state_.title = web_contents_->GetTitle();
  }
  NotifyStateChanged();
}

void LumenLinkPreviewSession::LoadProgressChanged(double progress) {
  state_.load_progress = progress;
  state_.is_loading = progress < 1.0;
  NotifyStateChanged();
}

void LumenLinkPreviewSession::TitleWasSet(content::NavigationEntry* entry) {
  if (web_contents_) {
    state_.title = web_contents_->GetTitle();
    NotifyStateChanged();
  }
}

void LumenLinkPreviewSession::NotifyStateChanged() {
  if (state_changed_callback_) {
    state_changed_callback_.Run(state_);
  }
}

}  // namespace lumen

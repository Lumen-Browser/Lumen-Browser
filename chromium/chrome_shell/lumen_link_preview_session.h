// Copyright 2026 Lumen Browser Authors.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_LINK_PREVIEW_SESSION_H_
#define CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_LINK_PREVIEW_SESSION_H_

#include <memory>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "content/public/browser/javascript_dialog_manager.h"
#include "content/public/browser/web_contents_delegate.h"
#include "content/public/browser/web_contents_observer.h"
#include "url/gurl.h"

class Profile;

namespace content {
class NavigationEntry;
class NavigationHandle;
class RenderFrameHost;
class WebContents;
}  // namespace content

namespace lumen {

// Suppresses all modal JavaScript dialogs (alert/confirm/prompt) inside the
// preview WebContents while allowing beforeunload to proceed cleanly.
class PreviewJavaScriptDialogManager : public content::JavaScriptDialogManager {
 public:
  PreviewJavaScriptDialogManager();
  PreviewJavaScriptDialogManager(const PreviewJavaScriptDialogManager&) =
      delete;
  PreviewJavaScriptDialogManager& operator=(
      const PreviewJavaScriptDialogManager&) = delete;
  ~PreviewJavaScriptDialogManager() override;

  int suppressed_dialog_count() const { return suppressed_dialog_count_; }

  // content::JavaScriptDialogManager:
  void RunJavaScriptDialog(content::WebContents* web_contents,
                           content::RenderFrameHost* render_frame_host,
                           content::JavaScriptDialogType dialog_type,
                           const std::u16string& message_text,
                           const std::u16string& default_prompt_text,
                           DialogClosedCallback callback,
                           bool* did_suppress_message) override;
  void RunBeforeUnloadDialog(content::WebContents* web_contents,
                             content::RenderFrameHost* render_frame_host,
                             bool is_reload,
                             DialogClosedCallback callback) override;
  bool HandleJavaScriptDialog(content::WebContents* web_contents,
                              bool accept,
                              const std::u16string* prompt_override) override;
  void CancelDialogs(content::WebContents* web_contents,
                     bool reset_state) override;

 private:
  int suppressed_dialog_count_ = 0;
};

// Hardened WebContentsDelegate for the Link Preview overlay. Keeps all link
// navigations inside the preview WebContents, blocks popups/new windows, blocks
// automatic downloads, and routes JS dialogs through
// PreviewJavaScriptDialogManager.
class PreviewWebContentsDelegate : public content::WebContentsDelegate {
 public:
  explicit PreviewWebContentsDelegate(content::WebContents* preview_contents);
  PreviewWebContentsDelegate(const PreviewWebContentsDelegate&) = delete;
  PreviewWebContentsDelegate& operator=(const PreviewWebContentsDelegate&) =
      delete;
  ~PreviewWebContentsDelegate() override;

  int blocked_popup_count() const { return blocked_popup_count_; }
  int blocked_download_count() const { return blocked_download_count_; }
  int suppressed_dialog_count() const {
    return dialog_manager_.suppressed_dialog_count();
  }

  // content::WebContentsDelegate:
  content::WebContents* OpenURLFromTab(
      content::WebContents* source,
      const content::OpenURLParams& params,
      base::OnceCallback<void(content::NavigationHandle&)>
          navigation_handle_callback) override;
  content::WebContents* AddNewContents(
      content::WebContents* source,
      std::unique_ptr<content::WebContents> new_contents,
      const GURL& target_url,
      WindowOpenDisposition disposition,
      const blink::mojom::WindowFeatures& window_features,
      bool user_gesture,
      bool* was_blocked) override;
  content::JavaScriptDialogManager* GetJavaScriptDialogManager(
      content::WebContents* source) override;
  void CanDownload(const GURL& url,
                   const std::string& request_method,
                   base::OnceCallback<void(bool)> callback) override;

 private:
  raw_ptr<content::WebContents> preview_contents_ = nullptr;
  PreviewJavaScriptDialogManager dialog_manager_;
  int blocked_popup_count_ = 0;
  int blocked_download_count_ = 0;
};

// Owns an isolated content::WebContents for previewing a link without adding
// a tab to TabStripModel, inheriting the parent browser's Profile (including
// Off-The-Record / Incognito profiles) and tracking live redirects, loading
// progress, and HTTPS security state.
class LumenLinkPreviewSession : public content::WebContentsObserver {
 public:
  struct State {
    State();
    State(const State&);
    State& operator=(const State&);
    ~State();

    GURL initial_url;
    GURL current_url;
    std::vector<GURL> redirect_chain;
    std::u16string title;
    bool is_loading = false;
    double load_progress = 0.0;
    bool is_secure = false;
    bool has_navigation_error = false;
    int net_error_code = 0;
  };

  using StateChangedCallback = base::RepeatingCallback<void(const State&)>;

  LumenLinkPreviewSession(Profile* profile,
                          StateChangedCallback state_changed_callback);
  LumenLinkPreviewSession(const LumenLinkPreviewSession&) = delete;
  LumenLinkPreviewSession& operator=(const LumenLinkPreviewSession&) = delete;
  ~LumenLinkPreviewSession() override;

  void Navigate(const GURL& url);

  content::WebContents* web_contents() const { return web_contents_.get(); }
  const State& state() const { return state_; }
  int blocked_popup_count() const {
    return delegate_ ? delegate_->blocked_popup_count() : 0;
  }
  int blocked_download_count() const {
    return delegate_ ? delegate_->blocked_download_count() : 0;
  }
  int suppressed_dialog_count() const {
    return delegate_ ? delegate_->suppressed_dialog_count() : 0;
  }

  // content::WebContentsObserver:
  void DidStartNavigation(
      content::NavigationHandle* navigation_handle) override;
  void DidRedirectNavigation(
      content::NavigationHandle* navigation_handle) override;
  void DidFinishNavigation(
      content::NavigationHandle* navigation_handle) override;
  void LoadProgressChanged(double progress) override;
  void TitleWasSet(content::NavigationEntry* entry) override;

 private:
  void NotifyStateChanged();

  raw_ptr<Profile> profile_ = nullptr;
  std::unique_ptr<content::WebContents> web_contents_;
  std::unique_ptr<PreviewWebContentsDelegate> delegate_;
  State state_;
  StateChangedCallback state_changed_callback_;
};

}  // namespace lumen

#endif  // CHROME_BROWSER_UI_KESTREL_SHELL_LUMEN_LINK_PREVIEW_SESSION_H_

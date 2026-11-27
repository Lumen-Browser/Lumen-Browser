// Copyright 2026 Kestrel Browser Authors.
// Phase C: Native `views::Widget` + `views::WebView` shell hosting `kestrel://chrome`
// (92px fixed top chrome) + tab `WebContents` + native docked DevTools.

#ifndef KESTREL_EMBEDDER_WINDOW_SHELL_H_
#define KESTREL_EMBEDDER_WINDOW_SHELL_H_

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "chromium/kestrel_embedder/kestrel_chromium_api.h"
#include "base/scoped_observation.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"
#include "ui/views/widget/widget_delegate.h"

namespace content {
class BrowserContext;
class WebContents;
}  // namespace content

namespace views {
class BoxLayout;
class FrameView;
class View;
class WebView;
}  // namespace views

namespace kestrel {

inline constexpr int kChromeHeaderHeightPx = 92;

class ChromeIpcObserver;
class KestrelDevToolsBindings;

#if defined(__APPLE__)
// Initializes KestrelApplication (NSApplication subclass conforming to CrAppProtocol & NativeEventProcessor).
void InitMacOSApplication();
// Configures NSWindowStyleMaskFullSizeContentView and traffic light y=21px.
void ConfigureMacOSFramelessWindow(views::Widget* widget);
// Initiates native window dragging from a tabstrip mousedown event.
void SetMacOSWindowAppearance(views::Widget* widget, bool dark);
void StartMacOSWindowDrag(views::Widget* widget);
// Shows a native macOS context menu with Back/Forward/Reload/Edit/Inspect Element.
void ShowMacOSContextMenu(views::Widget* widget,
                          content::WebContents* contents,
                          int x,
                          int y,
                          bool can_go_back,
                          bool can_go_forward);
// Shows a native macOS window-bar context menu for the tabstrip.
void ShowMacOSTabstripContextMenu(views::Widget* widget);
// Shows a native macOS profile & browser menu anchored at (x, y).
void ShowMacOSProfileMenu(views::Widget* widget,
                          int x,
                          int y,
                          const std::string& profiles_json);
// Shows a native macOS SSL / Site Info popover menu anchored at (x, y).
void ShowMacOSSiteInfoMenu(views::Widget* widget,
                           int x,
                           int y,
                           const std::string& url,
                           const std::string& cert_summary,
                           bool is_secure);
// Shows a native macOS NSSavePanel to export a PEM certificate file.
void ExportPemWithMacOSDialog(views::Widget* widget,
                              const std::string& suggested_filename,
                              const std::string& pem_data);
#endif

// Dispatches a chrome IPC JSON payload for the active window (used by menus & shortcuts).
void DispatchChromeActionForActiveWindow(const std::string& payload_json);
// Opens DevTools and optionally inspects the element at (x, y).
void InspectElementForWebContents(content::WebContents* contents, int x, int y);
// Sets tab-fullscreen on the window hosting `contents`.
void SetTabFullscreenForWebContents(content::WebContents* contents,
                                    bool fullscreen);
// Shows a site permission prompt on the window hosting `contents`.
// `callback` receives: 0 = Allow, 1 = Block, 2 = Dismiss/Ask.
void RequestSitePermissionPrompt(content::WebContents* contents,
                                 const std::string& origin,
                                 const std::vector<std::string>& permissions,
                                 base::OnceCallback<void(int32_t)> callback);
// Shows a "Save password?" prompt on the window hosting `contents`.
void RequestSavePasswordPrompt(content::WebContents* contents,
                               const std::string& origin,
                               const std::string& username,
                               const std::string& password);

class KestrelWindowShell : public views::WidgetDelegate,
                           public views::WidgetObserver {
 public:
  KestrelWindowShell(uint64_t window_id,
                     content::BrowserContext* chrome_context,
                     const KestrelEmbedderCallbacks* callbacks);
  KestrelWindowShell(const KestrelWindowShell&) = delete;
  KestrelWindowShell& operator=(const KestrelWindowShell&) = delete;
  ~KestrelWindowShell() override;

  void InitAndShow();
  void CloseWindow();
  void MinimizeWindow();
  void ToggleMaximizeWindow();
  void StartWindowDrag();
  void ShowTabstripContextMenu();
  void ShowProfileMenu(int x, int y, const std::string& profiles_json);
  void ShowSiteInfoPopover(int x, int y,
                           const std::string& url,
                           const std::string& blocker_level,
                           uint64_t blocked_count,
                           bool dark,
                           const std::string& permissions_json);
  void ClosePopover();
  void ResizePopover(int32_t width, int32_t height);
  void ShowPermissionPrompt(const std::string& origin,
                            const std::vector<std::string>& permissions,
                            base::OnceCallback<void(int32_t)> callback);
  void ResolvePermissionPrompt(uint64_t request_id, int32_t decision);
  void ClosePermissionPrompt();
  void ResizePermissionPrompt(int32_t width, int32_t height);
  void ShowPasswordPrompt(const std::string& origin,
                          const std::string& username,
                          const std::string& password);
  void ClosePasswordPrompt();
  void ResizePasswordPrompt(int32_t width, int32_t height);
  void ShowCertificateViewer(bool dark);
  void CloseCertificateViewer();
  void ResizeCertificateViewer(int32_t width, int32_t height);
  void ExportActiveCertPem(int32_t cert_index);
  void SetTabFullscreen(bool fullscreen);
  void SetActiveTabWebContents(content::WebContents* contents);
  void UpdateChromeStateJson(const std::string& json);
  void FocusOmnibox();
  void OpenDevToolsForWebContents(content::WebContents* contents,
                                  int inspect_x = -1,
                                  int inspect_y = -1);

  uint64_t window_id() const { return window_id_; }
  views::Widget* widget() const { return widget_.get(); }

  // views::WidgetDelegate overrides:
  std::unique_ptr<views::FrameView> CreateFrameView(
      views::Widget* widget) override;
  bool CanResize() const override { return true; }
  bool CanMaximize() const override { return true; }
  bool CanMinimize() const override { return true; }

  void SetInspectedPageBounds(int x, int y, int width, int height);
  void UpdateBodyLayout();
  void SetDarkMode(bool dark);

  void OnWidgetActivationChanged(views::Widget* widget, bool active) override;
  void OnWidgetBoundsChanged(views::Widget* widget,
                             const gfx::Rect& new_bounds) override;

 private:
  uint64_t window_id_;
  raw_ptr<content::BrowserContext> chrome_context_;
  raw_ptr<const KestrelEmbedderCallbacks> callbacks_;
  std::unique_ptr<views::Widget> widget_;
  raw_ptr<views::View> root_view_ = nullptr;
  raw_ptr<views::WebView> chrome_webview_ = nullptr;
  raw_ptr<views::View> body_container_ = nullptr;
  raw_ptr<views::WebView> devtools_webview_ = nullptr;
  raw_ptr<views::WebView> content_webview_ = nullptr;
  bool has_inspected_bounds_ = false;
  gfx::Rect inspected_bounds_;
  std::unique_ptr<ChromeIpcObserver> chrome_ipc_observer_;
  std::unique_ptr<KestrelDevToolsBindings> devtools_bindings_;
  raw_ptr<content::WebContents> devtools_inspected_ = nullptr;
  std::unique_ptr<views::Widget> popover_widget_;
  raw_ptr<views::WebView> popover_webview_ = nullptr;
  std::unique_ptr<ChromeIpcObserver> popover_ipc_observer_;
  base::ScopedObservation<views::Widget, views::WidgetObserver> popover_observation_{this};
  base::ScopedObservation<views::Widget, views::WidgetObserver> window_observation_{this};
  std::unique_ptr<views::Widget> cert_widget_;
  raw_ptr<views::WebView> cert_webview_ = nullptr;
  std::unique_ptr<ChromeIpcObserver> cert_ipc_observer_;
  std::vector<std::string> cached_cert_pems_;
  std::vector<std::string> cached_cert_cns_;
  bool is_dark_ = false;
  uint64_t next_perm_request_id_ = 1;
  std::unordered_map<uint64_t, base::OnceCallback<void(int32_t)>>
      pending_permissions_;
  std::unique_ptr<views::Widget> perm_widget_;
  raw_ptr<views::WebView> perm_webview_ = nullptr;
  std::unique_ptr<ChromeIpcObserver> perm_ipc_observer_;
  std::unique_ptr<views::Widget> pw_widget_;
  raw_ptr<views::WebView> pw_webview_ = nullptr;
  std::unique_ptr<ChromeIpcObserver> pw_ipc_observer_;
};

}  // namespace kestrel

#endif  // KESTREL_EMBEDDER_WINDOW_SHELL_H_

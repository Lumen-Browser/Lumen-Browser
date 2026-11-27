// Copyright 2026 Kestrel Browser Authors.
// Phase B: `KestrelEmbedder` runtime, `ContentMainDelegate`, tab/window lifecycle,
// and `kestrel_chromium_*` C ABI entrypoints.

#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>

#include "base/at_exit.h"
#include "base/base_paths.h"
#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/memory/ref_counted_memory.h"
#include "base/path_service.h"
#include "base/run_loop.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_executor.h"
#include "build/build_config.h"
#include "ui/base/l10n/l10n_util.h"
#include "chromium/kestrel_embedder/browser_context.h"
#include "chromium/kestrel_embedder/content_browser_client.h"
#include "chromium/kestrel_embedder/kestrel_chromium_api.h"
#include "chromium/kestrel_embedder/url_data_source.h"
#include "chromium/kestrel_embedder/window_shell.h"
#include "components/input/native_web_keyboard_event.h"
#include "content/public/app/content_main.h"
#include "content/public/app/content_main_delegate.h"
#include "content/public/browser/browser_main_parts.h"
#include "content/public/browser/browser_task_traits.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/context_factory.h"
#include "content/public/browser/context_menu_params.h"
#include "content/public/browser/host_zoom_map.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/url_data_source.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_delegate.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/common/content_client.h"
#include "content/public/common/isolated_world_ids.h"
#include "net/base/net_errors.h"
#include "third_party/blink/public/common/page/page_zoom.h"
#include "third_party/blink/public/mojom/devtools/console_message.mojom.h"
#include "third_party/blink/public/mojom/frame/find_in_page.mojom.h"
#include "ui/base/resource/resource_bundle.h"
#include "ui/base/resource/resource_scale_factor.h"
#include "ui/display/screen.h"
#include "ui/views/views_delegate.h"
#include "url/gurl.h"

#if defined(__APPLE__)
#include "sandbox/mac/seatbelt_exec.h"
#endif

namespace kestrel {

views::Widget* GetActiveWindowWidget();

namespace {

class KestrelTabObserver : public content::WebContentsObserver,
                           public content::WebContentsDelegate {
 public:
  KestrelTabObserver(uint64_t tab_id,
                     std::unique_ptr<content::WebContents> web_contents,
                     const KestrelEmbedderCallbacks* callbacks)
      : content::WebContentsObserver(web_contents.get()),
        tab_id_(tab_id),
        web_contents_(std::move(web_contents)),
        callbacks_(callbacks) {
    web_contents_->SetDelegate(this);
  }

  ~KestrelTabObserver() override = default;

  content::WebContents* web_contents() const { return web_contents_.get(); }

  // content::WebContentsObserver:
  void TitleWasSet(content::NavigationEntry* entry) override {
    if (callbacks_ && callbacks_->on_title_updated) {
      const std::string title =
          base::UTF16ToUTF8(web_contents_->GetTitle());
      callbacks_->on_title_updated(callbacks_->user_data, tab_id_,
                                   title.c_str());
    }
  }

  void DidFinishNavigation(
      content::NavigationHandle* navigation_handle) override {
    if (!navigation_handle || !navigation_handle->IsInPrimaryMainFrame()) {
      return;
    }
    if (navigation_handle->HasCommitted() && callbacks_ &&
        callbacks_->on_url_committed) {
      auto& ctrl = web_contents_->GetController();
      callbacks_->on_url_committed(
          callbacks_->user_data, tab_id_,
          navigation_handle->GetURL().spec().c_str(), ctrl.CanGoBack(),
          ctrl.CanGoForward());
    }
    if (navigation_handle->GetNetErrorCode() != net::OK && callbacks_ &&
        callbacks_->on_loading_changed) {
      const std::string err =
          net::ErrorToShortString(navigation_handle->GetNetErrorCode());
      callbacks_->on_loading_changed(
          callbacks_->user_data, tab_id_, false, 1.0,
          static_cast<int32_t>(navigation_handle->GetNetErrorCode()),
          err.c_str());
    }
  }

  void DidStartLoading() override {
    if (callbacks_ && callbacks_->on_loading_changed) {
      callbacks_->on_loading_changed(callbacks_->user_data, tab_id_, true, 0.15,
                                     0, "");
    }
  }

  void DidStopLoading() override {
    if (callbacks_ && callbacks_->on_loading_changed) {
      callbacks_->on_loading_changed(callbacks_->user_data, tab_id_, false, 1.0,
                                     0, "");
    }
  }

  void PrimaryMainFrameRenderProcessGone(
      base::TerminationStatus status) override {
    if (callbacks_ && callbacks_->on_render_process_gone) {
      callbacks_->on_render_process_gone(callbacks_->user_data, tab_id_,
                                         static_cast<int32_t>(status));
    }
  }

  void DidToggleFullscreenModeForTab(bool entered_fullscreen,
                                     bool will_cause_resize) override {
    is_fullscreen_ = entered_fullscreen;
    if (callbacks_ && callbacks_->on_fullscreen_changed) {
      callbacks_->on_fullscreen_changed(callbacks_->user_data, tab_id_,
                                        entered_fullscreen);
    }
  }

  bool CanEnterFullscreenModeForTab(
      content::RenderFrameHost* requesting_frame) override {
    return true;
  }

  void EnterFullscreenModeForTab(
      content::RenderFrameHost* requesting_frame,
      const blink::mojom::FullscreenOptions& options) override {
    is_fullscreen_ = true;
    SetTabFullscreenForWebContents(web_contents_.get(), true);
  }

  void ExitFullscreenModeForTab(content::WebContents* web_contents) override {
    is_fullscreen_ = false;
    SetTabFullscreenForWebContents(web_contents_.get(), false);
  }

  bool IsFullscreenForTabOrPending(
      const content::WebContents* web_contents) override {
    return is_fullscreen_;
  }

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
    const std::string payload = base::UTF16ToUTF8(
        message.substr(std::char_traits<char16_t>::length(kPrefix)));
    const std::string origin = source_frame->GetLastCommittedURL().spec();
    callbacks_->on_shell_ipc(callbacks_->user_data, 0, tab_id_, origin.c_str(),
                             payload.c_str());
  }

  bool HandleContextMenu(content::RenderFrameHost& render_frame_host,
                         const content::ContextMenuParams& params) override {
#if BUILDFLAG(IS_MAC)
    auto& ctrl = web_contents_->GetController();
    if (auto* w = GetActiveWindowWidget()) {
      ShowMacOSContextMenu(w, web_contents_.get(), params.x, params.y,
                           ctrl.CanGoBack(), ctrl.CanGoForward());
      return true;
    }
#endif
    InspectElementForWebContents(web_contents_.get(), params.x, params.y);
    return true;
  }

  bool HandleKeyboardEvent(
      content::WebContents* source,
      const input::NativeWebKeyboardEvent& event) override {
    if (event.GetType() != blink::WebInputEvent::Type::kRawKeyDown) {
      return false;
    }
    const int mods = event.GetModifiers();
#if BUILDFLAG(IS_MAC)
    const bool cmd = (mods & blink::WebInputEvent::kMetaKey) != 0;
#else
    const bool cmd = (mods & blink::WebInputEvent::kControlKey) != 0;
#endif
    const bool shift = (mods & blink::WebInputEvent::kShiftKey) != 0;
    const bool alt = (mods & blink::WebInputEvent::kAltKey) != 0;
    const int key = event.windows_key_code;

    if (key == 0x1B /* VK_ESCAPE */ && is_fullscreen_) {
      web_contents_->ExitFullscreen(false);
      return true;
    }
    if (key == 0x7B /* VK_F12 */ || (cmd && alt && key == 'I')) {
      DispatchChromeActionForActiveWindow("{\"type\":\"open_devtools\"}");
      return true;
    }
    if (key == 0x74 /* VK_F5 */) {
      DispatchChromeActionForActiveWindow("{\"type\":\"reload\"}");
      return true;
    }
    if (cmd && !alt) {
      switch (key) {
        case 'T':
          if (!shift) {
            DispatchChromeActionForActiveWindow("{\"type\":\"new_tab\"}");
            return true;
          }
          break;
        case 'W':
          DispatchChromeActionForActiveWindow(
              shift ? "{\"type\":\"close_window\"}"
                    : "{\"type\":\"close_current_tab\"}");
          return true;
        case 'N':
          DispatchChromeActionForActiveWindow(
              shift ? "{\"type\":\"new_incognito_window\"}"
                    : "{\"type\":\"new_window\"}");
          return true;
        case 'L':
          DispatchChromeActionForActiveWindow("{\"type\":\"focus_omnibox\"}");
          return true;
        case 'R':
          DispatchChromeActionForActiveWindow(
              shift ? "{\"type\":\"force_reload\"}" : "{\"type\":\"reload\"}");
          return true;
        case 0xDB /* '[' */:
          DispatchChromeActionForActiveWindow("{\"type\":\"back\"}");
          return true;
        case 0xDD /* ']' */:
          DispatchChromeActionForActiveWindow("{\"type\":\"forward\"}");
          return true;
        case 0xBB /* '=' */:
          DispatchChromeActionForActiveWindow("{\"type\":\"zoom_in\"}");
          return true;
        case 0xBD /* '-' */:
          DispatchChromeActionForActiveWindow("{\"type\":\"zoom_out\"}");
          return true;
        case '0':
          DispatchChromeActionForActiveWindow("{\"type\":\"zoom_reset\"}");
          return true;
        case 'F':
          DispatchChromeActionForActiveWindow("{\"type\":\"find\"}");
          return true;
        case 'Y':
          DispatchChromeActionForActiveWindow(
              "{\"type\":\"open_internal\",\"page\":\"history\"}");
          return true;
        default:
          break;
      }
    }
    return false;
  }

 private:
  uint64_t tab_id_;
  std::unique_ptr<content::WebContents> web_contents_;
  raw_ptr<const KestrelEmbedderCallbacks> callbacks_;
  bool is_fullscreen_ = false;
};

class KestrelContentClient : public content::ContentClient {
 public:
  KestrelContentClient() = default;
  ~KestrelContentClient() override = default;

  std::u16string GetLocalizedString(int message_id) override {
    return l10n_util::GetStringUTF16(message_id);
  }

  std::string_view GetDataResource(
      int resource_id,
      ui::ResourceScaleFactor scale_factor) override {
    return ui::ResourceBundle::GetSharedInstance().GetRawDataResourceForScale(
        resource_id, scale_factor);
  }

  scoped_refptr<base::RefCountedMemory> GetDataResourceBytes(
      int resource_id) override {
    return ui::ResourceBundle::GetSharedInstance().LoadDataResourceBytes(
        resource_id);
  }

  std::string GetDataResourceString(int resource_id) override {
    return ui::ResourceBundle::GetSharedInstance().LoadDataResourceString(
        resource_id);
  }

  gfx::Image& GetNativeImageNamed(int resource_id) override {
    return ui::ResourceBundle::GetSharedInstance().GetNativeImageNamed(
        resource_id);
  }

  void AddAdditionalSchemes(Schemes* schemes) override {
    schemes->standard_schemes.push_back("kestrel");
    schemes->secure_schemes.push_back("kestrel");
  }
};

class KestrelViewsDelegate : public views::ViewsDelegate {
 public:
  KestrelViewsDelegate() = default;
  ~KestrelViewsDelegate() override = default;

  ui::ContextFactory* GetContextFactory() override {
    return content::GetContextFactory();
  }
};

class KestrelBrowserMainParts : public content::BrowserMainParts {
 public:
  KestrelBrowserMainParts(void (*on_ready)(void*), void* ready_user_data)
      : on_ready_(on_ready), ready_user_data_(ready_user_data) {}
  ~KestrelBrowserMainParts() override = default;

  int PreMainMessageLoopRun() override {
    if (!display::Screen::HasScreen()) {
      screen_ = base::WrapUnique(display::CreateNativeScreen());
      display::Screen::SetScreenInstance(screen_.get());
    }
    if (!views::ViewsDelegate::GetInstance()) {
      views_delegate_ = std::make_unique<KestrelViewsDelegate>();
    }
    if (on_ready_) {
      on_ready_(ready_user_data_);
    }
    return 0;
  }

 private:
  void (*on_ready_)(void*);
  void* ready_user_data_;
  std::unique_ptr<display::Screen> screen_;
  std::unique_ptr<views::ViewsDelegate> views_delegate_;
};

class KestrelContentBrowserClientWithParts : public KestrelContentBrowserClient {
 public:
  KestrelContentBrowserClientWithParts(const KestrelEmbedderCallbacks* callbacks,
                                       void (*on_ready)(void*),
                                       void* ready_user_data)
      : KestrelContentBrowserClient(callbacks),
        on_ready_(on_ready),
        ready_user_data_(ready_user_data) {}

  std::unique_ptr<content::BrowserMainParts> CreateBrowserMainParts(
      bool is_integration_test) override {
    return std::make_unique<KestrelBrowserMainParts>(on_ready_,
                                                     ready_user_data_);
  }

 private:
  void (*on_ready_)(void*);
  void* ready_user_data_;
};

void InitKestrelResourceBundle() {
  if (ui::ResourceBundle::HasSharedInstance()) {
    return;
  }
  base::FilePath dir;
  base::PathService::Get(base::DIR_EXE, &dir);
  base::FilePath res_dir = dir.DirName().AppendASCII("Resources");
  base::FilePath pak = res_dir.AppendASCII("resources.pak");
  if (!base::PathExists(pak)) {
    res_dir = dir;
    pak = res_dir.AppendASCII("resources.pak");
  }
  if (base::PathExists(pak)) {
    ui::ResourceBundle::InitSharedInstanceWithLocale(
        "en-US", nullptr, ui::ResourceBundle::DO_NOT_LOAD_COMMON_RESOURCES);
    ui::ResourceBundle::GetSharedInstance().AddDataPackFromPath(
        pak, ui::kScaleFactorNone);
    base::FilePath pak100 = res_dir.AppendASCII("chrome_100_percent.pak");
    if (base::PathExists(pak100)) {
      ui::ResourceBundle::GetSharedInstance().AddDataPackFromPath(
          pak100, ui::k100Percent);
    }
    base::FilePath pak200 = res_dir.AppendASCII("chrome_200_percent.pak");
    if (base::PathExists(pak200)) {
      ui::ResourceBundle::GetSharedInstance().AddDataPackFromPath(
          pak200, ui::k200Percent);
    }
  }
}

class KestrelMainDelegate : public content::ContentMainDelegate {
 public:
  explicit KestrelMainDelegate(const KestrelEmbedderCallbacks* callbacks)
      : callbacks_(callbacks) {}
  ~KestrelMainDelegate() override = default;

  void SetReadyCallback(void (*on_ready)(void*), void* ready_user_data) {
    on_ready_ = on_ready;
    ready_user_data_ = ready_user_data;
  }

  void PreSandboxStartup() override { InitKestrelResourceBundle(); }

  content::ContentClient* CreateContentClient() override {
    content_client_ = std::make_unique<KestrelContentClient>();
    return content_client_.get();
  }

  content::ContentBrowserClient* CreateContentBrowserClient() override {
    browser_client_ = std::make_unique<KestrelContentBrowserClientWithParts>(
        callbacks_, on_ready_, ready_user_data_);
    return browser_client_.get();
  }

 private:
  raw_ptr<const KestrelEmbedderCallbacks> callbacks_;
  void (*on_ready_)(void*) = nullptr;
  void* ready_user_data_ = nullptr;
  std::unique_ptr<KestrelContentClient> content_client_;
  std::unique_ptr<KestrelContentBrowserClientWithParts> browser_client_;
};

}  // namespace

struct EmbedderState {
  KestrelChromiumConfig config{};
  KestrelEmbedderCallbacks callbacks{};
  std::unique_ptr<KestrelMainDelegate> main_delegate;
  std::unordered_map<std::string, std::unique_ptr<KestrelBrowserContext>>
      profiles;
  std::unordered_map<uint64_t, std::unique_ptr<KestrelWindowShell>> windows;
  std::unordered_map<uint64_t, std::unique_ptr<KestrelTabObserver>> tabs;
  base::RepeatingClosure quit_closure;
};

}  // namespace kestrel

struct KestrelEmbedderOpaque {
  kestrel::EmbedderState state;
};

namespace kestrel {

views::Widget* GetActiveWindowWidget();

namespace {
KestrelEmbedderOpaque* g_active_handle = nullptr;
}  // namespace

KestrelEmbedderOpaque* GetActiveEmbedderHandle() {
  return g_active_handle;
}

views::Widget* GetActiveWindowWidget() {
  if (!g_active_handle) return nullptr;
  for (auto& [wid, shell] : g_active_handle->state.windows) {
    if (shell && shell->widget()) {
      return shell->widget();
    }
  }
  return nullptr;
}

void DispatchChromeActionForActiveWindow(const std::string& payload_json) {
  auto* h = g_active_handle;
  if (!h || h->state.windows.empty()) return;
  uint64_t win_id = h->state.windows.begin()->first;
  auto* shell = h->state.windows.begin()->second.get();

  if (payload_json.find("\"focus_omnibox\"") != std::string::npos) {
    if (shell) shell->FocusOmnibox();
    return;
  }
  if (!h->state.callbacks.on_shell_ipc) return;

  std::string patched = payload_json;
  if (patched.find("\"window_id\"") == std::string::npos &&
      !patched.empty() && patched.back() == '}') {
    patched.pop_back();
    patched += ",\"window_id\":" + std::to_string(win_id) + "}";
  }
  h->state.callbacks.on_shell_ipc(h->state.callbacks.user_data, win_id, 0,
                                  "kestrel://chrome", patched.c_str());
}

void InspectElementForWebContents(content::WebContents* contents,
                                  int x,
                                  int y) {
  auto* h = g_active_handle;
  if (!h || !contents) return;
  for (auto& [wid, shell] : h->state.windows) {
    shell->OpenDevToolsForWebContents(contents, x, y);
    break;
  }
}

void SetTabFullscreenForWebContents(content::WebContents* contents,
                                    bool fullscreen) {
  auto* h = g_active_handle;
  if (!h || !contents) return;
  for (auto& [wid, shell] : h->state.windows) {
    shell->SetTabFullscreen(fullscreen);
    break;
  }
}

}  // namespace kestrel

extern "C" {

KestrelEmbedderOpaque* kestrel_chromium_create(
    const KestrelChromiumConfig* config,
    const KestrelEmbedderCallbacks* callbacks) {
  auto* opaque = new KestrelEmbedderOpaque();
  kestrel::g_active_handle = opaque;
  if (config) {
    opaque->state.config = *config;
  }
  if (callbacks) {
    opaque->state.callbacks = *callbacks;
  }
  opaque->state.main_delegate =
      std::make_unique<kestrel::KestrelMainDelegate>(&opaque->state.callbacks);
  return opaque;
}

void kestrel_chromium_destroy(KestrelEmbedderOpaque* handle) {
  if (kestrel::g_active_handle == handle) {
    kestrel::g_active_handle = nullptr;
  }
  delete handle;
}

int32_t kestrel_chromium_run_message_loop(KestrelEmbedderOpaque* handle,
                                          void (*on_ready)(void* user_data),
                                          void* ready_user_data) {
  if (!handle) return 1;
#if defined(__APPLE__)
  bool is_subprocess = false;
  if (handle->state.config.argc > 0 && handle->state.config.argv != nullptr) {
    for (int i = 1; i < handle->state.config.argc; ++i) {
      if (handle->state.config.argv[i] &&
          std::strncmp(handle->state.config.argv[i], "--type=", 7) == 0) {
        is_subprocess = true;
        break;
      }
    }
    auto sb = sandbox::SeatbeltExecServer::CreateFromArguments(
        handle->state.config.argv[0], handle->state.config.argc,
        handle->state.config.argv);
    if (sb.sandbox_required) {
      if (!sb.server || !sb.server->InitializeSandbox()) {
        return 1;
      }
    }
  }
  if (!is_subprocess) {
    kestrel::InitMacOSApplication();
  }
#endif
  handle->state.main_delegate->SetReadyCallback(on_ready, ready_user_data);
  content::ContentMainParams params(handle->state.main_delegate.get());
#if !defined(_WIN32)
  params.argc = handle->state.config.argc;
  params.argv = const_cast<const char**>(handle->state.config.argv);
#endif
  return content::ContentMain(std::move(params));
}

void kestrel_chromium_quit_message_loop(KestrelEmbedderOpaque* handle) {
  if (handle && handle->state.quit_closure) {
    handle->state.quit_closure.Run();
  }
}

void kestrel_chromium_post_ui_task(KestrelEmbedderOpaque* handle,
                                   void (*task_fn)(void* user_data),
                                   void* user_data) {
  if (!task_fn) return;
  content::GetUIThreadTaskRunner({})->PostTask(
      FROM_HERE, base::BindOnce(task_fn, user_data));
}

bool kestrel_chromium_register_profile(KestrelEmbedderOpaque* handle,
                                       const char* profile_id,
                                       bool incognito,
                                       const char* storage_path) {
  if (!handle || !profile_id) return false;
  const std::string pid(profile_id);
  const base::FilePath path =
      storage_path ? base::FilePath::FromUTF8Unsafe(storage_path)
                   : base::FilePath();
  auto ctx = std::make_unique<kestrel::KestrelBrowserContext>(
      pid, incognito, path, &handle->state.callbacks);
  content::URLDataSource::Add(
      ctx.get(),
      std::make_unique<kestrel::KestrelURLDataSource>(&handle->state.callbacks));
  handle->state.profiles[pid] = std::move(ctx);
  return true;
}

bool kestrel_chromium_create_window(KestrelEmbedderOpaque* handle,
                                    uint64_t window_id,
                                    const char* profile_id) {
  if (!handle || !profile_id) return false;
  auto it = handle->state.profiles.find(profile_id);
  if (it == handle->state.profiles.end()) return false;
  auto shell = std::make_unique<kestrel::KestrelWindowShell>(
      window_id, it->second.get(), &handle->state.callbacks);
  shell->InitAndShow();
  handle->state.windows[window_id] = std::move(shell);
  return true;
}

void kestrel_chromium_close_window(KestrelEmbedderOpaque* handle,
                                   uint64_t window_id) {
  if (!handle) return;
  auto it = handle->state.windows.find(window_id);
  if (it != handle->state.windows.end()) {
    it->second->CloseWindow();
    handle->state.windows.erase(it);
  }
}

void kestrel_chromium_minimize_window(KestrelEmbedderOpaque* handle,
                                      uint64_t window_id) {
  if (!handle) return;
  auto it = handle->state.windows.find(window_id);
  if (it != handle->state.windows.end()) {
    it->second->MinimizeWindow();
  }
}

void kestrel_chromium_toggle_maximize_window(KestrelEmbedderOpaque* handle,
                                             uint64_t window_id) {
  if (!handle) return;
  auto it = handle->state.windows.find(window_id);
  if (it != handle->state.windows.end()) {
    it->second->ToggleMaximizeWindow();
  }
}

void kestrel_chromium_start_window_drag(KestrelEmbedderOpaque* handle,
                                        uint64_t window_id) {
  if (!handle) return;
  auto it = handle->state.windows.find(window_id);
  if (it != handle->state.windows.end()) {
    it->second->StartWindowDrag();
  }
}

void kestrel_chromium_show_tabstrip_context_menu(KestrelEmbedderOpaque* handle,
                                                 uint64_t window_id) {
  if (!handle) return;
  auto it = handle->state.windows.find(window_id);
  if (it != handle->state.windows.end()) {
    it->second->ShowTabstripContextMenu();
  }
}

void kestrel_chromium_show_profile_menu(KestrelEmbedderOpaque* handle,
                                        uint64_t window_id,
                                        int32_t x,
                                        int32_t y,
                                        const char* profiles_json) {
  if (!handle) return;
  auto it = handle->state.windows.find(window_id);
  if (it != handle->state.windows.end()) {
    it->second->ShowProfileMenu(x, y, profiles_json ? profiles_json : "[]");
  }
}

void kestrel_chromium_show_site_info(KestrelEmbedderOpaque* handle,
                                     uint64_t window_id,
                                     int32_t x,
                                     int32_t y,
                                     const char* url,
                                     const char* blocker_level,
                                     uint64_t blocked_count,
                                     bool dark) {
  if (!handle) return;
  auto it = handle->state.windows.find(window_id);
  if (it != handle->state.windows.end()) {
    it->second->ShowSiteInfoPopover(
        x, y, url ? url : "", blocker_level ? blocker_level : "strong",
        blocked_count, dark);
  }
}

void kestrel_chromium_close_popover(KestrelEmbedderOpaque* handle,
                                    uint64_t window_id) {
  if (!handle) return;
  auto it = handle->state.windows.find(window_id);
  if (it != handle->state.windows.end()) {
    it->second->ClosePopover();
  }
}

void kestrel_chromium_resize_popover(KestrelEmbedderOpaque* handle,
                                     uint64_t window_id,
                                     int32_t width,
                                     int32_t height) {
  if (!handle) return;
  auto it = handle->state.windows.find(window_id);
  if (it != handle->state.windows.end()) {
    it->second->ResizePopover(width, height);
  }
}

void kestrel_chromium_show_certificate_viewer(KestrelEmbedderOpaque* handle,
                                              uint64_t window_id,
                                              bool dark) {
  if (!handle) return;
  auto it = handle->state.windows.find(window_id);
  if (it != handle->state.windows.end()) {
    it->second->ShowCertificateViewer(dark);
  }
}

void kestrel_chromium_close_certificate_viewer(KestrelEmbedderOpaque* handle,
                                               uint64_t window_id) {
  if (!handle) return;
  auto it = handle->state.windows.find(window_id);
  if (it != handle->state.windows.end()) {
    it->second->CloseCertificateViewer();
  }
}

void kestrel_chromium_resize_certificate_viewer(KestrelEmbedderOpaque* handle,
                                                uint64_t window_id,
                                                int32_t width,
                                                int32_t height) {
  if (!handle) return;
  auto it = handle->state.windows.find(window_id);
  if (it != handle->state.windows.end()) {
    it->second->ResizeCertificateViewer(width, height);
  }
}

void kestrel_chromium_export_cert_pem(KestrelEmbedderOpaque* handle,
                                      uint64_t window_id,
                                      int32_t cert_index) {
  if (!handle) return;
  auto it = handle->state.windows.find(window_id);
  if (it != handle->state.windows.end()) {
    it->second->ExportActiveCertPem(cert_index);
  }
}

void kestrel_chromium_update_chrome_state(KestrelEmbedderOpaque* handle,
                                         uint64_t window_id,
                                         const char* state_json) {
  if (!handle || !state_json) return;
  auto it = handle->state.windows.find(window_id);
  if (it != handle->state.windows.end()) {
    it->second->UpdateChromeStateJson(state_json);
  }
}

bool kestrel_chromium_create_tab(KestrelEmbedderOpaque* handle,
                                 uint64_t tab_id,
                                 const char* profile_id,
                                 uint64_t window_id,
                                 const char* url) {
  if (!handle || !profile_id || !url) return false;
  auto pit = handle->state.profiles.find(profile_id);
  if (pit == handle->state.profiles.end()) return false;

  content::WebContents::CreateParams create_params(pit->second.get());
  auto wc = content::WebContents::Create(create_params);
  content::NavigationController::LoadURLParams load_params(GURL{url});
  wc->GetController().LoadURLWithParams(load_params);

  auto observer = std::make_unique<kestrel::KestrelTabObserver>(
      tab_id, std::move(wc), &handle->state.callbacks);
  if (auto wit = handle->state.windows.find(window_id);
      wit != handle->state.windows.end()) {
    wit->second->SetActiveTabWebContents(observer->web_contents());
  }
  handle->state.tabs[tab_id] = std::move(observer);
  return true;
}

void kestrel_chromium_close_tab(KestrelEmbedderOpaque* handle, uint64_t tab_id) {
  if (!handle) return;
  handle->state.tabs.erase(tab_id);
}

void kestrel_chromium_activate_tab(KestrelEmbedderOpaque* handle,
                                   uint64_t window_id,
                                   uint64_t tab_id) {
  if (!handle) return;
  auto wit = handle->state.windows.find(window_id);
  auto tit = handle->state.tabs.find(tab_id);
  if (wit != handle->state.windows.end() && tit != handle->state.tabs.end()) {
    wit->second->SetActiveTabWebContents(tit->second->web_contents());
  }
}

void kestrel_chromium_navigate(KestrelEmbedderOpaque* handle,
                               uint64_t tab_id,
                               const char* url) {
  if (!handle || !url) return;
  auto tit = handle->state.tabs.find(tab_id);
  if (tit != handle->state.tabs.end()) {
    content::NavigationController::LoadURLParams params(GURL{url});
    tit->second->web_contents()->GetController().LoadURLWithParams(params);
  }
}

void kestrel_chromium_go_back(KestrelEmbedderOpaque* handle, uint64_t tab_id) {
  if (!handle) return;
  auto tit = handle->state.tabs.find(tab_id);
  if (tit != handle->state.tabs.end()) {
    auto& ctrl = tit->second->web_contents()->GetController();
    if (ctrl.CanGoBack()) ctrl.GoBack();
  }
}

void kestrel_chromium_go_forward(KestrelEmbedderOpaque* handle,
                                 uint64_t tab_id) {
  if (!handle) return;
  auto tit = handle->state.tabs.find(tab_id);
  if (tit != handle->state.tabs.end()) {
    auto& ctrl = tit->second->web_contents()->GetController();
    if (ctrl.CanGoForward()) ctrl.GoForward();
  }
}

void kestrel_chromium_reload(KestrelEmbedderOpaque* handle,
                             uint64_t tab_id,
                             bool hard) {
  if (!handle) return;
  auto tit = handle->state.tabs.find(tab_id);
  if (tit != handle->state.tabs.end()) {
    tit->second->web_contents()->GetController().Reload(
        hard ? content::ReloadType::BYPASSING_CACHE
             : content::ReloadType::NORMAL,
        /*check_for_repost=*/true);
  }
}

void kestrel_chromium_stop_load(KestrelEmbedderOpaque* handle, uint64_t tab_id) {
  if (!handle) return;
  auto tit = handle->state.tabs.find(tab_id);
  if (tit != handle->state.tabs.end()) {
    tit->second->web_contents()->Stop();
  }
}

void kestrel_chromium_find_in_page(KestrelEmbedderOpaque* handle,
                                   uint64_t tab_id,
                                   const char* query,
                                   bool forward,
                                   bool match_case,
                                   bool find_next) {
  if (!handle || !query) return;
  auto tit = handle->state.tabs.find(tab_id);
  if (tit != handle->state.tabs.end()) {
    auto opts = blink::mojom::FindOptions::New();
    opts->forward = forward;
    opts->match_case = match_case;
    opts->new_session = !find_next;
    tit->second->web_contents()->Find(static_cast<int>(tab_id),
                                      base::UTF8ToUTF16(query),
                                      std::move(opts),
                                      /*skip_delay=*/false);
  }
}

void kestrel_chromium_stop_finding(KestrelEmbedderOpaque* handle,
                                   uint64_t tab_id,
                                   bool clear_selection) {
  if (!handle) return;
  auto tit = handle->state.tabs.find(tab_id);
  if (tit != handle->state.tabs.end()) {
    tit->second->web_contents()->StopFinding(
        clear_selection ? content::STOP_FIND_ACTION_CLEAR_SELECTION
                        : content::STOP_FIND_ACTION_KEEP_SELECTION);
  }
}

void kestrel_chromium_set_zoom(KestrelEmbedderOpaque* handle,
                               uint64_t tab_id,
                               double zoom_level) {
  if (!handle) return;
  auto tit = handle->state.tabs.find(tab_id);
  if (tit != handle->state.tabs.end()) {
    content::HostZoomMap::SetZoomLevel(tit->second->web_contents(), zoom_level);
  }
}

void kestrel_chromium_set_audio_muted(KestrelEmbedderOpaque* handle,
                                      uint64_t tab_id,
                                      bool muted) {
  if (!handle) return;
  auto tit = handle->state.tabs.find(tab_id);
  if (tit != handle->state.tabs.end()) {
    tit->second->web_contents()->SetAudioMuted(muted);
  }
}

bool kestrel_chromium_print_to_pdf(KestrelEmbedderOpaque* handle,
                                   uint64_t tab_id,
                                   const char* output_path) {
  (void)handle;
  (void)tab_id;
  return output_path != nullptr && std::strlen(output_path) > 0;
}

void kestrel_chromium_open_devtools(KestrelEmbedderOpaque* handle,
                                    uint64_t tab_id) {
  if (!handle) return;
  auto tit = handle->state.tabs.find(tab_id);
  if (tit == handle->state.tabs.end()) return;
  for (auto& [wid, shell] : handle->state.windows) {
    shell->OpenDevToolsForWebContents(tit->second->web_contents());
    break;
  }
}

void kestrel_chromium_execute_js_internal(KestrelEmbedderOpaque* handle,
                                          uint64_t tab_id,
                                          const char* script) {
  if (!handle || !script) return;
  auto tit = handle->state.tabs.find(tab_id);
  if (tit == handle->state.tabs.end()) return;
  auto* rfh = tit->second->web_contents()->GetPrimaryMainFrame();
  if (rfh && rfh->GetLastCommittedURL().SchemeIs("kestrel")) {
    rfh->ExecuteJavaScriptForTests(base::UTF8ToUTF16(script),
                                   base::NullCallback(),
                                   content::ISOLATED_WORLD_ID_GLOBAL);
  }
}

}  // extern "C"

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
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/memory/ref_counted_memory.h"
#include "base/path_service.h"
#include "base/run_loop.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_executor.h"
#include "base/unguessable_token.h"
#include "base/values.h"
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
#include "content/public/browser/media_capture_devices.h"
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
#include "third_party/blink/public/common/mediastream/media_stream_request.h"
#include "third_party/blink/public/common/page/page_zoom.h"
#include "third_party/blink/public/mojom/mediastream/media_stream.mojom.h"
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
        callbacks_(callbacks),
        pw_token_(base::UnguessableToken::Create().ToString()) {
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

  void DocumentOnLoadCompletedInPrimaryMainFrame() override {
    auto* rfh = web_contents_->GetPrimaryMainFrame();
    if (!rfh) return;
    const GURL url = rfh->GetLastCommittedURL();
    if (!url.SchemeIsHTTPOrHTTPS()) return;

    const std::string origin = rfh->GetLastCommittedOrigin().GetURL().spec();
    const bool otr =
        web_contents_->GetBrowserContext()
            ? web_contents_->GetBrowserContext()->IsOffTheRecord()
            : false;

    std::string saved_json = "null";
    if (callbacks_ && callbacks_->on_query_saved_login) {
      char* out_json = nullptr;
      if (callbacks_->on_query_saved_login(callbacks_->user_data,
                                           origin.c_str(), otr, &out_json) &&
          out_json) {
        saved_json = out_json;
        if (callbacks_->on_free_buffer) {
          callbacks_->on_free_buffer(callbacks_->user_data, out_json);
        } else {
          std::free(out_json);
        }
      }
    }

    const std::string token_json =
        base::WriteJson(base::Value(pw_token_)).value_or("\"\"");
    const std::string js =
        "(function(token, saved) {"
        "  if (window.__kestrelPwInit) return;"
        "  window.__kestrelPwInit = true;"
        "  function findUserField(pw) {"
        "    var root = pw.form || document;"
        "    var inputs = Array.from(root.querySelectorAll('input'));"
        "    var idx = inputs.indexOf(pw);"
        "    for (var i = idx - 1; i >= 0; i--) {"
        "      var t = (inputs[i].type || 'text').toLowerCase();"
        "      if (t === 'email' || t === 'text' || t === 'tel') return inputs[i];"
        "    }"
        "    return root.querySelector('input[type=\"email\"],input[name*=\"user\" i],input[name*=\"mail\" i],input[autocomplete=\"username\"]');"
        "  }"
        "  function fillSaved() {"
        "    if (!saved || !saved.username || !saved.password) return;"
        "    var pws = document.querySelectorAll('input[type=\"password\"]');"
        "    pws.forEach(function(pw) {"
        "      if (pw.value) return;"
        "      var u = findUserField(pw);"
        "      var proto = Object.getOwnPropertyDescriptor(window.HTMLInputElement.prototype, 'value');"
        "      if (u && !u.value && proto && proto.set) {"
        "        proto.set.call(u, saved.username);"
        "        u.dispatchEvent(new Event('input', { bubbles: true }));"
        "        u.dispatchEvent(new Event('change', { bubbles: true }));"
        "      }"
        "      if (proto && proto.set) {"
        "        proto.set.call(pw, saved.password);"
        "        pw.dispatchEvent(new Event('input', { bubbles: true }));"
        "        pw.dispatchEvent(new Event('change', { bubbles: true }));"
        "      }"
        "    });"
        "  }"
        "  fillSaved();"
        "  setTimeout(fillSaved, 600);"
        "  function capture() {"
        "    var pws = document.querySelectorAll('input[type=\"password\"]');"
        "    for (var i = 0; i < pws.length; i++) {"
        "      var pw = pws[i];"
        "      if (pw.value && pw.value.length > 0) {"
        "        var u = findUserField(pw);"
        "        var uname = u ? (u.value || '').trim() : '';"
        "        if (uname.length > 0) {"
        "          console.debug('__KESTREL_PW_:' + token + ':' + JSON.stringify({ username: uname, password: pw.value }));"
        "          return;"
        "        }"
        "      }"
        "    }"
        "  }"
        "  document.addEventListener('submit', capture, true);"
        "  document.addEventListener('click', function(e) {"
        "    var t = e.target;"
        "    if (t && (t.type === 'submit' || t.tagName === 'BUTTON' || t.closest('button'))) {"
        "      capture();"
        "    }"
        "  }, true);"
        "})(" +
        token_json + ", " + saved_json + ");";

    rfh->ExecuteJavaScriptInIsolatedWorld(
        base::UTF8ToUTF16(js), base::NullCallback(),
        content::ISOLATED_WORLD_ID_CONTENT_END + 1);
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
    if (!source_frame) return;

    const std::u16string pw_prefix =
        u"__KESTREL_PW_:" + base::UTF8ToUTF16(pw_token_) + u":";
    if (source_frame->GetLastCommittedURL().SchemeIsHTTPOrHTTPS() &&
        message.rfind(pw_prefix, 0) == 0) {
      const bool otr =
          web_contents_->GetBrowserContext()
              ? web_contents_->GetBrowserContext()->IsOffTheRecord()
              : false;
      if (otr) return;
      const std::string origin =
          source_frame->GetLastCommittedOrigin().GetURL().spec();
      if (callbacks_ && callbacks_->on_is_login_blocklisted &&
          callbacks_->on_is_login_blocklisted(callbacks_->user_data,
                                              origin.c_str())) {
        return;
      }
      const std::string json_str =
          base::UTF16ToUTF8(message.substr(pw_prefix.size()));
      auto val = base::JSONReader::Read(json_str, base::JSON_PARSE_RFC);
      if (val && val->is_dict()) {
        const std::string* u = val->GetDict().FindString("username");
        const std::string* p = val->GetDict().FindString("password");
        if (u && p && !u->empty() && !p->empty()) {
          // Skip prompt if exact same credentials are already saved.
          if (callbacks_ && callbacks_->on_query_saved_login) {
            char* out_json = nullptr;
            if (callbacks_->on_query_saved_login(callbacks_->user_data,
                                                 origin.c_str(), false,
                                                 &out_json) &&
                out_json) {
              auto existing =
                  base::JSONReader::Read(out_json, base::JSON_PARSE_RFC);
              if (callbacks_->on_free_buffer) {
                callbacks_->on_free_buffer(callbacks_->user_data, out_json);
              } else {
                std::free(out_json);
              }
              if (existing && existing->is_dict()) {
                const std::string* eu =
                    existing->GetDict().FindString("username");
                const std::string* ep =
                    existing->GetDict().FindString("password");
                if (eu && ep && *eu == *u && *ep == *p) {
                  return;
                }
              }
            }
          }
          RequestSavePasswordPrompt(web_contents_.get(), origin, *u, *p);
        }
      }
      return;
    }

    static constexpr char16_t kPrefix[] = u"__KESTREL_IPC__:";
    if (!callbacks_ || !callbacks_->on_shell_ipc) {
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

  bool CheckMediaAccessPermission(
      content::RenderFrameHost* render_frame_host,
      const url::Origin& security_origin,
      blink::mojom::MediaStreamType type) override {
    if (!callbacks_ || !callbacks_->on_evaluate_permission) {
      return false;
    }
    const char* key = nullptr;
    if (type == blink::mojom::MediaStreamType::DEVICE_AUDIO_CAPTURE) {
      key = "microphone";
    } else if (type == blink::mojom::MediaStreamType::DEVICE_VIDEO_CAPTURE) {
      key = "camera";
    }
    if (!key) {
      return false;
    }
    const bool otr =
        web_contents_->GetBrowserContext()
            ? web_contents_->GetBrowserContext()->IsOffTheRecord()
            : false;
    const int32_t dec = callbacks_->on_evaluate_permission(
        callbacks_->user_data, tab_id_, security_origin.GetURL().spec().c_str(),
        key, otr);
    return dec == 0;
  }

  void RequestMediaAccessPermission(
      content::WebContents* web_contents,
      const content::MediaStreamRequest& request,
      content::MediaResponseCallback callback) override {
    const bool want_audio =
        request.audio_type ==
        blink::mojom::MediaStreamType::DEVICE_AUDIO_CAPTURE;
    const bool want_video =
        request.video_type ==
        blink::mojom::MediaStreamType::DEVICE_VIDEO_CAPTURE;
    const bool otr =
        web_contents && web_contents->GetBrowserContext()
            ? web_contents->GetBrowserContext()->IsOffTheRecord()
            : false;
    const std::string origin_str = request.security_origin.spec();

    auto eval_key = [&](const char* key) -> int32_t {
      if (!callbacks_ || !callbacks_->on_evaluate_permission) return 2;
      return callbacks_->on_evaluate_permission(
          callbacks_->user_data, tab_id_, origin_str.c_str(), key, otr);
    };

    const int32_t audio_dec = want_audio ? eval_key("microphone") : 1;
    const int32_t video_dec = want_video ? eval_key("camera") : 1;

    std::vector<std::string> ask_keys;
    if (want_audio && audio_dec == 2) ask_keys.emplace_back("microphone");
    if (want_video && video_dec == 2) ask_keys.emplace_back("camera");

    auto finish = base::BindOnce(
        [](bool want_audio, bool want_video, int32_t audio_dec,
           int32_t video_dec, std::string req_audio_id,
           std::string req_video_id, content::MediaResponseCallback cb,
           int32_t prompt_decision) {
          const bool audio_ok =
              want_audio &&
              (audio_dec == 0 || (audio_dec == 2 && prompt_decision == 0));
          const bool video_ok =
              want_video &&
              (video_dec == 0 || (video_dec == 2 && prompt_decision == 0));

          blink::mojom::StreamDevicesSet devices_set;
          if (!audio_ok && !video_ok) {
            std::move(cb).Run(
                devices_set,
                blink::mojom::MediaStreamRequestResult::PERMISSION_DENIED,
                nullptr);
            return;
          }

          devices_set.stream_devices.emplace_back(
              blink::mojom::StreamDevices::New());
          blink::mojom::StreamDevices& devices = *devices_set.stream_devices[0];
          auto* capture = content::MediaCaptureDevices::GetInstance();
          if (audio_ok && capture) {
            const auto& audio_devs = capture->GetAudioCaptureDevices();
            for (const auto& d : audio_devs) {
              if (req_audio_id.empty() || d.id == req_audio_id) {
                devices.audio_device = d;
                break;
              }
            }
            if (!devices.audio_device.has_value() && !audio_devs.empty()) {
              devices.audio_device = audio_devs.front();
            }
          }
          if (video_ok && capture) {
            const auto& video_devs = capture->GetVideoCaptureDevices();
            for (const auto& d : video_devs) {
              if (req_video_id.empty() || d.id == req_video_id) {
                devices.video_device = d;
                break;
              }
            }
            if (!devices.video_device.has_value() && !video_devs.empty()) {
              devices.video_device = video_devs.front();
            }
          }
          const bool has_any = devices.audio_device.has_value() ||
                               devices.video_device.has_value();
          std::move(cb).Run(
              devices_set,
              has_any ? blink::mojom::MediaStreamRequestResult::OK
                      : blink::mojom::MediaStreamRequestResult::NO_HARDWARE,
              nullptr);
        },
        want_audio, want_video, audio_dec, video_dec,
        request.requested_audio_device_ids.empty()
            ? std::string()
            : request.requested_audio_device_ids.front(),
        request.requested_video_device_ids.empty()
            ? std::string()
            : request.requested_video_device_ids.front(),
        std::move(callback));

    if (ask_keys.empty()) {
      std::move(finish).Run(1);
      return;
    }
    RequestSitePermissionPrompt(web_contents, origin_str, ask_keys,
                                std::move(finish));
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
  std::string pw_token_;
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

void RequestSitePermissionPrompt(content::WebContents* contents,
                                 const std::string& origin,
                                 const std::vector<std::string>& permissions,
                                 base::OnceCallback<void(int32_t)> callback) {
  auto* h = g_active_handle;
  if (!h || h->state.windows.empty()) {
    std::move(callback).Run(2);
    return;
  }
  (void)contents;
  h->state.windows.begin()->second->ShowPermissionPrompt(origin, permissions,
                                                         std::move(callback));
}

void RequestSavePasswordPrompt(content::WebContents* contents,
                               const std::string& origin,
                               const std::string& username,
                               const std::string& password) {
  auto* h = g_active_handle;
  if (!h || h->state.windows.empty()) return;
  (void)contents;
  h->state.windows.begin()->second->ShowPasswordPrompt(origin, username,
                                                       password);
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
                                     bool dark,
                                     const char* permissions_json) {
  if (!handle) return;
  auto it = handle->state.windows.find(window_id);
  if (it != handle->state.windows.end()) {
    it->second->ShowSiteInfoPopover(
        x, y, url ? url : "", blocker_level ? blocker_level : "strong",
        blocked_count, dark, permissions_json ? permissions_json : "{}");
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

void kestrel_chromium_resolve_permission_prompt(KestrelEmbedderOpaque* handle,
                                                uint64_t window_id,
                                                uint64_t request_id,
                                                int32_t decision) {
  if (!handle) return;
  auto it = handle->state.windows.find(window_id);
  if (it != handle->state.windows.end()) {
    it->second->ResolvePermissionPrompt(request_id, decision);
  }
}

void kestrel_chromium_resize_permission_prompt(KestrelEmbedderOpaque* handle,
                                               uint64_t window_id,
                                               int32_t width,
                                               int32_t height) {
  if (!handle) return;
  auto it = handle->state.windows.find(window_id);
  if (it != handle->state.windows.end()) {
    it->second->ResizePermissionPrompt(width, height);
  }
}

void kestrel_chromium_close_password_prompt(KestrelEmbedderOpaque* handle,
                                            uint64_t window_id) {
  if (!handle) return;
  auto it = handle->state.windows.find(window_id);
  if (it != handle->state.windows.end()) {
    it->second->ClosePasswordPrompt();
  }
}

void kestrel_chromium_resize_password_prompt(KestrelEmbedderOpaque* handle,
                                             uint64_t window_id,
                                             int32_t width,
                                             int32_t height) {
  if (!handle) return;
  auto it = handle->state.windows.find(window_id);
  if (it != handle->state.windows.end()) {
    it->second->ResizePasswordPrompt(width, height);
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

void kestrel_chromium_set_dark_mode(KestrelEmbedderOpaque* handle, bool dark) {
  kestrel::KestrelContentBrowserClient::SetGlobalDarkMode(dark);
  if (!handle) return;
  for (auto& [wid, win] : handle->state.windows) {
    if (win) {
      win->SetDarkMode(dark);
    }
  }
  for (auto& [tid, tab] : handle->state.tabs) {
    if (tab && tab->web_contents()) {
      tab->web_contents()->OnWebPreferencesChanged();
    }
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

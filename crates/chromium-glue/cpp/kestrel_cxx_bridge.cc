#include "crates/chromium-glue/cpp/kestrel_cxx_bridge.h"
#include "chromium-glue/src/bridge.rs.h"

#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#if defined(KESTREL_LINK_CHROMIUM_EMBEDDER)
#include "chromium/kestrel_embedder/kestrel_chromium_api.h"
#endif

namespace kestrel::bridge {

#if defined(KESTREL_LINK_CHROMIUM_EMBEDDER)

namespace {

void cb_on_title_updated(void*, uint64_t tab_id, const char* title) {
  on_title_updated(tab_id, rust::Str(title ? title : ""));
}

void cb_on_url_committed(void*,
                         uint64_t tab_id,
                         const char* url,
                         bool can_go_back,
                         bool can_go_forward) {
  on_url_committed(tab_id, rust::Str(url ? url : ""), can_go_back,
                   can_go_forward);
}

void cb_on_loading_changed(void*,
                           uint64_t tab_id,
                           bool is_loading,
                           double progress,
                           int32_t error_code,
                           const char* error_text) {
  on_loading_changed(tab_id, is_loading, progress, error_code,
                     rust::Str(error_text ? error_text : ""));
}

void cb_on_render_process_gone(void*, uint64_t tab_id, int32_t status_code) {
  on_render_process_gone(tab_id, status_code);
}

void cb_on_download_started(void*,
                            uint32_t download_id,
                            const char* url,
                            const char* suggested_filename,
                            const char* mime_type,
                            int64_t total_bytes) {
  on_download_started(download_id, rust::Str(url ? url : ""),
                      rust::Str(suggested_filename ? suggested_filename : ""),
                      rust::Str(mime_type ? mime_type : ""), total_bytes);
}

void cb_on_fullscreen_changed(void*, uint64_t tab_id, bool fullscreen) {
  on_fullscreen_changed(tab_id, fullscreen);
}

void cb_on_popup_blocked(void*, uint64_t source_tab_id, const char* target_url) {
  on_popup_blocked(source_tab_id, rust::Str(target_url ? target_url : ""));
}

bool cb_on_internal_resource_request(void*,
                                     const char* url,
                                     uint16_t* out_status,
                                     char** out_mime,
                                     char** out_csp,
                                     uint8_t** out_body,
                                     size_t* out_body_len) {
  auto res = on_internal_resource_request(rust::Str(url ? url : ""));
  if (out_status) *out_status = res.status;
  if (out_mime) {
    *out_mime = static_cast<char*>(std::malloc(res.mime_type.size() + 1));
    std::memcpy(*out_mime, res.mime_type.data(), res.mime_type.size());
    (*out_mime)[res.mime_type.size()] = '\0';
  }
  if (out_csp) {
    *out_csp = static_cast<char*>(std::malloc(res.csp.size() + 1));
    std::memcpy(*out_csp, res.csp.data(), res.csp.size());
    (*out_csp)[res.csp.size()] = '\0';
  }
  if (out_body && out_body_len) {
    *out_body_len = res.body.size();
    *out_body = static_cast<uint8_t*>(std::malloc(res.body.size()));
    if (!res.body.empty()) {
      std::memcpy(*out_body, res.body.data(), res.body.size());
    }
  }
  return res.handled;
}

void cb_on_free_buffer(void*, void* ptr) { std::free(ptr); }

void cb_on_shell_ipc(void*,
                     uint64_t window_id,
                     uint64_t tab_id,
                     const char* origin,
                     const char* payload_json) {
  on_shell_ipc(window_id, tab_id, rust::Str(origin ? origin : ""),
               rust::Str(payload_json ? payload_json : ""));
}

int32_t cb_on_evaluate_permission(void*,
                                  uint64_t tab_id,
                                  const char* origin,
                                  const char* permission_key,
                                  bool is_incognito) {
  return on_evaluate_permission(tab_id, rust::Str(origin ? origin : ""),
                                rust::Str(permission_key ? permission_key : ""),
                                is_incognito);
}

int32_t cb_on_evaluate_certificate_error(void*,
                                         uint64_t tab_id,
                                         const char* host,
                                         const char* cert_fingerprint_sha256,
                                         bool is_hsts) {
  return on_evaluate_certificate_error(
      tab_id, rust::Str(host ? host : ""),
      rust::Str(cert_fingerprint_sha256 ? cert_fingerprint_sha256 : ""),
      is_hsts);
}

bool cb_on_evaluate_url_request(void*,
                                const char* url,
                                const char* first_party_url,
                                const char* resource_type,
                                bool is_incognito,
                                char** out_redirect_url,
                                bool* out_add_gpc_header) {
  auto res = on_evaluate_url_request(
      rust::Str(url ? url : ""),
      rust::Str(first_party_url ? first_party_url : ""),
      rust::Str(resource_type ? resource_type : ""), is_incognito);
  if (out_add_gpc_header) *out_add_gpc_header = res.add_gpc_header;
  if (out_redirect_url && res.has_redirect) {
    *out_redirect_url =
        static_cast<char*>(std::malloc(res.redirect_url.size() + 1));
    std::memcpy(*out_redirect_url, res.redirect_url.data(),
                res.redirect_url.size());
    (*out_redirect_url)[res.redirect_url.size()] = '\0';
  }
  return res.block;
}

bool cb_on_query_saved_login(void*,
                             const char* origin,
                             bool is_incognito,
                             char** out_login_json) {
  auto json =
      on_query_saved_login(rust::Str(origin ? origin : ""), is_incognito);
  if (json.empty()) {
    return false;
  }
  if (out_login_json) {
    *out_login_json = static_cast<char*>(std::malloc(json.size() + 1));
    std::memcpy(*out_login_json, json.data(), json.size());
    (*out_login_json)[json.size()] = '\0';
  }
  return true;
}

bool cb_on_is_login_blocklisted(void*, const char* origin) {
  return on_is_login_blocklisted(rust::Str(origin ? origin : ""));
}

void cb_on_ready(void*) { on_runtime_ready(); }
void cb_run_ui_task(void* data) {
  auto task_id = reinterpret_cast<uintptr_t>(data);
  on_ui_task(static_cast<uint64_t>(task_id));
}

}  // namespace

struct ChromiumRuntime::Impl {
  KestrelEmbedderOpaque* handle = nullptr;
  std::vector<std::string> argv_storage;
  std::vector<const char*> argv_ptrs;
  ~Impl() {
    if (handle) {
      kestrel_chromium_destroy(handle);
      handle = nullptr;
    }
  }
};

ChromiumRuntime::~ChromiumRuntime() { delete impl; }

std::unique_ptr<ChromiumRuntime> init_chromium(
    rust::Slice<const rust::Str> argv,
    rust::Str cache_dir,
    rust::Str log_file,
    int32_t log_level,
    bool enable_sandbox,
    bool enable_site_isolation,
    bool enable_extensions) {
  std::string cache(cache_dir.data(), cache_dir.size());
  std::string log(log_file.data(), log_file.size());
  auto rt = std::make_unique<ChromiumRuntime>();
  rt->impl = new ChromiumRuntime::Impl();
  rt->impl->argv_storage.reserve(argv.size());
  rt->impl->argv_ptrs.reserve(argv.size());
  for (const auto& a : argv) {
    rt->impl->argv_storage.emplace_back(a.data(), a.size());
  }
  for (const auto& s : rt->impl->argv_storage) {
    rt->impl->argv_ptrs.push_back(s.c_str());
  }

  KestrelChromiumConfig cfg{};
  cfg.cache_dir = cache.empty() ? nullptr : cache.c_str();
  cfg.log_file = log.empty() ? nullptr : log.c_str();
  cfg.log_level = log_level;
  cfg.enable_sandbox = enable_sandbox;
  cfg.enable_site_isolation = enable_site_isolation;
  cfg.enable_extensions = enable_extensions;
  cfg.argc = static_cast<int>(rt->impl->argv_ptrs.size());
  cfg.argv = rt->impl->argv_ptrs.empty() ? nullptr : rt->impl->argv_ptrs.data();

  KestrelEmbedderCallbacks cbs{};
  cbs.on_title_updated = cb_on_title_updated;
  cbs.on_url_committed = cb_on_url_committed;
  cbs.on_loading_changed = cb_on_loading_changed;
  cbs.on_render_process_gone = cb_on_render_process_gone;
  cbs.on_download_started = cb_on_download_started;
  cbs.on_fullscreen_changed = cb_on_fullscreen_changed;
  cbs.on_popup_blocked = cb_on_popup_blocked;
  cbs.on_internal_resource_request = cb_on_internal_resource_request;
  cbs.on_free_buffer = cb_on_free_buffer;
  cbs.on_shell_ipc = cb_on_shell_ipc;
  cbs.on_evaluate_permission = cb_on_evaluate_permission;
  cbs.on_evaluate_certificate_error = cb_on_evaluate_certificate_error;
  cbs.on_evaluate_url_request = cb_on_evaluate_url_request;
  cbs.on_query_saved_login = cb_on_query_saved_login;
  cbs.on_is_login_blocklisted = cb_on_is_login_blocklisted;

  rt->impl->handle = kestrel_chromium_create(&cfg, &cbs);
  return rt;
}

int32_t run_message_loop(ChromiumRuntime& rt) {
  return kestrel_chromium_run_message_loop(rt.impl->handle, cb_on_ready, nullptr);
}

void quit_message_loop(ChromiumRuntime& rt) {
  kestrel_chromium_quit_message_loop(rt.impl->handle);
}

void post_ui_task(ChromiumRuntime& rt, uint64_t task_id) {
  kestrel_chromium_post_ui_task(
      rt.impl->handle, cb_run_ui_task,
      reinterpret_cast<void*>(static_cast<uintptr_t>(task_id)));
}

bool register_profile(ChromiumRuntime& rt,
                      rust::Str profile_id,
                      bool incognito,
                      rust::Str storage_path) {
  std::string pid(profile_id.data(), profile_id.size());
  std::string path(storage_path.data(), storage_path.size());
  return kestrel_chromium_register_profile(
      rt.impl->handle, pid.c_str(), incognito, path.empty() ? nullptr : path.c_str());
}

bool create_window(ChromiumRuntime& rt,
                   uint64_t window_id,
                   rust::Str profile_id) {
  std::string pid(profile_id.data(), profile_id.size());
  return kestrel_chromium_create_window(rt.impl->handle, window_id, pid.c_str());
}

void close_window(ChromiumRuntime& rt, uint64_t window_id) {
  kestrel_chromium_close_window(rt.impl->handle, window_id);
}

void minimize_window(ChromiumRuntime& rt, uint64_t window_id) {
  kestrel_chromium_minimize_window(rt.impl->handle, window_id);
}

void toggle_maximize_window(ChromiumRuntime& rt, uint64_t window_id) {
  kestrel_chromium_toggle_maximize_window(rt.impl->handle, window_id);
}

void start_window_drag(ChromiumRuntime& rt, uint64_t window_id) {
  kestrel_chromium_start_window_drag(rt.impl->handle, window_id);
}

void show_tabstrip_context_menu(ChromiumRuntime& rt, uint64_t window_id) {
  kestrel_chromium_show_tabstrip_context_menu(rt.impl->handle, window_id);
}

void show_profile_menu(ChromiumRuntime& rt,
                       uint64_t window_id,
                       int32_t x,
                       int32_t y,
                       rust::Str profiles_json) {
  std::string pj(profiles_json.data(), profiles_json.size());
  kestrel_chromium_show_profile_menu(rt.impl->handle, window_id, x, y,
                                     pj.c_str());
}

void show_site_info(ChromiumRuntime& rt,
                    uint64_t window_id,
                    int32_t x,
                    int32_t y,
                    rust::Str url,
                    rust::Str blocker_level,
                    uint64_t blocked_count,
                    bool dark,
                    rust::Str permissions_json) {
  std::string u(url.data(), url.size());
  std::string bl(blocker_level.data(), blocker_level.size());
  std::string pj(permissions_json.data(), permissions_json.size());
  kestrel_chromium_show_site_info(rt.impl->handle, window_id, x, y, u.c_str(),
                                  bl.c_str(), blocked_count, dark, pj.c_str());
}

void close_popover(ChromiumRuntime& rt, uint64_t window_id) {
  kestrel_chromium_close_popover(rt.impl->handle, window_id);
}

void resize_popover(ChromiumRuntime& rt,
                    uint64_t window_id,
                    int32_t width,
                    int32_t height) {
  kestrel_chromium_resize_popover(rt.impl->handle, window_id, width, height);
}

void resolve_permission_prompt(ChromiumRuntime& rt,
                               uint64_t window_id,
                               uint64_t request_id,
                               int32_t decision) {
  kestrel_chromium_resolve_permission_prompt(rt.impl->handle, window_id,
                                             request_id, decision);
}

void resize_permission_prompt(ChromiumRuntime& rt,
                              uint64_t window_id,
                              int32_t width,
                              int32_t height) {
  kestrel_chromium_resize_permission_prompt(rt.impl->handle, window_id, width,
                                            height);
}

void close_password_prompt(ChromiumRuntime& rt, uint64_t window_id) {
  kestrel_chromium_close_password_prompt(rt.impl->handle, window_id);
}

void resize_password_prompt(ChromiumRuntime& rt,
                            uint64_t window_id,
                            int32_t width,
                            int32_t height) {
  kestrel_chromium_resize_password_prompt(rt.impl->handle, window_id, width,
                                          height);
}

void show_certificate_viewer(ChromiumRuntime& rt,
                             uint64_t window_id,
                             bool dark) {
  kestrel_chromium_show_certificate_viewer(rt.impl->handle, window_id, dark);
}

void close_certificate_viewer(ChromiumRuntime& rt, uint64_t window_id) {
  kestrel_chromium_close_certificate_viewer(rt.impl->handle, window_id);
}

void resize_certificate_viewer(ChromiumRuntime& rt,
                                uint64_t window_id,
                                int32_t width,
                                int32_t height) {
  kestrel_chromium_resize_certificate_viewer(rt.impl->handle, window_id, width,
                                             height);
}

void export_cert_pem(ChromiumRuntime& rt,
                     uint64_t window_id,
                     int32_t cert_index) {
  kestrel_chromium_export_cert_pem(rt.impl->handle, window_id, cert_index);
}

void update_chrome_state(ChromiumRuntime& rt,
                         uint64_t window_id,
                         rust::Str state_json) {
  std::string json(state_json.data(), state_json.size());
  kestrel_chromium_update_chrome_state(rt.impl->handle, window_id, json.c_str());
}

void set_dark_mode(ChromiumRuntime& rt, bool dark) {
  kestrel_chromium_set_dark_mode(rt.impl->handle, dark);
}

bool create_tab(ChromiumRuntime& rt,
                uint64_t tab_id,
                rust::Str profile_id,
                uint64_t window_id,
                rust::Str url) {
  std::string pid(profile_id.data(), profile_id.size());
  std::string u(url.data(), url.size());
  return kestrel_chromium_create_tab(rt.impl->handle, tab_id, pid.c_str(), window_id,
                                     u.c_str());
}

void close_tab(ChromiumRuntime& rt, uint64_t tab_id) {
  kestrel_chromium_close_tab(rt.impl->handle, tab_id);
}

void activate_tab(ChromiumRuntime& rt, uint64_t window_id, uint64_t tab_id) {
  kestrel_chromium_activate_tab(rt.impl->handle, window_id, tab_id);
}

void navigate(ChromiumRuntime& rt, uint64_t tab_id, rust::Str url) {
  std::string u(url.data(), url.size());
  kestrel_chromium_navigate(rt.impl->handle, tab_id, u.c_str());
}

void go_back(ChromiumRuntime& rt, uint64_t tab_id) {
  kestrel_chromium_go_back(rt.impl->handle, tab_id);
}

void go_forward(ChromiumRuntime& rt, uint64_t tab_id) {
  kestrel_chromium_go_forward(rt.impl->handle, tab_id);
}

void reload(ChromiumRuntime& rt, uint64_t tab_id, bool hard) {
  kestrel_chromium_reload(rt.impl->handle, tab_id, hard);
}

void stop_load(ChromiumRuntime& rt, uint64_t tab_id) {
  kestrel_chromium_stop_load(rt.impl->handle, tab_id);
}

void find_in_page(ChromiumRuntime& rt,
                  uint64_t tab_id,
                  rust::Str query,
                  bool forward,
                  bool match_case,
                  bool find_next) {
  std::string q(query.data(), query.size());
  kestrel_chromium_find_in_page(rt.impl->handle, tab_id, q.c_str(), forward,
                                match_case, find_next);
}

void stop_finding(ChromiumRuntime& rt, uint64_t tab_id, bool clear_selection) {
  kestrel_chromium_stop_finding(rt.impl->handle, tab_id, clear_selection);
}

void set_zoom(ChromiumRuntime& rt, uint64_t tab_id, double zoom_level) {
  kestrel_chromium_set_zoom(rt.impl->handle, tab_id, zoom_level);
}

void set_audio_muted(ChromiumRuntime& rt, uint64_t tab_id, bool muted) {
  kestrel_chromium_set_audio_muted(rt.impl->handle, tab_id, muted);
}

bool print_to_pdf(ChromiumRuntime& rt,
                  uint64_t tab_id,
                  rust::Str output_path) {
  std::string p(output_path.data(), output_path.size());
  return kestrel_chromium_print_to_pdf(rt.impl->handle, tab_id, p.c_str());
}

void open_devtools(ChromiumRuntime& rt, uint64_t tab_id) {
  kestrel_chromium_open_devtools(rt.impl->handle, tab_id);
}

void execute_js_internal(ChromiumRuntime& rt,
                         uint64_t tab_id,
                         rust::Str script) {
  std::string s(script.data(), script.size());
  kestrel_chromium_execute_js_internal(rt.impl->handle, tab_id, s.c_str());
}

#else  // Host-only C++ bridge backend when libkestrel_chromium is not linked

struct ProfileEntry {
  bool incognito = false;
  std::string storage_path;
};

struct TabEntry {
  uint64_t window_id = 0;
  std::string profile_id;
  std::vector<std::string> history;
  size_t history_idx = 0;
  double zoom = 0.0;
  bool muted = false;
};

struct ChromiumRuntime::Impl {
  bool sandbox_enabled = true;
  bool site_isolation_enabled = true;
  bool extensions_enabled = true;
  bool running = false;
  std::unordered_map<std::string, ProfileEntry> profiles;
  std::unordered_map<uint64_t, std::string> windows;
  std::unordered_map<uint64_t, TabEntry> tabs;
  std::unordered_map<uint64_t, uint64_t> active_tabs;
  std::unordered_map<uint64_t, std::string> chrome_states;
};

ChromiumRuntime::~ChromiumRuntime() { delete impl; }

std::unique_ptr<ChromiumRuntime> init_chromium(rust::Slice<const rust::Str>,
                                               rust::Str,
                                               rust::Str,
                                               int32_t,
                                               bool enable_sandbox,
                                               bool enable_site_isolation,
                                               bool enable_extensions) {
  auto rt = std::make_unique<ChromiumRuntime>();
  rt->impl = new ChromiumRuntime::Impl();
  rt->impl->sandbox_enabled = enable_sandbox;
  rt->impl->site_isolation_enabled = enable_site_isolation;
  rt->impl->extensions_enabled = enable_extensions;
  return rt;
}

int32_t run_message_loop(ChromiumRuntime& rt) {
  rt.impl->running = true;
  on_runtime_ready();
  rt.impl->running = false;
  return 0;
}

void quit_message_loop(ChromiumRuntime& rt) { rt.impl->running = false; }

void post_ui_task(ChromiumRuntime&, uint64_t task_id) { on_ui_task(task_id); }

bool register_profile(ChromiumRuntime& rt,
                      rust::Str profile_id,
                      bool incognito,
                      rust::Str storage_path) {
  std::string pid(profile_id.data(), profile_id.size());
  std::string path(storage_path.data(), storage_path.size());
  rt.impl->profiles[pid] = ProfileEntry{incognito, incognito ? std::string() : path};
  return true;
}

bool create_window(ChromiumRuntime& rt,
                   uint64_t window_id,
                   rust::Str profile_id) {
  std::string pid(profile_id.data(), profile_id.size());
  if (rt.impl->profiles.find(pid) == rt.impl->profiles.end()) {
    return false;
  }
  rt.impl->windows[window_id] = pid;
  return true;
}

void close_window(ChromiumRuntime& rt, uint64_t window_id) {
  rt.impl->windows.erase(window_id);
  rt.impl->active_tabs.erase(window_id);
  rt.impl->chrome_states.erase(window_id);
}

void minimize_window(ChromiumRuntime&, uint64_t) {}
void toggle_maximize_window(ChromiumRuntime&, uint64_t) {}

void update_chrome_state(ChromiumRuntime& rt,
                         uint64_t window_id,
                         rust::Str state_json) {
  rt.impl->chrome_states[window_id] =
      std::string(state_json.data(), state_json.size());
}

bool create_tab(ChromiumRuntime& rt,
                uint64_t tab_id,
                rust::Str profile_id,
                uint64_t window_id,
                rust::Str url) {
  std::string pid(profile_id.data(), profile_id.size());
  if (rt.impl->profiles.find(pid) == rt.impl->profiles.end()) {
    return false;
  }
  std::string u(url.data(), url.size());
  TabEntry entry;
  entry.window_id = window_id;
  entry.profile_id = pid;
  entry.history.push_back(u);
  entry.history_idx = 0;
  rt.impl->tabs[tab_id] = std::move(entry);
  rt.impl->active_tabs[window_id] = tab_id;
  navigate(rt, tab_id, url);
  return true;
}

void close_tab(ChromiumRuntime& rt, uint64_t tab_id) { rt.impl->tabs.erase(tab_id); }

void activate_tab(ChromiumRuntime& rt, uint64_t window_id, uint64_t tab_id) {
  if (rt.impl->tabs.find(tab_id) != rt.impl->tabs.end()) {
    rt.impl->active_tabs[window_id] = tab_id;
  }
}

void navigate(ChromiumRuntime& rt, uint64_t tab_id, rust::Str url) {
  auto it = rt.impl->tabs.find(tab_id);
  if (it == rt.impl->tabs.end()) return;
  std::string target(url.data(), url.size());

  bool incognito = false;
  if (auto pit = rt.impl->profiles.find(it->second.profile_id);
      pit != rt.impl->profiles.end()) {
    incognito = pit->second.incognito;
  }
  auto filter = on_evaluate_url_request(rust::Str(target.c_str()),
                                        rust::Str(target.c_str()),
                                        rust::Str("document"), incognito);
  if (filter.block) {
    on_loading_changed(tab_id, false, 1.0, -20,
                       rust::Str("ERR_BLOCKED_BY_CLIENT"));
    return;
  }
  if (filter.has_redirect) {
    target = std::string(filter.redirect_url.data(), filter.redirect_url.size());
  }

  if (target.rfind("kestrel://", 0) == 0) {
    (void)on_internal_resource_request(rust::Str(target.c_str()));
  }

  auto& hist = it->second.history;
  if (hist.empty() || hist[it->second.history_idx] != target) {
    if (it->second.history_idx + 1 < hist.size()) {
      hist.resize(it->second.history_idx + 1);
    }
    hist.push_back(target);
    it->second.history_idx = hist.size() - 1;
  }

  on_loading_changed(tab_id, true, 0.25, 0, rust::Str(""));
  on_url_committed(tab_id, rust::Str(target.c_str()),
                   it->second.history_idx > 0,
                   it->second.history_idx + 1 < hist.size());
  on_title_updated(tab_id, rust::Str(target.c_str()));
  on_loading_changed(tab_id, false, 1.0, 0, rust::Str(""));
}

void go_back(ChromiumRuntime& rt, uint64_t tab_id) {
  auto it = rt.impl->tabs.find(tab_id);
  if (it == rt.impl->tabs.end() || it->second.history_idx == 0) return;
  it->second.history_idx--;
  const std::string& target = it->second.history[it->second.history_idx];
  on_url_committed(tab_id, rust::Str(target.c_str()),
                   it->second.history_idx > 0,
                   it->second.history_idx + 1 < it->second.history.size());
}

void go_forward(ChromiumRuntime& rt, uint64_t tab_id) {
  auto it = rt.impl->tabs.find(tab_id);
  if (it == rt.impl->tabs.end() ||
      it->second.history_idx + 1 >= it->second.history.size()) {
    return;
  }
  it->second.history_idx++;
  const std::string& target = it->second.history[it->second.history_idx];
  on_url_committed(tab_id, rust::Str(target.c_str()),
                   it->second.history_idx > 0,
                   it->second.history_idx + 1 < it->second.history.size());
}

void reload(ChromiumRuntime& rt, uint64_t tab_id, bool) {
  auto it = rt.impl->tabs.find(tab_id);
  if (it == rt.impl->tabs.end() || it->second.history.empty()) return;
  const std::string& target = it->second.history[it->second.history_idx];
  on_loading_changed(tab_id, true, 0.5, 0, rust::Str(""));
  on_url_committed(tab_id, rust::Str(target.c_str()),
                   it->second.history_idx > 0,
                   it->second.history_idx + 1 < it->second.history.size());
  on_loading_changed(tab_id, false, 1.0, 0, rust::Str(""));
}

void stop_load(ChromiumRuntime&, uint64_t tab_id) {
  on_loading_changed(tab_id, false, 1.0, 0, rust::Str(""));
}

void find_in_page(ChromiumRuntime&, uint64_t, rust::Str, bool, bool, bool) {}
void stop_finding(ChromiumRuntime&, uint64_t, bool) {}

void set_zoom(ChromiumRuntime& rt, uint64_t tab_id, double zoom_level) {
  if (auto it = rt.impl->tabs.find(tab_id); it != rt.impl->tabs.end()) {
    it->second.zoom = zoom_level;
  }
}

void set_audio_muted(ChromiumRuntime& rt, uint64_t tab_id, bool muted) {
  if (auto it = rt.impl->tabs.find(tab_id); it != rt.impl->tabs.end()) {
    it->second.muted = muted;
  }
}

bool print_to_pdf(ChromiumRuntime& rt, uint64_t tab_id, rust::Str output_path) {
  return rt.impl->tabs.find(tab_id) != rt.impl->tabs.end() && !output_path.empty();
}

void open_devtools(ChromiumRuntime&, uint64_t) {}
void execute_js_internal(ChromiumRuntime&, uint64_t, rust::Str) {}

#endif

}  // namespace kestrel::bridge

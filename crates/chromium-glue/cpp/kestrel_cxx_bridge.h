#pragma once

#include <cstdint>
#include <memory>
#include "rust/cxx.h"

namespace kestrel::bridge {

struct ChromiumRuntime {
  struct Impl;
  Impl* impl = nullptr;
  ChromiumRuntime() = default;
  ~ChromiumRuntime();
};
struct InternalResourceResult;
struct UrlFilterResult;

std::unique_ptr<ChromiumRuntime> init_chromium(
    rust::Slice<const rust::Str> argv,
    rust::Str cache_dir,
    rust::Str log_file,
    int32_t log_level,
    bool enable_sandbox,
    bool enable_site_isolation,
    bool enable_extensions);

int32_t run_message_loop(ChromiumRuntime& rt);
void quit_message_loop(ChromiumRuntime& rt);
void post_ui_task(ChromiumRuntime& rt, uint64_t task_id);

bool register_profile(ChromiumRuntime& rt,
                      rust::Str profile_id,
                      bool incognito,
                      rust::Str storage_path);

bool create_window(ChromiumRuntime& rt,
                   uint64_t window_id,
                   rust::Str profile_id);
void close_window(ChromiumRuntime& rt, uint64_t window_id);
void minimize_window(ChromiumRuntime& rt, uint64_t window_id);
void toggle_maximize_window(ChromiumRuntime& rt, uint64_t window_id);
void start_window_drag(ChromiumRuntime& rt, uint64_t window_id);
void show_tabstrip_context_menu(ChromiumRuntime& rt, uint64_t window_id);
void show_profile_menu(ChromiumRuntime& rt,
                       uint64_t window_id,
                       int32_t x,
                       int32_t y,
                       rust::Str profiles_json);
void show_site_info(ChromiumRuntime& rt,
                    uint64_t window_id,
                    int32_t x,
                    int32_t y,
                    rust::Str url,
                    rust::Str blocker_level,
                    uint64_t blocked_count,
                    bool dark,
                    rust::Str permissions_json);
void close_popover(ChromiumRuntime& rt, uint64_t window_id);
void resize_popover(ChromiumRuntime& rt,
                    uint64_t window_id,
                    int32_t width,
                    int32_t height);
void resolve_permission_prompt(ChromiumRuntime& rt,
                               uint64_t window_id,
                               uint64_t request_id,
                               int32_t decision);
void resize_permission_prompt(ChromiumRuntime& rt,
                              uint64_t window_id,
                              int32_t width,
                              int32_t height);
void close_password_prompt(ChromiumRuntime& rt, uint64_t window_id);
void resize_password_prompt(ChromiumRuntime& rt,
                            uint64_t window_id,
                            int32_t width,
                            int32_t height);
void show_certificate_viewer(ChromiumRuntime& rt,
                             uint64_t window_id,
                             bool dark);
void close_certificate_viewer(ChromiumRuntime& rt, uint64_t window_id);
void resize_certificate_viewer(ChromiumRuntime& rt,
                                uint64_t window_id,
                                int32_t width,
                                int32_t height);
void export_cert_pem(ChromiumRuntime& rt,
                     uint64_t window_id,
                     int32_t cert_index);
void update_chrome_state(ChromiumRuntime& rt,
                         uint64_t window_id,
                         rust::Str state_json);
void set_dark_mode(ChromiumRuntime& rt, bool dark);

bool create_tab(ChromiumRuntime& rt,
                uint64_t tab_id,
                rust::Str profile_id,
                uint64_t window_id,
                rust::Str url);
void close_tab(ChromiumRuntime& rt, uint64_t tab_id);
void activate_tab(ChromiumRuntime& rt, uint64_t window_id, uint64_t tab_id);
void navigate(ChromiumRuntime& rt, uint64_t tab_id, rust::Str url);
void go_back(ChromiumRuntime& rt, uint64_t tab_id);
void go_forward(ChromiumRuntime& rt, uint64_t tab_id);
void reload(ChromiumRuntime& rt, uint64_t tab_id, bool hard);
void stop_load(ChromiumRuntime& rt, uint64_t tab_id);
void find_in_page(ChromiumRuntime& rt,
                  uint64_t tab_id,
                  rust::Str query,
                  bool forward,
                  bool match_case,
                  bool find_next);
void stop_finding(ChromiumRuntime& rt, uint64_t tab_id, bool clear_selection);
void set_zoom(ChromiumRuntime& rt, uint64_t tab_id, double zoom_level);
void set_audio_muted(ChromiumRuntime& rt, uint64_t tab_id, bool muted);
bool print_to_pdf(ChromiumRuntime& rt,
                  uint64_t tab_id,
                  rust::Str output_path);
void open_devtools(ChromiumRuntime& rt, uint64_t tab_id);
void execute_js_internal(ChromiumRuntime& rt,
                         uint64_t tab_id,
                         rust::Str script);

}  // namespace kestrel::bridge

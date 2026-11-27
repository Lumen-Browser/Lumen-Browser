// Copyright 2026 Kestrel Browser Authors.
// Stable C ABI boundary between Chromium's C++ embedder (`libkestrel_chromium`,
// compiled with Chromium's libc++) and Rust's `chromium-glue` `cxx::bridge`.

#ifndef KESTREL_EMBEDDER_KESTREL_CHROMIUM_API_H_
#define KESTREL_EMBEDDER_KESTREL_CHROMIUM_API_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if defined(KESTREL_CHROMIUM_IMPLEMENTATION)
#if defined(_WIN32)
#define KESTREL_API __declspec(dllexport)
#else
#define KESTREL_API __attribute__((visibility("default")))
#endif
#else
#if defined(_WIN32)
#define KESTREL_API __declspec(dllimport)
#else
#define KESTREL_API
#endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct KestrelEmbedderOpaque KestrelEmbedderOpaque;

// Callbacks invoked by Chromium C++ embedder into Rust (`chromium-glue`).
typedef struct KestrelEmbedderCallbacks {
  void* user_data;

  // Phase B: Lifecycle & Tab/Navigation events -> kestrel_core::Event
  void (*on_title_updated)(void* user_data, uint64_t tab_id, const char* title);
  void (*on_url_committed)(void* user_data,
                           uint64_t tab_id,
                           const char* url,
                           bool can_go_back,
                           bool can_go_forward);
  void (*on_loading_changed)(void* user_data,
                             uint64_t tab_id,
                             bool is_loading,
                             double progress,
                             int32_t error_code,
                             const char* error_text);
  void (*on_render_process_gone)(void* user_data,
                                 uint64_t tab_id,
                                 int32_t status_code);
  void (*on_download_started)(void* user_data,
                              uint32_t download_id,
                              const char* url,
                              const char* suggested_filename,
                              const char* mime_type,
                              int64_t total_bytes);
  void (*on_fullscreen_changed)(void* user_data,
                                uint64_t tab_id,
                                bool fullscreen);
  void (*on_popup_blocked)(void* user_data,
                           uint64_t source_tab_id,
                           const char* target_url);

  // Phase B/C: Internal kestrel:// asset serving & IPC -> ShellAction
  bool (*on_internal_resource_request)(void* user_data,
                                       const char* url,
                                       uint16_t* out_status,
                                       char** out_mime,
                                       char** out_csp,
                                       uint8_t** out_body,
                                       size_t* out_body_len);
  void (*on_free_buffer)(void* user_data, void* ptr);
  void (*on_shell_ipc)(void* user_data,
                       uint64_t window_id,
                       uint64_t tab_id,
                       const char* origin,
                       const char* payload_json);

  // Phase D: Security, Privacy & Extensions hooks into Rust policy crates
  // Returns: 0 = Allow, 1 = Block, 2 = Ask
  int32_t (*on_evaluate_permission)(void* user_data,
                                    uint64_t tab_id,
                                    const char* origin,
                                    const char* permission_key,
                                    bool is_incognito);
  // Returns: 0 = BypassedByUser, 1 = BlockBypassable, 2 = BlockNonBypassable
  int32_t (*on_evaluate_certificate_error)(void* user_data,
                                           uint64_t tab_id,
                                           const char* host,
                                           const char* cert_fingerprint_sha256,
                                           bool is_hsts);
  // Returns true if request should be blocked (e.g., adblock), false otherwise.
  // If `*out_redirect_url != nullptr`, caller frees with `on_free_buffer` and redirects.
  bool (*on_evaluate_url_request)(void* user_data,
                                  const char* url,
                                  const char* first_party_url,
                                  const char* resource_type,
                                  bool is_incognito,
                                  char** out_redirect_url,
                                  bool* out_add_gpc_header);

  // Saved logins & passwords
  // Returns true if a saved login exists for `origin`; `*out_login_json`
  // is `{"username":"...","password":"..."}` freed via `on_free_buffer`.
  bool (*on_query_saved_login)(void* user_data,
                               const char* origin,
                               bool is_incognito,
                               char** out_login_json);
  bool (*on_is_login_blocklisted)(void* user_data, const char* origin);
} KestrelEmbedderCallbacks;

typedef struct KestrelChromiumConfig {
  const char* cache_dir;
  const char* log_file;
  int32_t log_level;
  bool enable_sandbox;
  bool enable_site_isolation;
  bool enable_extensions;
  int argc;
  const char* const* argv;
} KestrelChromiumConfig;

// Lifecycle
KESTREL_API KestrelEmbedderOpaque* kestrel_chromium_create(
    const KestrelChromiumConfig* config,
    const KestrelEmbedderCallbacks* callbacks);
KESTREL_API void kestrel_chromium_destroy(KestrelEmbedderOpaque* handle);
KESTREL_API int32_t kestrel_chromium_run_message_loop(
    KestrelEmbedderOpaque* handle,
    void (*on_ready)(void* user_data),
    void* ready_user_data);
KESTREL_API void kestrel_chromium_quit_message_loop(KestrelEmbedderOpaque* handle);
KESTREL_API void kestrel_chromium_post_ui_task(KestrelEmbedderOpaque* handle,
                                               void (*task_fn)(void* user_data),
                                               void* user_data);

// Profiles (BrowserContext)
KESTREL_API bool kestrel_chromium_register_profile(KestrelEmbedderOpaque* handle,
                                                   const char* profile_id,
                                                   bool incognito,
                                                   const char* storage_path);

// Windows & Native Shell (Phase C)
KESTREL_API bool kestrel_chromium_create_window(KestrelEmbedderOpaque* handle,
                                                uint64_t window_id,
                                                const char* profile_id);
KESTREL_API void kestrel_chromium_close_window(KestrelEmbedderOpaque* handle,
                                               uint64_t window_id);
KESTREL_API void kestrel_chromium_minimize_window(KestrelEmbedderOpaque* handle,
                                                  uint64_t window_id);
KESTREL_API void kestrel_chromium_toggle_maximize_window(
    KestrelEmbedderOpaque* handle,
    uint64_t window_id);
KESTREL_API void kestrel_chromium_start_window_drag(
    KestrelEmbedderOpaque* handle,
    uint64_t window_id);
KESTREL_API void kestrel_chromium_show_tabstrip_context_menu(
    KestrelEmbedderOpaque* handle,
    uint64_t window_id);
KESTREL_API void kestrel_chromium_show_profile_menu(
    KestrelEmbedderOpaque* handle,
    uint64_t window_id,
    int32_t x,
    int32_t y,
    const char* profiles_json);
KESTREL_API void kestrel_chromium_show_site_info(
    KestrelEmbedderOpaque* handle,
    uint64_t window_id,
    int32_t x,
    int32_t y,
    const char* url,
    const char* blocker_level,
    uint64_t blocked_count,
    bool dark,
    const char* permissions_json);
KESTREL_API void kestrel_chromium_close_popover(KestrelEmbedderOpaque* handle,
                                                uint64_t window_id);
KESTREL_API void kestrel_chromium_resize_popover(KestrelEmbedderOpaque* handle,
                                                 uint64_t window_id,
                                                 int32_t width,
                                                 int32_t height);
KESTREL_API void kestrel_chromium_resolve_permission_prompt(
    KestrelEmbedderOpaque* handle,
    uint64_t window_id,
    uint64_t request_id,
    int32_t decision);
KESTREL_API void kestrel_chromium_resize_permission_prompt(
    KestrelEmbedderOpaque* handle,
    uint64_t window_id,
    int32_t width,
    int32_t height);
KESTREL_API void kestrel_chromium_close_password_prompt(
    KestrelEmbedderOpaque* handle,
    uint64_t window_id);
KESTREL_API void kestrel_chromium_resize_password_prompt(
    KestrelEmbedderOpaque* handle,
    uint64_t window_id,
    int32_t width,
    int32_t height);
KESTREL_API void kestrel_chromium_show_certificate_viewer(
    KestrelEmbedderOpaque* handle,
    uint64_t window_id,
    bool dark);
KESTREL_API void kestrel_chromium_close_certificate_viewer(
    KestrelEmbedderOpaque* handle,
    uint64_t window_id);
KESTREL_API void kestrel_chromium_resize_certificate_viewer(
    KestrelEmbedderOpaque* handle,
    uint64_t window_id,
    int32_t width,
    int32_t height);
KESTREL_API void kestrel_chromium_export_cert_pem(KestrelEmbedderOpaque* handle,
                                                  uint64_t window_id,
                                                  int32_t cert_index);
KESTREL_API void kestrel_chromium_update_chrome_state(
    KestrelEmbedderOpaque* handle,
    uint64_t window_id,
    const char* state_json);
KESTREL_API void kestrel_chromium_set_dark_mode(KestrelEmbedderOpaque* handle,
                                                bool dark);

// Tabs & Navigation (Phase B & C)
KESTREL_API bool kestrel_chromium_create_tab(KestrelEmbedderOpaque* handle,
                                             uint64_t tab_id,
                                             const char* profile_id,
                                             uint64_t window_id,
                                             const char* url);
KESTREL_API void kestrel_chromium_close_tab(KestrelEmbedderOpaque* handle,
                                            uint64_t tab_id);
KESTREL_API void kestrel_chromium_activate_tab(KestrelEmbedderOpaque* handle,
                                               uint64_t window_id,
                                               uint64_t tab_id);
KESTREL_API void kestrel_chromium_navigate(KestrelEmbedderOpaque* handle,
                                           uint64_t tab_id,
                                           const char* url);
KESTREL_API void kestrel_chromium_go_back(KestrelEmbedderOpaque* handle,
                                          uint64_t tab_id);
KESTREL_API void kestrel_chromium_go_forward(KestrelEmbedderOpaque* handle,
                                             uint64_t tab_id);
KESTREL_API void kestrel_chromium_reload(KestrelEmbedderOpaque* handle,
                                         uint64_t tab_id,
                                         bool hard);
KESTREL_API void kestrel_chromium_stop_load(KestrelEmbedderOpaque* handle,
                                            uint64_t tab_id);
KESTREL_API void kestrel_chromium_find_in_page(KestrelEmbedderOpaque* handle,
                                               uint64_t tab_id,
                                               const char* query,
                                               bool forward,
                                               bool match_case,
                                               bool find_next);
KESTREL_API void kestrel_chromium_stop_finding(KestrelEmbedderOpaque* handle,
                                               uint64_t tab_id,
                                               bool clear_selection);
KESTREL_API void kestrel_chromium_set_zoom(KestrelEmbedderOpaque* handle,
                                           uint64_t tab_id,
                                           double zoom_level);
KESTREL_API void kestrel_chromium_set_audio_muted(KestrelEmbedderOpaque* handle,
                                                  uint64_t tab_id,
                                                  bool muted);
KESTREL_API bool kestrel_chromium_print_to_pdf(KestrelEmbedderOpaque* handle,
                                               uint64_t tab_id,
                                               const char* output_path);
KESTREL_API void kestrel_chromium_open_devtools(KestrelEmbedderOpaque* handle,
                                                uint64_t tab_id);
KESTREL_API void kestrel_chromium_execute_js_internal(
    KestrelEmbedderOpaque* handle,
    uint64_t tab_id,
    const char* script);

#ifdef __cplusplus
}
#endif

#endif  // KESTREL_EMBEDDER_KESTREL_CHROMIUM_API_H_

//! `cxx::bridge` FFI boundary between `chromium-glue` (Rust) and `kestrel_embedder` (C++).

use crate::engine::{
    handle_cxx_download_started, handle_cxx_eval_cert, handle_cxx_eval_permission,
    handle_cxx_eval_url, handle_cxx_fullscreen_changed, handle_cxx_internal_resource,
    handle_cxx_is_login_blocklisted, handle_cxx_loading_changed, handle_cxx_popup_blocked,
    handle_cxx_query_saved_login, handle_cxx_render_process_gone, handle_cxx_runtime_ready,
    handle_cxx_shell_ipc, handle_cxx_title_updated, handle_cxx_ui_task, handle_cxx_url_committed,
};

#[cxx::bridge(namespace = "kestrel::bridge")]
pub(crate) mod ffi {
    /// Result of serving a `kestrel://` internal resource back to Chromium `URLDataSource`.
    struct InternalResourceResult {
        handled: bool,
        status: u16,
        mime_type: String,
        csp: String,
        body: Vec<u8>,
    }

    /// Result of evaluating a URL request through `kestrel-privacy`.
    struct UrlFilterResult {
        block: bool,
        has_redirect: bool,
        redirect_url: String,
        add_gpc_header: bool,
    }

    unsafe extern "C++" {
        include!("chromium-glue/cpp/kestrel_cxx_bridge.h");

        type ChromiumRuntime;

        fn init_chromium(
            argv: &[&str],
            cache_dir: &str,
            log_file: &str,
            log_level: i32,
            enable_sandbox: bool,
            enable_site_isolation: bool,
            enable_extensions: bool,
        ) -> UniquePtr<ChromiumRuntime>;

        fn run_message_loop(rt: Pin<&mut ChromiumRuntime>) -> i32;
        fn quit_message_loop(rt: Pin<&mut ChromiumRuntime>);
        fn post_ui_task(rt: Pin<&mut ChromiumRuntime>, task_id: u64);

        fn register_profile(
            rt: Pin<&mut ChromiumRuntime>,
            profile_id: &str,
            incognito: bool,
            storage_path: &str,
        ) -> bool;

        fn create_window(rt: Pin<&mut ChromiumRuntime>, window_id: u64, profile_id: &str) -> bool;
        fn close_window(rt: Pin<&mut ChromiumRuntime>, window_id: u64);
        fn minimize_window(rt: Pin<&mut ChromiumRuntime>, window_id: u64);
        fn toggle_maximize_window(rt: Pin<&mut ChromiumRuntime>, window_id: u64);
        fn start_window_drag(rt: Pin<&mut ChromiumRuntime>, window_id: u64);
        fn show_tabstrip_context_menu(rt: Pin<&mut ChromiumRuntime>, window_id: u64);
        fn show_profile_menu(
            rt: Pin<&mut ChromiumRuntime>,
            window_id: u64,
            x: i32,
            y: i32,
            profiles_json: &str,
        );
        #[allow(clippy::too_many_arguments)]
        fn show_site_info(
            rt: Pin<&mut ChromiumRuntime>,
            window_id: u64,
            x: i32,
            y: i32,
            url: &str,
            blocker_level: &str,
            blocked_count: u64,
            dark: bool,
            permissions_json: &str,
        );
        fn close_popover(rt: Pin<&mut ChromiumRuntime>, window_id: u64);
        fn resize_popover(rt: Pin<&mut ChromiumRuntime>, window_id: u64, width: i32, height: i32);
        fn resolve_permission_prompt(
            rt: Pin<&mut ChromiumRuntime>,
            window_id: u64,
            request_id: u64,
            decision: i32,
        );
        fn resize_permission_prompt(
            rt: Pin<&mut ChromiumRuntime>,
            window_id: u64,
            width: i32,
            height: i32,
        );
        fn close_password_prompt(rt: Pin<&mut ChromiumRuntime>, window_id: u64);
        fn resize_password_prompt(
            rt: Pin<&mut ChromiumRuntime>,
            window_id: u64,
            width: i32,
            height: i32,
        );
        fn show_certificate_viewer(rt: Pin<&mut ChromiumRuntime>, window_id: u64, dark: bool);
        fn close_certificate_viewer(rt: Pin<&mut ChromiumRuntime>, window_id: u64);
        fn resize_certificate_viewer(
            rt: Pin<&mut ChromiumRuntime>,
            window_id: u64,
            width: i32,
            height: i32,
        );
        fn export_cert_pem(rt: Pin<&mut ChromiumRuntime>, window_id: u64, cert_index: i32);
        fn update_chrome_state(rt: Pin<&mut ChromiumRuntime>, window_id: u64, state_json: &str);
        fn set_dark_mode(rt: Pin<&mut ChromiumRuntime>, dark: bool);

        fn create_tab(
            rt: Pin<&mut ChromiumRuntime>,
            tab_id: u64,
            profile_id: &str,
            window_id: u64,
            url: &str,
        ) -> bool;
        fn close_tab(rt: Pin<&mut ChromiumRuntime>, tab_id: u64);
        fn activate_tab(rt: Pin<&mut ChromiumRuntime>, window_id: u64, tab_id: u64);
        fn navigate(rt: Pin<&mut ChromiumRuntime>, tab_id: u64, url: &str);
        fn go_back(rt: Pin<&mut ChromiumRuntime>, tab_id: u64);
        fn go_forward(rt: Pin<&mut ChromiumRuntime>, tab_id: u64);
        fn reload(rt: Pin<&mut ChromiumRuntime>, tab_id: u64, hard: bool);
        fn stop_load(rt: Pin<&mut ChromiumRuntime>, tab_id: u64);
        fn find_in_page(
            rt: Pin<&mut ChromiumRuntime>,
            tab_id: u64,
            query: &str,
            forward: bool,
            match_case: bool,
            find_next: bool,
        );
        fn stop_finding(rt: Pin<&mut ChromiumRuntime>, tab_id: u64, clear_selection: bool);
        fn set_zoom(rt: Pin<&mut ChromiumRuntime>, tab_id: u64, zoom_level: f64);
        fn set_audio_muted(rt: Pin<&mut ChromiumRuntime>, tab_id: u64, muted: bool);
        fn print_to_pdf(rt: Pin<&mut ChromiumRuntime>, tab_id: u64, output_path: &str) -> bool;
        fn open_devtools(rt: Pin<&mut ChromiumRuntime>, tab_id: u64);
        fn execute_js_internal(rt: Pin<&mut ChromiumRuntime>, tab_id: u64, script: &str);
    }

    extern "Rust" {
        fn on_runtime_ready();
        fn on_ui_task(task_id: u64);
        fn on_title_updated(tab_id: u64, title: &str);
        fn on_url_committed(tab_id: u64, url: &str, can_go_back: bool, can_go_forward: bool);
        fn on_loading_changed(
            tab_id: u64,
            is_loading: bool,
            progress: f64,
            error_code: i32,
            error_text: &str,
        );
        fn on_render_process_gone(tab_id: u64, status_code: i32);
        fn on_download_started(
            download_id: u64,
            url: &str,
            suggested_filename: &str,
            mime_type: &str,
            total_bytes: i64,
        );
        fn on_fullscreen_changed(tab_id: u64, fullscreen: bool);
        fn on_popup_blocked(source_tab_id: u64, target_url: &str);

        fn on_internal_resource_request(url: &str) -> InternalResourceResult;
        fn on_shell_ipc(window_id: u64, tab_id: u64, origin: &str, payload_json: &str);

        fn on_evaluate_permission(
            tab_id: u64,
            origin: &str,
            permission_key: &str,
            is_incognito: bool,
        ) -> i32;
        fn on_evaluate_certificate_error(
            tab_id: u64,
            host: &str,
            cert_fingerprint_sha256: &str,
            is_hsts: bool,
        ) -> i32;
        fn on_evaluate_url_request(
            url: &str,
            first_party_url: &str,
            resource_type: &str,
            is_incognito: bool,
        ) -> UrlFilterResult;
        fn on_query_saved_login(origin: &str, is_incognito: bool) -> String;
        fn on_is_login_blocklisted(origin: &str) -> bool;
    }
}

fn on_runtime_ready() {
    handle_cxx_runtime_ready();
}

fn on_ui_task(task_id: u64) {
    handle_cxx_ui_task(task_id);
}

fn on_title_updated(tab_id: u64, title: &str) {
    handle_cxx_title_updated(tab_id, title);
}

fn on_url_committed(tab_id: u64, url: &str, can_go_back: bool, can_go_forward: bool) {
    handle_cxx_url_committed(tab_id, url, can_go_back, can_go_forward);
}

fn on_loading_changed(
    tab_id: u64,
    is_loading: bool,
    progress: f64,
    error_code: i32,
    error_text: &str,
) {
    handle_cxx_loading_changed(tab_id, is_loading, progress, error_code, error_text);
}

fn on_render_process_gone(tab_id: u64, status_code: i32) {
    handle_cxx_render_process_gone(tab_id, status_code);
}

fn on_download_started(
    download_id: u64,
    url: &str,
    suggested_filename: &str,
    mime_type: &str,
    total_bytes: i64,
) {
    handle_cxx_download_started(
        download_id as u32,
        url,
        suggested_filename,
        mime_type,
        total_bytes,
    );
}

fn on_fullscreen_changed(tab_id: u64, fullscreen: bool) {
    handle_cxx_fullscreen_changed(tab_id, fullscreen);
}

fn on_popup_blocked(source_tab_id: u64, target_url: &str) {
    handle_cxx_popup_blocked(source_tab_id, target_url);
}

fn on_internal_resource_request(url: &str) -> ffi::InternalResourceResult {
    handle_cxx_internal_resource(url)
}

fn on_shell_ipc(window_id: u64, tab_id: u64, origin: &str, payload_json: &str) {
    handle_cxx_shell_ipc(window_id, tab_id, origin, payload_json);
}

fn on_evaluate_permission(
    tab_id: u64,
    origin: &str,
    permission_key: &str,
    is_incognito: bool,
) -> i32 {
    handle_cxx_eval_permission(tab_id, origin, permission_key, is_incognito)
}

fn on_evaluate_certificate_error(
    tab_id: u64,
    host: &str,
    cert_fingerprint_sha256: &str,
    is_hsts: bool,
) -> i32 {
    handle_cxx_eval_cert(tab_id, host, cert_fingerprint_sha256, is_hsts)
}

fn on_evaluate_url_request(
    url: &str,
    first_party_url: &str,
    resource_type: &str,
    is_incognito: bool,
) -> ffi::UrlFilterResult {
    handle_cxx_eval_url(url, first_party_url, resource_type, is_incognito)
}

fn on_query_saved_login(origin: &str, is_incognito: bool) -> String {
    handle_cxx_query_saved_login(origin, is_incognito)
}

fn on_is_login_blocklisted(origin: &str) -> bool {
    handle_cxx_is_login_blocklisted(origin)
}

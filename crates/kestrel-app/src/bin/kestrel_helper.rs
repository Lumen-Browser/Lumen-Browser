//! Kestrel Browser macOS subprocess helper executable.
#![forbid(unsafe_code)]

fn main() {
    #[cfg(target_os = "macos")]
    {
        let code = cef_glue::run_helper_process();
        std::process::exit(code);
    }
}

//! `cxx::bridge` FFI crate exposing `kestrel-privacy` (adblock-rust, HTTPS-Only,
//! tracking-parameter stripping, and `Sec-GPC: 1`) to Chromium's `chrome/` layer.
#![warn(missing_docs)]

use kestrel_privacy::{BlockerLevel, PrivacyConfig, PrivacyPipeline};
use std::sync::{Mutex, OnceLock};

#[cxx::bridge(namespace = "kestrel::privacy_ffi")]
mod ffi {
    /// Outcome of evaluating a network request through Kestrel's privacy pipeline.
    struct PrivacyDecision {
        block: bool,
        has_redirect: bool,
        redirect_url: String,
        add_gpc_header: bool,
    }

    extern "Rust" {
        fn evaluate_url_request(
            url: &str,
            first_party_url: &str,
            resource_type: &str,
            is_incognito: bool,
        ) -> PrivacyDecision;
        fn set_privacy_config(
            blocker_level: i32,
            https_only: bool,
            strip_tracking_params: bool,
            send_gpc: bool,
        );
        fn blocked_count() -> u64;
    }
}

struct PrivacyState {
    pipeline: PrivacyPipeline,
    blocked: u64,
}

static STATE: OnceLock<Mutex<PrivacyState>> = OnceLock::new();

fn state() -> &'static Mutex<PrivacyState> {
    STATE.get_or_init(|| {
        Mutex::new(PrivacyState {
            pipeline: PrivacyPipeline::default(),
            blocked: 0,
        })
    })
}

fn evaluate_url_request(
    url: &str,
    first_party_url: &str,
    resource_type: &str,
    _is_incognito: bool,
) -> ffi::PrivacyDecision {
    let Ok(mut guard) = state().lock() else {
        return ffi::PrivacyDecision {
            block: false,
            has_redirect: false,
            redirect_url: String::new(),
            add_gpc_header: false,
        };
    };
    let decision = guard
        .pipeline
        .evaluate_request(url, first_party_url, resource_type);
    if decision.block {
        guard.blocked += 1;
    }
    let (has_redirect, redirect_url) = match decision.redirect_url {
        Some(r) => (true, r),
        None => (false, String::new()),
    };
    ffi::PrivacyDecision {
        block: decision.block,
        has_redirect,
        redirect_url,
        add_gpc_header: decision.add_gpc_header,
    }
}

fn set_privacy_config(
    blocker_level: i32,
    https_only: bool,
    strip_tracking_params: bool,
    send_gpc: bool,
) {
    let level = match blocker_level {
        0 => BlockerLevel::Off,
        1 => BlockerLevel::Light,
        3 => BlockerLevel::Aggressive,
        _ => BlockerLevel::Strong,
    };
    if let Ok(mut guard) = state().lock() {
        guard.pipeline.set_config(PrivacyConfig {
            blocker_level: level,
            https_only,
            strip_tracking_params,
            send_gpc,
        });
    }
}

fn blocked_count() -> u64 {
    state().lock().map(|g| g.blocked).unwrap_or(0)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn privacy_ffi_blocks_trackers_upgrades_https_and_strips_params() {
        set_privacy_config(2, true, true, true);
        let blk = evaluate_url_request(
            "https://google-analytics.com/analytics.js",
            "https://example.com/",
            "script",
            false,
        );
        assert!(blk.block);
        assert!(blocked_count() >= 1);

        let upg = evaluate_url_request(
            "http://example.com/page?fbclid=123&q=rust",
            "https://example.com/",
            "main_frame",
            false,
        );
        assert!(!upg.block);
        assert!(upg.has_redirect);
        assert_eq!(upg.redirect_url, "https://example.com/page?q=rust");
        assert!(upg.add_gpc_header);
    }
}

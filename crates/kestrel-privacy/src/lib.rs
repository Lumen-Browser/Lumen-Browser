//! Privacy engine for Kestrel Browser: `adblock` filter engine, HTTPS-Only upgrades,
//! tracking parameter stripping, and Global Privacy Control (`Sec-GPC: 1`).
#![forbid(unsafe_code)]
#![warn(missing_docs)]

use adblock::lists::ParseOptions;
use adblock::request::Request as AdblockRequest;
use adblock::{Engine as AdblockEngine, FilterSet};
use serde::{Deserialize, Serialize};
use url::Url;

/// Strength level for the built-in ad and tracker blocker.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum BlockerLevel {
    /// Blocking disabled.
    Off,
    /// Only block known malware/high-impact ad networks.
    Light,
    /// Balanced ad and tracker blocking (default).
    #[default]
    Strong,
    /// Aggressive blocking including strict third-party trackers.
    Aggressive,
}

/// Configuration for [`PrivacyPipeline`].
#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct PrivacyConfig {
    /// Ad/tracker blocker level.
    pub blocker_level: BlockerLevel,
    /// Upgrade plain `http://` navigations to `https://` when eligible.
    pub https_only: bool,
    /// Strip known tracking query parameters (`utm_*`, `fbclid`, `gclid`, etc.).
    pub strip_tracking_params: bool,
    /// Attach `Sec-GPC: 1` header to outgoing requests.
    pub send_gpc: bool,
}

impl Default for PrivacyConfig {
    fn default() -> Self {
        Self {
            blocker_level: BlockerLevel::Strong,
            https_only: true,
            strip_tracking_params: true,
            send_gpc: true,
        }
    }
}

/// Outcome of evaluating an outgoing URL request through [`PrivacyPipeline`].
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RequestPrivacyDecision {
    /// Whether the request must be canceled/blocked (matched filter list).
    pub block: bool,
    /// Optional rewritten URL (e.g., HTTPS-Only upgrade or tracking parameter stripped).
    pub redirect_url: Option<String>,
    /// Whether to attach `Sec-GPC: 1`.
    pub add_gpc_header: bool,
}

/// Default embedded EasyList-compatible ruleset for out-of-the-box tracker/ad blocking.
pub const DEFAULT_FILTER_RULES: &str = "\
||doubleclick.net^\n\
||googlesyndication.com^\n\
||google-analytics.com^\n\
||googletagmanager.com^\n\
||connect.facebook.net^\n\
||ads.twitter.com^\n\
||analytics.tiktok.com^\n\
||adservice.google.com^\n";

const TRACKING_PARAMS: &[&str] = &[
    "fbclid", "gclid", "dclid", "msclkid", "mc_cid", "mc_eid", "yclid", "_hsenc", "_hsmi",
    "igshid", "mkt_tok",
];

/// Stateful privacy request evaluator combining `adblock-rust`, HTTPS-Only,
/// tracking parameter stripping, and GPC headers.
pub struct PrivacyPipeline {
    config: PrivacyConfig,
    engine: AdblockEngine,
}

impl Default for PrivacyPipeline {
    fn default() -> Self {
        Self::with_rules(PrivacyConfig::default(), DEFAULT_FILTER_RULES)
    }
}

impl PrivacyPipeline {
    /// Creates a [`PrivacyPipeline`] initialized with `config` and Adblock Plus filter rules.
    pub fn with_rules(config: PrivacyConfig, filter_rules: &str) -> Self {
        let mut set = FilterSet::new(false);
        set.add_filter_list(filter_rules.to_string(), ParseOptions::default());
        let engine = AdblockEngine::new_with_filter_set(set);
        Self { config, engine }
    }

    /// Updates the active [`PrivacyConfig`].
    pub fn set_config(&mut self, config: PrivacyConfig) {
        self.config = config;
    }

    /// Returns the active [`PrivacyConfig`].
    pub fn config(&self) -> &PrivacyConfig {
        &self.config
    }

    /// Evaluates a request URL against adblock rules, HTTPS-Only upgrade, tracking-param
    /// stripping, and Global Privacy Control.
    pub fn evaluate_request(
        &self,
        raw_url: &str,
        first_party_url: &str,
        resource_type: &str,
    ) -> RequestPrivacyDecision {
        let Ok(parsed) = Url::parse(raw_url) else {
            return RequestPrivacyDecision {
                block: false,
                redirect_url: None,
                add_gpc_header: false,
            };
        };

        if !matches!(parsed.scheme(), "http" | "https") {
            return RequestPrivacyDecision {
                block: false,
                redirect_url: None,
                add_gpc_header: false,
            };
        }

        if self.config.blocker_level != BlockerLevel::Off {
            if let Ok(req) = AdblockRequest::new(raw_url, first_party_url, resource_type, "GET") {
                let res = self.engine.check_network_request(&req);
                if res.should_block() {
                    return RequestPrivacyDecision {
                        block: true,
                        redirect_url: None,
                        add_gpc_header: self.config.send_gpc,
                    };
                }
            }
        }

        let mut working = parsed.clone();
        let mut changed = false;

        if self.config.https_only && should_upgrade_to_https(&working) {
            let _ = working.set_scheme("https");
            changed = true;
        }

        if self.config.strip_tracking_params && strip_tracking_query_params(&mut working) {
            changed = true;
        }

        RequestPrivacyDecision {
            block: false,
            redirect_url: if changed { Some(working.into()) } else { None },
            add_gpc_header: self.config.send_gpc,
        }
    }
}

/// Returns `true` if `url` is plain `http://` on a non-local host eligible for HTTPS-Only upgrade.
pub fn should_upgrade_to_https(url: &Url) -> bool {
    if url.scheme() != "http" {
        return false;
    }
    let Some(host) = url.host_str() else {
        return false;
    };
    !is_local_or_ip_host(host)
}

fn is_local_or_ip_host(host: &str) -> bool {
    let lower = host.to_ascii_lowercase();
    if lower == "localhost" || lower.ends_with(".localhost") || lower.ends_with(".local") {
        return true;
    }
    lower.parse::<std::net::IpAddr>().is_ok()
}

/// Strips known tracking parameters (e.g. `utm_*`, `fbclid`, `gclid`) in-place.
/// Returns `true` if the URL was modified.
pub fn strip_tracking_query_params(url: &mut Url) -> bool {
    let pairs: Vec<(String, String)> = url
        .query_pairs()
        .map(|(k, v)| (k.into_owned(), v.into_owned()))
        .collect();
    if pairs.is_empty() {
        return false;
    }

    let kept: Vec<(String, String)> = pairs
        .iter()
        .filter(|(k, _)| !is_tracking_param(k))
        .cloned()
        .collect();

    if kept.len() == pairs.len() {
        return false;
    }

    if kept.is_empty() {
        url.set_query(None);
    } else {
        let mut ser = url::form_urlencoded::Serializer::new(String::new());
        for (k, v) in kept {
            ser.append_pair(&k, &v);
        }
        let encoded = ser.finish();
        url.set_query(Some(&encoded));
    }
    true
}

fn is_tracking_param(name: &str) -> bool {
    let lower = name.to_ascii_lowercase();
    lower.starts_with("utm_") || TRACKING_PARAMS.contains(&lower.as_str())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn adblock_blocks_known_trackers_and_respects_off_level() {
        let mut pipeline = PrivacyPipeline::default();
        let blocked = pipeline.evaluate_request(
            "https://www.google-analytics.com/analytics.js",
            "https://example.com/",
            "script",
        );
        assert!(blocked.block);
        assert!(blocked.add_gpc_header);

        let allowed = pipeline.evaluate_request(
            "https://example.com/app.js",
            "https://example.com/",
            "script",
        );
        assert!(!allowed.block);
        assert!(allowed.redirect_url.is_none());

        pipeline.set_config(PrivacyConfig {
            blocker_level: BlockerLevel::Off,
            ..Default::default()
        });
        let when_off = pipeline.evaluate_request(
            "https://www.google-analytics.com/analytics.js",
            "https://example.com/",
            "script",
        );
        assert!(!when_off.block);
    }

    #[test]
    fn https_only_upgrades_public_http_but_not_localhost_or_ips() {
        let pipeline = PrivacyPipeline::default();
        let pub_res =
            pipeline.evaluate_request("http://example.com/news", "http://example.com/", "document");
        assert!(!pub_res.block);
        assert_eq!(
            pub_res.redirect_url.as_deref(),
            Some("https://example.com/news")
        );

        let local_res =
            pipeline.evaluate_request("http://localhost:8080/api", "http://localhost:8080/", "xhr");
        assert!(local_res.redirect_url.is_none());

        let ip_res =
            pipeline.evaluate_request("http://127.0.0.1:3000/", "http://127.0.0.1:3000/", "xhr");
        assert!(ip_res.redirect_url.is_none());
    }

    #[test]
    fn strips_tracking_params_while_preserving_functional_params() {
        let pipeline = PrivacyPipeline::default();
        let res = pipeline.evaluate_request(
            "https://example.com/article?id=42&utm_source=x&fbclid=abc123&gclid=xyz",
            "https://example.com/",
            "document",
        );
        assert!(!res.block);
        assert_eq!(
            res.redirect_url.as_deref(),
            Some("https://example.com/article?id=42")
        );

        let clean = pipeline.evaluate_request(
            "https://example.com/article?utm_medium=email",
            "https://example.com/",
            "document",
        );
        assert_eq!(
            clean.redirect_url.as_deref(),
            Some("https://example.com/article")
        );
    }
}

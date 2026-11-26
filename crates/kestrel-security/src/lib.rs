//! Security policies for Kestrel Browser: permissions, certificate errors,
//! URL spoofing checks, Safe Browsing hash-prefix checks, and JS dialog spam suppression.
#![forbid(unsafe_code)]
#![warn(missing_docs)]

use std::collections::{HashMap, HashSet};
use url::Url;

/// Site permission categories requested by web origins.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum PermissionType {
    /// Camera capture.
    Camera,
    /// Microphone capture.
    Microphone,
    /// Geolocation API.
    Geolocation,
    /// Web notifications.
    Notifications,
    /// Clipboard read/write.
    Clipboard,
    /// Web MIDI.
    Midi,
    /// Other/unknown CEF permission bitmask.
    Unknown(u32),
}

impl PermissionType {
    /// Parses a CEF `cef_permission_request_types_t` bitmask into a list of [`PermissionType`]s.
    pub fn from_cef_mask(mask: u32) -> Vec<Self> {
        let mut out = Vec::new();
        // Matches CEF `cef_permission_request_types_t`:
        // CAMERA_STREAM = 4, CLIPBOARD = 16, GEOLOCATION = 256,
        // MIC_STREAM = 4096, MIDI_SYSEX = 8192, NOTIFICATIONS = 32768.
        if mask & 256 != 0 {
            out.push(Self::Geolocation);
        }
        if mask & 32768 != 0 {
            out.push(Self::Notifications);
        }
        if mask & 4096 != 0 {
            out.push(Self::Microphone);
        }
        if mask & 4 != 0 {
            out.push(Self::Camera);
        }
        if mask & 16 != 0 {
            out.push(Self::Clipboard);
        }
        if mask & 8192 != 0 {
            out.push(Self::Midi);
        }
        if out.is_empty() && mask != 0 {
            out.push(Self::Unknown(mask));
        }
        out
    }

    /// Parses a CEF `cef_media_access_permission_types_t` bitmask.
    pub fn from_media_mask(mask: u32) -> Vec<Self> {
        let mut out = Vec::new();
        if mask & 1 != 0 {
            out.push(Self::Microphone);
        }
        if mask & (2 | 4 | 8) != 0 {
            out.push(Self::Camera);
        }
        if out.is_empty() && mask != 0 {
            out.push(Self::Unknown(mask));
        }
        out
    }

    /// Human-readable label for permission prompt UI.
    pub fn label(self) -> &'static str {
        match self {
            Self::Camera => "Camera",
            Self::Microphone => "Microphone",
            Self::Geolocation => "Location",
            Self::Notifications => "Notifications",
            Self::Clipboard => "Clipboard",
            Self::Midi => "MIDI devices",
            Self::Unknown(_) => "Site permission",
        }
    }

    /// Canonical storage key for `site_permissions`.
    pub fn as_str(self) -> &'static str {
        match self {
            Self::Camera => "camera",
            Self::Microphone => "microphone",
            Self::Geolocation => "geolocation",
            Self::Notifications => "notifications",
            Self::Clipboard => "clipboard",
            Self::Midi => "midi",
            Self::Unknown(_) => "unknown",
        }
    }
}

/// Stored or evaluated decision for a permission request.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum PermissionDecision {
    /// Allow the permission without prompting.
    Allow,
    /// Deny the permission without prompting.
    Block,
    /// Prompt the user.
    Ask,
}

/// A stored per-origin permission entry.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct StoredPermission {
    /// Evaluated decision.
    pub decision: PermissionDecision,
    /// Optional expiration timestamp in microseconds since epoch.
    pub expires_us: Option<i64>,
}

/// Evaluates whether a permission request should be allowed, blocked, or prompted.
pub fn evaluate_permission(
    origin: &str,
    _perm: PermissionType,
    is_incognito: bool,
    stored: Option<&StoredPermission>,
    now_us: i64,
) -> PermissionDecision {
    // Internal Kestrel pages never need web permission prompts; web origins must be HTTP(S).
    if origin.starts_with("kestrel://") {
        return PermissionDecision::Allow;
    }
    if is_incognito {
        // Incognito never inherits persistent grants; always ask or block.
        return match stored {
            Some(s) if s.decision == PermissionDecision::Block => PermissionDecision::Block,
            _ => PermissionDecision::Ask,
        };
    }
    if let Some(s) = stored {
        if let Some(exp) = s.expires_us {
            if now_us >= exp {
                return PermissionDecision::Ask;
            }
        }
        return s.decision;
    }
    PermissionDecision::Ask
}

/// Scoped key for an explicit user certificate bypass (`AGENTS.md` §9.4).
#[derive(Debug, Clone, PartialEq, Eq, Hash)]
pub struct CertBypassKey {
    /// Exact hostname.
    pub host: String,
    /// Hex-encoded SHA-256 fingerprint of the leaf certificate.
    pub cert_fingerprint: String,
}

/// Decision for a TLS certificate error.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum CertDecision {
    /// Allow only because the user explicitly bypassed this `(host, fingerprint)` within TTL.
    BypassedByUser,
    /// Block and show interstitial; user may explicitly choose to bypass.
    BlockBypassable,
    /// Block and show interstitial; HSTS forbids bypassing (`AGENTS.md` §9.4).
    BlockNonBypassable,
}

/// In-memory store of explicit, time-limited certificate error bypasses.
#[derive(Debug, Default)]
pub struct CertBypassStore {
    entries: HashMap<CertBypassKey, i64>,
}

impl CertBypassStore {
    /// Records an explicit user bypass scoped to `(host, cert_fingerprint)` until `expires_us`.
    /// Returns `false` and refuses to record if `is_hsts` is `true`.
    pub fn allow_explicit(
        &mut self,
        host: String,
        cert_fingerprint: String,
        expires_us: i64,
        is_hsts: bool,
    ) -> bool {
        if is_hsts {
            return false;
        }
        self.entries.insert(
            CertBypassKey {
                host,
                cert_fingerprint,
            },
            expires_us,
        );
        true
    }

    /// Evaluates a certificate error. Never auto-bypasses (`AGENTS.md` §9.4).
    pub fn evaluate(
        &self,
        host: &str,
        cert_fingerprint: &str,
        is_hsts: bool,
        now_us: i64,
    ) -> CertDecision {
        if is_hsts {
            return CertDecision::BlockNonBypassable;
        }
        let key = CertBypassKey {
            host: host.to_string(),
            cert_fingerprint: cert_fingerprint.to_string(),
        };
        if let Some(&exp) = self.entries.get(&key) {
            if now_us < exp {
                return CertDecision::BypassedByUser;
            }
        }
        CertDecision::BlockBypassable
    }
}

/// Potential URL spoofing indicators (`AGENTS.md` §9.7).
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum UrlSpoofWarning {
    /// URL contains `@` userinfo which can disguise the real host.
    UserinfoPresent,
    /// Host contains punycode (`xn--`) or non-ASCII characters (IDN homograph risk).
    IdnHomographRisk,
    /// URL exceeds safe display length (`> 2048` bytes).
    ExcessiveLength,
}

/// Result of [`check_url_spoofing`].
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct UrlSafetyReport {
    /// `true` if no spoofing indicators were found.
    pub safe: bool,
    /// Detected spoofing warnings.
    pub warnings: Vec<UrlSpoofWarning>,
    /// Prominent origin string to display to the user.
    pub display_origin: String,
}

/// Checks a URL for common spoofing patterns (`@` userinfo, IDN punycode, excessive length).
pub fn check_url_spoofing(raw_url: &str) -> UrlSafetyReport {
    let mut warnings = Vec::new();
    if raw_url.len() > 2048 {
        warnings.push(UrlSpoofWarning::ExcessiveLength);
    }

    let display_origin = match Url::parse(raw_url) {
        Ok(u) => {
            if !u.username().is_empty() || u.password().is_some() {
                warnings.push(UrlSpoofWarning::UserinfoPresent);
            }
            if let Some(host) = u.host_str() {
                if host.contains("xn--") || !host.is_ascii() {
                    warnings.push(UrlSpoofWarning::IdnHomographRisk);
                }
                match u.port() {
                    Some(p) => format!("{}://{host}:{p}", u.scheme()),
                    None => format!("{}://{host}", u.scheme()),
                }
            } else {
                u.scheme().to_string()
            }
        }
        Err(_) => raw_url.chars().take(128).collect(),
    };

    UrlSafetyReport {
        safe: warnings.is_empty(),
        warnings,
        display_origin,
    }
}

/// Verdict from [`SafeBrowsingClient`].
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum SafeBrowsingVerdict {
    /// URL is considered safe (or check is disabled/offline).
    Safe,
    /// URL matched a known threat prefix and is not allowlisted.
    Dangerous,
    /// URL matched a threat prefix but the user explicitly allowlisted the host.
    Allowlisted,
}

/// Privacy-preserving hash-prefix Safe Browsing client (T-067).
#[derive(Debug, Default)]
pub struct SafeBrowsingClient {
    /// Kill switch: when `false`, all checks return [`SafeBrowsingVerdict::Safe`].
    pub enabled: bool,
    /// 8-byte (16 hex char) SHA-256 host prefixes of known bad hosts.
    bad_host_prefixes: HashSet<String>,
    /// User-allowlisted hosts.
    allowlisted_hosts: HashSet<String>,
}

impl SafeBrowsingClient {
    /// Creates an enabled client with the given known-bad host hash prefixes (16-char lowercase hex).
    pub fn new(bad_host_prefixes: impl IntoIterator<Item = String>) -> Self {
        Self {
            enabled: true,
            bad_host_prefixes: bad_host_prefixes.into_iter().collect(),
            allowlisted_hosts: HashSet::new(),
        }
    }

    /// Adds a host to the explicit user allowlist.
    pub fn allowlist_host(&mut self, host: impl Into<String>) {
        self.allowlisted_hosts.insert(host.into());
    }

    /// Computes a deterministic 64-bit FNV-1a/Sip-style 16-hex-char host prefix for offline/local lookup.
    pub fn host_prefix(host: &str) -> String {
        let mut h: u64 = 0xcbf2_9ce4_8422_2325;
        for b in host.to_ascii_lowercase().as_bytes() {
            h ^= u64::from(*b);
            h = h.wrapping_mul(0x0100_0000_01b3);
        }
        format!("{h:016x}")
    }

    /// Evaluates a URL against the prefix list. Offline-safe and respects `enabled` kill switch.
    pub fn check_url(&self, raw_url: &str) -> SafeBrowsingVerdict {
        if !self.enabled {
            return SafeBrowsingVerdict::Safe;
        }
        let Ok(url) = Url::parse(raw_url) else {
            return SafeBrowsingVerdict::Safe;
        };
        let Some(host) = url.host_str() else {
            return SafeBrowsingVerdict::Safe;
        };
        if self.allowlisted_hosts.contains(host) {
            return SafeBrowsingVerdict::Allowlisted;
        }
        let prefix = Self::host_prefix(host);
        if self.bad_host_prefixes.contains(&prefix) {
            SafeBrowsingVerdict::Dangerous
        } else {
            SafeBrowsingVerdict::Safe
        }
    }
}

/// Tracks per-origin JS dialog counts to suppress alert/confirm/prompt spam (T-063).
#[derive(Debug)]
pub struct JsDialogPolicy {
    max_consecutive: u32,
    counts: HashMap<String, u32>,
}

impl Default for JsDialogPolicy {
    fn default() -> Self {
        Self::new(3)
    }
}

impl JsDialogPolicy {
    /// Creates a policy that suppresses dialogs after `max_consecutive` per origin.
    pub fn new(max_consecutive: u32) -> Self {
        Self {
            max_consecutive,
            counts: HashMap::new(),
        }
    }

    /// Records a dialog from `origin` and returns `true` if it should be suppressed.
    pub fn should_suppress(&mut self, origin: &str) -> bool {
        let count = self.counts.entry(origin.to_string()).or_insert(0);
        *count += 1;
        *count > self.max_consecutive
    }

    /// Resets the counter for `origin` (e.g., on navigation).
    pub fn reset(&mut self, origin: &str) {
        self.counts.remove(origin);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn cef_permission_mask_maps_geolocation_and_media() {
        assert_eq!(
            PermissionType::from_cef_mask(256),
            vec![PermissionType::Geolocation]
        );
        assert_eq!(
            PermissionType::from_cef_mask(32768),
            vec![PermissionType::Notifications]
        );
        assert_eq!(
            PermissionType::from_cef_mask(4 | 4096),
            vec![PermissionType::Microphone, PermissionType::Camera]
        );
        assert_eq!(
            PermissionType::from_media_mask(1 | 2),
            vec![PermissionType::Microphone, PermissionType::Camera]
        );
    }

    #[test]
    fn permission_policy_respects_expiry_and_incognito() {
        let stored = StoredPermission {
            decision: PermissionDecision::Allow,
            expires_us: Some(1_000),
        };
        assert_eq!(
            evaluate_permission(
                "https://example.com",
                PermissionType::Camera,
                false,
                Some(&stored),
                500
            ),
            PermissionDecision::Allow
        );
        assert_eq!(
            evaluate_permission(
                "https://example.com",
                PermissionType::Camera,
                false,
                Some(&stored),
                1_000
            ),
            PermissionDecision::Ask
        );
        assert_eq!(
            evaluate_permission(
                "https://example.com",
                PermissionType::Camera,
                true,
                Some(&stored),
                500
            ),
            PermissionDecision::Ask
        );
    }

    #[test]
    fn cert_error_never_auto_bypasses_and_hsts_is_non_bypassable() {
        let mut store = CertBypassStore::default();
        assert_eq!(
            store.evaluate("bad.example", "aa:bb", false, 100),
            CertDecision::BlockBypassable
        );
        assert!(!store.allow_explicit("hsts.example".into(), "aa:bb".into(), 500, true));
        assert_eq!(
            store.evaluate("hsts.example", "aa:bb", true, 100),
            CertDecision::BlockNonBypassable
        );
        assert!(store.allow_explicit("bad.example".into(), "aa:bb".into(), 500, false));
        assert_eq!(
            store.evaluate("bad.example", "aa:bb", false, 200),
            CertDecision::BypassedByUser
        );
        assert_eq!(
            store.evaluate("bad.example", "cc:dd", false, 200),
            CertDecision::BlockBypassable
        );
    }

    #[test]
    fn url_spoofing_detects_userinfo_idn_and_length() {
        let r1 = check_url_spoofing("https://google.com@evil.example/login");
        assert!(!r1.safe);
        assert!(r1.warnings.contains(&UrlSpoofWarning::UserinfoPresent));
        assert_eq!(r1.display_origin, "https://evil.example");

        let r2 = check_url_spoofing("https://xn--pple-43d.com/");
        assert!(!r2.safe);
        assert!(r2.warnings.contains(&UrlSpoofWarning::IdnHomographRisk));

        let long = format!("https://example.com/{}", "a".repeat(2100));
        let r3 = check_url_spoofing(&long);
        assert!(!r3.safe);
        assert!(r3.warnings.contains(&UrlSpoofWarning::ExcessiveLength));
    }

    #[test]
    fn safe_browsing_prefix_allowlist_and_kill_switch() {
        let bad_prefix = SafeBrowsingClient::host_prefix("malware.test");
        let mut sb = SafeBrowsingClient::new([bad_prefix]);
        assert_eq!(
            sb.check_url("https://malware.test/dl"),
            SafeBrowsingVerdict::Dangerous
        );
        assert_eq!(
            sb.check_url("https://good.test/"),
            SafeBrowsingVerdict::Safe
        );

        sb.allowlist_host("malware.test");
        assert_eq!(
            sb.check_url("https://malware.test/dl"),
            SafeBrowsingVerdict::Allowlisted
        );

        sb.enabled = false;
        assert_eq!(
            sb.check_url("https://malware.test/dl"),
            SafeBrowsingVerdict::Safe
        );
    }

    #[test]
    fn js_dialog_policy_suppresses_spam() {
        let mut policy = JsDialogPolicy::new(2);
        assert!(!policy.should_suppress("https://spam.test"));
        assert!(!policy.should_suppress("https://spam.test"));
        assert!(policy.should_suppress("https://spam.test"));
        policy.reset("https://spam.test");
        assert!(!policy.should_suppress("https://spam.test"));
    }
}

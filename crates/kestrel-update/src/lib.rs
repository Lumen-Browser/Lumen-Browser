//! Signed update manifest verification, downgrade protection, and Chromium security SLA tracking
//! (`AGENTS.md` §9.9, §11).
#![forbid(unsafe_code)]
#![warn(missing_docs)]

use ring::signature::{UnparsedPublicKey, ED25519};
use semver::Version;
use serde::{Deserialize, Serialize};

/// Target Chromium security patch SLA in days (`AGENTS.md` §11).
pub const SECURITY_PATCH_SLA_DAYS: u64 = 7;

/// Release distribution channel.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum UpdateChannel {
    /// Nightly builds.
    Nightly,
    /// Beta builds.
    Beta,
    /// Stable releases.
    Stable,
}

/// Signed release manifest published per channel and target triple.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct UpdateManifest {
    /// Semantic version of the Kestrel browser release.
    pub version: String,
    /// Embedded Chromium milestone (e.g., `156`).
    pub chromium_milestone: u32,
    /// Exact Chromium version tag (e.g., `156.0.8078.100`).
    pub chromium_tag: String,
    /// Distribution channel.
    pub channel: UpdateChannel,
    /// Target triple (e.g. `aarch64-apple-darwin`).
    pub target: String,
    /// Download URL (must be `https://`).
    pub download_url: String,
    /// Hex-encoded SHA-256 of the installer/archive.
    pub sha256: String,
    /// Hex-encoded Ed25519 signature over canonical manifest payload.
    pub signature_hex: String,
    /// Whether this release addresses a Chromium security advisory.
    pub security_release: bool,
}

/// Errors returned by [`verify_update_manifest`].
#[derive(Debug, thiserror::Error, PartialEq, Eq)]
pub enum UpdateError {
    /// Download URL is not HTTPS.
    #[error("update download_url must use https://")]
    InsecureUrl,
    /// Semantic version string is invalid.
    #[error("invalid semver version: {0}")]
    InvalidVersion(String),
    /// Candidate version is older than or equal to the installed version (downgrade protection).
    #[error("downgrade rejected: installed {installed}, candidate {candidate}")]
    DowngradeRejected {
        /// Currently installed version.
        installed: String,
        /// Candidate update version.
        candidate: String,
    },
    /// Signature hex encoding is malformed.
    #[error("malformed signature hex")]
    MalformedSignature,
    /// Ed25519 signature verification failed.
    #[error("invalid update signature")]
    InvalidSignature,
}

impl UpdateManifest {
    /// Canonical byte representation covered by the Ed25519 signature.
    pub fn canonical_signing_bytes(&self) -> Vec<u8> {
        format!(
            "kestrel-update-v1\n{}\n{}\n{}\n{:?}\n{}\n{}\n{}\n{}",
            self.version,
            self.chromium_milestone,
            self.chromium_tag,
            self.channel,
            self.target,
            self.download_url,
            self.sha256,
            self.security_release
        )
        .into_bytes()
    }
}

/// Verifies Ed25519 signature, HTTPS transport, and semver downgrade protection (`AGENTS.md` §9.9).
pub fn verify_update_manifest(
    manifest: &UpdateManifest,
    installed_version: &str,
    public_key_bytes: &[u8],
) -> Result<Version, UpdateError> {
    if !manifest.download_url.starts_with("https://") {
        return Err(UpdateError::InsecureUrl);
    }

    let current = Version::parse(installed_version)
        .map_err(|e| UpdateError::InvalidVersion(e.to_string()))?;
    let candidate = Version::parse(&manifest.version)
        .map_err(|e| UpdateError::InvalidVersion(e.to_string()))?;

    if candidate <= current {
        return Err(UpdateError::DowngradeRejected {
            installed: installed_version.to_string(),
            candidate: manifest.version.clone(),
        });
    }

    let sig = decode_hex(&manifest.signature_hex).ok_or(UpdateError::MalformedSignature)?;
    let verifier = UnparsedPublicKey::new(&ED25519, public_key_bytes);
    verifier
        .verify(&manifest.canonical_signing_bytes(), &sig)
        .map_err(|_| UpdateError::InvalidSignature)?;

    Ok(candidate)
}

/// Checks whether a Chromium security advisory age is within the 7-day SLA (`AGENTS.md` §11).
pub fn is_within_security_sla(days_since_upstream_advisory: u64) -> bool {
    days_since_upstream_advisory <= SECURITY_PATCH_SLA_DAYS
}

fn decode_hex(s: &str) -> Option<Vec<u8>> {
    if !s.len().is_multiple_of(2) {
        return None;
    }
    let mut out = Vec::with_capacity(s.len() / 2);
    for chunk in s.as_bytes().chunks_exact(2) {
        let hi = std::str::from_utf8(&chunk[0..1]).ok()?;
        let lo = std::str::from_utf8(&chunk[1..2]).ok()?;
        let byte = u8::from_str_radix(&format!("{hi}{lo}"), 16).ok()?;
        out.push(byte);
    }
    Some(out)
}

/// Encodes bytes as lowercase hex (helper for signing tools/tests).
pub fn encode_hex(bytes: &[u8]) -> String {
    use std::fmt::Write;
    let mut s = String::with_capacity(bytes.len() * 2);
    for b in bytes {
        let _ = write!(s, "{b:02x}");
    }
    s
}

#[cfg(test)]
mod tests {
    use super::*;
    use ring::rand::SystemRandom;
    use ring::signature::{Ed25519KeyPair, KeyPair};

    #[test]
    fn verifies_signed_manifest_and_rejects_downgrade_or_tamper() {
        let rng = SystemRandom::new();
        let pkcs8 = Ed25519KeyPair::generate_pkcs8(&rng).unwrap();
        let key_pair = Ed25519KeyPair::from_pkcs8(pkcs8.as_ref()).unwrap();

        let mut manifest = UpdateManifest {
            version: "0.2.0".to_string(),
            chromium_milestone: 156,
            chromium_tag: "156.0.8078.100".to_string(),
            channel: UpdateChannel::Stable,
            target: "aarch64-apple-darwin".to_string(),
            download_url: "https://updates.kestrelbrowser.org/kestrel-0.2.0.dmg".to_string(),
            sha256: "deadbeef".to_string(),
            signature_hex: String::new(),
            security_release: true,
        };
        let sig = key_pair.sign(&manifest.canonical_signing_bytes());
        manifest.signature_hex = encode_hex(sig.as_ref());

        let verified =
            verify_update_manifest(&manifest, "0.1.0", key_pair.public_key().as_ref()).unwrap();
        assert_eq!(verified, Version::new(0, 2, 0));

        // Downgrade protection
        assert_eq!(
            verify_update_manifest(&manifest, "0.2.0", key_pair.public_key().as_ref()),
            Err(UpdateError::DowngradeRejected {
                installed: "0.2.0".to_string(),
                candidate: "0.2.0".to_string()
            })
        );

        // Tampered payload rejected
        let mut tampered = manifest.clone();
        tampered.download_url = "https://evil.example/payload.dmg".to_string();
        assert_eq!(
            verify_update_manifest(&tampered, "0.1.0", key_pair.public_key().as_ref()),
            Err(UpdateError::InvalidSignature)
        );

        assert!(is_within_security_sla(7));
        assert!(!is_within_security_sla(8));
    }
}

//! Extension system integration (MV3) and Incognito isolation policy (`AGENTS.md` §9.6).
#![forbid(unsafe_code)]
#![warn(missing_docs)]

use kestrel_core::{ProfileId, ProfileKind};
use serde::{Deserialize, Serialize};
use std::collections::HashMap;

/// Errors returned when loading or validating an MV3 extension manifest.
#[derive(Debug, thiserror::Error, PartialEq, Eq)]
pub enum ExtensionError {
    /// Manifest JSON could not be parsed.
    #[error("invalid manifest JSON: {0}")]
    InvalidJson(String),
    /// Only Manifest V3 (`manifest_version = 3`) is supported.
    #[error("unsupported manifest_version {0}; only Manifest V3 is supported")]
    UnsupportedManifestVersion(u32),
    /// Extension name is missing or empty.
    #[error("extension manifest missing non-empty name")]
    MissingName,
    /// Incognito profiles forbid extensions by default (`AGENTS.md` §9.6).
    #[error("extensions are disabled in Incognito/Guest profiles")]
    DisabledInIncognito,
}

/// Parsed subset of a Chromium Manifest V3 `manifest.json`.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct Mv3Manifest {
    /// Must be `3`.
    pub manifest_version: u32,
    /// Extension display name.
    pub name: String,
    /// Extension version string.
    pub version: String,
    /// Declared permissions (e.g., `storage`, `declarativeNetRequest`).
    #[serde(default)]
    pub permissions: Vec<String>,
    /// Declared host permissions.
    #[serde(default)]
    pub host_permissions: Vec<String>,
}

impl Mv3Manifest {
    /// Parses and validates a Manifest V3 JSON payload.
    pub fn parse_json(raw: &str) -> Result<Self, ExtensionError> {
        let parsed: Self =
            serde_json::from_str(raw).map_err(|e| ExtensionError::InvalidJson(e.to_string()))?;
        if parsed.manifest_version != 3 {
            return Err(ExtensionError::UnsupportedManifestVersion(
                parsed.manifest_version,
            ));
        }
        if parsed.name.trim().is_empty() {
            return Err(ExtensionError::MissingName);
        }
        Ok(parsed)
    }
}

/// Installed extension state inside a persistent profile.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct InstalledExtension {
    /// Deterministic extension identifier.
    pub id: String,
    /// Parsed MV3 manifest.
    pub manifest: Mv3Manifest,
    /// Whether the extension is enabled.
    pub enabled: bool,
    /// Whether explicitly opted-in by the user for Incognito (defaults to `false`).
    pub allow_in_incognito: bool,
}

/// Evaluates whether `extensions::ExtensionSystem` should be active for a profile.
pub fn should_enable_extensions_for_profile(kind: ProfileKind) -> bool {
    matches!(kind, ProfileKind::Persistent)
}

/// In-memory extension registry keyed by [`ProfileId`].
#[derive(Debug, Default)]
pub struct ExtensionRegistry {
    per_profile: HashMap<ProfileId, Vec<InstalledExtension>>,
}

impl ExtensionRegistry {
    /// Creates an empty [`ExtensionRegistry`].
    pub fn new() -> Self {
        Self::default()
    }

    /// Installs a validated MV3 extension into `profile`. Refuses Incognito/Guest profiles.
    pub fn install(
        &mut self,
        profile: ProfileId,
        kind: ProfileKind,
        id: impl Into<String>,
        manifest: Mv3Manifest,
    ) -> Result<(), ExtensionError> {
        if !should_enable_extensions_for_profile(kind) {
            return Err(ExtensionError::DisabledInIncognito);
        }
        let id = id.into();
        let entry = InstalledExtension {
            id: id.clone(),
            manifest,
            enabled: true,
            allow_in_incognito: false,
        };
        let list = self.per_profile.entry(profile).or_default();
        list.retain(|e| e.id != id);
        list.push(entry);
        Ok(())
    }

    /// Lists extensions installed on `profile` (always empty for Incognito/Guest).
    pub fn list(&self, profile: ProfileId, kind: ProfileKind) -> Vec<&InstalledExtension> {
        if !should_enable_extensions_for_profile(kind) {
            return Vec::new();
        }
        self.per_profile
            .get(&profile)
            .map(|v| v.iter().collect())
            .unwrap_or_default()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn validates_mv3_and_rejects_mv2() {
        let mv2 = r#"{"manifest_version": 2, "name": "Legacy", "version": "1.0"}"#;
        assert_eq!(
            Mv3Manifest::parse_json(mv2),
            Err(ExtensionError::UnsupportedManifestVersion(2))
        );

        let mv3 = r#"{
            "manifest_version": 3,
            "name": "Kestrel Sample",
            "version": "1.0.0",
            "permissions": ["declarativeNetRequest"]
        }"#;
        let parsed = Mv3Manifest::parse_json(mv3).unwrap();
        assert_eq!(parsed.manifest_version, 3);
        assert_eq!(parsed.permissions, vec!["declarativeNetRequest"]);
    }

    #[test]
    fn incognito_profile_disables_extensions_by_default() {
        let mut reg = ExtensionRegistry::new();
        let p_incog = ProfileId::new();
        let p_norm = ProfileId::new();
        let manifest = Mv3Manifest::parse_json(
            r#"{"manifest_version": 3, "name": "Dev Ext", "version": "0.1"}"#,
        )
        .unwrap();

        assert_eq!(
            reg.install(p_incog, ProfileKind::Incognito, "ext-1", manifest.clone()),
            Err(ExtensionError::DisabledInIncognito)
        );
        assert!(reg.list(p_incog, ProfileKind::Incognito).is_empty());

        reg.install(p_norm, ProfileKind::Persistent, "ext-1", manifest)
            .unwrap();
        assert_eq!(reg.list(p_norm, ProfileKind::Persistent).len(), 1);
    }
}

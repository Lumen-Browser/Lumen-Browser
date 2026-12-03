//! Secure storage for sync session credentials and derived E2EE keys.

use std::sync::RwLock;

use base64::{engine::general_purpose::STANDARD as B64, Engine as _};
use serde::{Deserialize, Serialize};
use thiserror::Error;
use uuid::Uuid;
use zeroize::Zeroize;

use crate::crypto::{SyncKey, SYNC_KEY_LEN};

const KEYRING_SERVICE: &str = "lumen-browser-sync";
const KEYRING_CREDS_USER: &str = "session-credentials";
const KEYRING_KEY_USER: &str = "e2ee-master-key";

/// Persisted session credentials for a linked self-hosted sync server.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct SyncCredentials {
    /// Base URL of the self-hosted `sync-server` (e.g. `https://lumen.sidharthprabhu.co.in`).
    pub server_url: String,
    /// Authenticated username.
    pub username: String,
    /// Server-assigned user UUID.
    pub user_id: Uuid,
    /// Server-assigned device UUID.
    pub device_id: Uuid,
    /// Bearer authentication token.
    pub token: String,
    /// Per-user base64 E2EE salt.
    pub salt: String,
}

impl Drop for SyncCredentials {
    fn drop(&mut self) {
        self.token.zeroize();
    }
}

/// Errors returned by [`SyncCredentialStore`].
#[derive(Debug, Error)]
pub enum CredentialStoreError {
    /// OS keychain operation failed.
    #[error("keychain error: {0}")]
    Keyring(String),
    /// JSON serialization/deserialization failed.
    #[error("serialization error: {0}")]
    Serde(#[from] serde_json::Error),
    /// Stored E2EE key is malformed.
    #[error("invalid stored sync key")]
    InvalidKey,
}

/// Abstraction for storing sync session credentials and E2EE key material.
pub trait SyncCredentialStore: Send + Sync {
    /// Saves session credentials.
    fn save_credentials(&self, creds: &SyncCredentials) -> Result<(), CredentialStoreError>;
    /// Loads saved session credentials, if any.
    fn load_credentials(&self) -> Result<Option<SyncCredentials>, CredentialStoreError>;
    /// Saves the derived 256-bit E2EE [`SyncKey`].
    fn save_sync_key(&self, key: &SyncKey) -> Result<(), CredentialStoreError>;
    /// Loads the saved E2EE [`SyncKey`], if any.
    fn load_sync_key(&self) -> Result<Option<SyncKey>, CredentialStoreError>;
    /// Clears all stored credentials and E2EE key material.
    fn clear(&self) -> Result<(), CredentialStoreError>;
}

/// OS keychain-backed [`SyncCredentialStore`] using `keyring`.
#[derive(Debug, Default)]
pub struct KeyringCredentialStore {
    service: String,
}

impl KeyringCredentialStore {
    /// Creates a [`KeyringCredentialStore`] using the default Lumen service name.
    #[must_use]
    pub fn new() -> Self {
        Self {
            service: KEYRING_SERVICE.to_owned(),
        }
    }

    /// Creates a [`KeyringCredentialStore`] with a custom service name (e.g. per-profile).
    #[must_use]
    pub fn with_service(service: impl Into<String>) -> Self {
        Self {
            service: service.into(),
        }
    }
}

impl SyncCredentialStore for KeyringCredentialStore {
    fn save_credentials(&self, creds: &SyncCredentials) -> Result<(), CredentialStoreError> {
        let entry = keyring::Entry::new(&self.service, KEYRING_CREDS_USER)
            .map_err(|e| CredentialStoreError::Keyring(e.to_string()))?;
        let json = serde_json::to_string(creds)?;
        entry
            .set_password(&json)
            .map_err(|e| CredentialStoreError::Keyring(e.to_string()))
    }

    fn load_credentials(&self) -> Result<Option<SyncCredentials>, CredentialStoreError> {
        let entry = keyring::Entry::new(&self.service, KEYRING_CREDS_USER)
            .map_err(|e| CredentialStoreError::Keyring(e.to_string()))?;
        match entry.get_password() {
            Ok(json) => Ok(Some(serde_json::from_str(&json)?)),
            Err(keyring::Error::NoEntry) => Ok(None),
            Err(e) => Err(CredentialStoreError::Keyring(e.to_string())),
        }
    }

    fn save_sync_key(&self, key: &SyncKey) -> Result<(), CredentialStoreError> {
        let entry = keyring::Entry::new(&self.service, KEYRING_KEY_USER)
            .map_err(|e| CredentialStoreError::Keyring(e.to_string()))?;
        let encoded = B64.encode(key.as_bytes());
        entry
            .set_password(&encoded)
            .map_err(|e| CredentialStoreError::Keyring(e.to_string()))
    }

    fn load_sync_key(&self) -> Result<Option<SyncKey>, CredentialStoreError> {
        let entry = keyring::Entry::new(&self.service, KEYRING_KEY_USER)
            .map_err(|e| CredentialStoreError::Keyring(e.to_string()))?;
        match entry.get_password() {
            Ok(encoded) => {
                let bytes = B64
                    .decode(encoded)
                    .map_err(|_| CredentialStoreError::InvalidKey)?;
                if bytes.len() != SYNC_KEY_LEN {
                    return Err(CredentialStoreError::InvalidKey);
                }
                let mut arr = [0u8; SYNC_KEY_LEN];
                arr.copy_from_slice(&bytes);
                Ok(Some(SyncKey::from_bytes(arr)))
            }
            Err(keyring::Error::NoEntry) => Ok(None),
            Err(e) => Err(CredentialStoreError::Keyring(e.to_string())),
        }
    }

    fn clear(&self) -> Result<(), CredentialStoreError> {
        for user in [KEYRING_CREDS_USER, KEYRING_KEY_USER] {
            let entry = keyring::Entry::new(&self.service, user)
                .map_err(|e| CredentialStoreError::Keyring(e.to_string()))?;
            match entry.delete_credential() {
                Ok(()) | Err(keyring::Error::NoEntry) => {}
                Err(e) => return Err(CredentialStoreError::Keyring(e.to_string())),
            }
        }
        Ok(())
    }
}

/// In-memory [`SyncCredentialStore`] for unit and integration tests.
#[derive(Default)]
pub struct InMemoryCredentialStore {
    creds: RwLock<Option<SyncCredentials>>,
    key: RwLock<Option<SyncKey>>,
}

impl SyncCredentialStore for InMemoryCredentialStore {
    fn save_credentials(&self, creds: &SyncCredentials) -> Result<(), CredentialStoreError> {
        let mut guard = self
            .creds
            .write()
            .map_err(|_| CredentialStoreError::Keyring("lock poisoned".to_owned()))?;
        *guard = Some(creds.clone());
        Ok(())
    }

    fn load_credentials(&self) -> Result<Option<SyncCredentials>, CredentialStoreError> {
        let guard = self
            .creds
            .read()
            .map_err(|_| CredentialStoreError::Keyring("lock poisoned".to_owned()))?;
        Ok(guard.clone())
    }

    fn save_sync_key(&self, key: &SyncKey) -> Result<(), CredentialStoreError> {
        let mut guard = self
            .key
            .write()
            .map_err(|_| CredentialStoreError::Keyring("lock poisoned".to_owned()))?;
        *guard = Some(key.clone());
        Ok(())
    }

    fn load_sync_key(&self) -> Result<Option<SyncKey>, CredentialStoreError> {
        let guard = self
            .key
            .read()
            .map_err(|_| CredentialStoreError::Keyring("lock poisoned".to_owned()))?;
        Ok(guard.clone())
    }

    fn clear(&self) -> Result<(), CredentialStoreError> {
        if let Ok(mut c) = self.creds.write() {
            *c = None;
        }
        if let Ok(mut k) = self.key.write() {
            *k = None;
        }
        Ok(())
    }
}

//! Encrypted password vault for Kestrel Browser using AES-256-GCM (`ring`).
#![forbid(unsafe_code)]
#![warn(missing_docs)]

use ring::aead::{Aad, LessSafeKey, Nonce, UnboundKey, AES_256_GCM, NONCE_LEN};
use ring::rand::{SecureRandom, SystemRandom};
use std::path::Path;
use thiserror::Error;

/// Errors returned by [`PasswordVault`].
#[derive(Debug, Error)]
pub enum PasswordError {
    /// Failed to read or write the vault key file.
    #[error("vault key I/O error: {0}")]
    Io(#[from] std::io::Error),
    /// Cryptographic operation failed.
    #[error("cryptographic error")]
    Crypto,
    /// Invalid UTF-8 in decrypted password.
    #[error("invalid utf-8 in decrypted password")]
    Utf8(#[from] std::string::FromUtf8Error),
}

/// AES-256-GCM password vault backed by a 32-byte master key.
pub struct PasswordVault {
    key: [u8; 32],
    rng: SystemRandom,
}

impl PasswordVault {
    /// Creates an in-memory [`PasswordVault`] with a fresh random key (useful for tests).
    pub fn in_memory() -> Result<Self, PasswordError> {
        let rng = SystemRandom::new();
        let mut key = [0u8; 32];
        rng.fill(&mut key).map_err(|_| PasswordError::Crypto)?;
        Ok(Self { key, rng })
    }

    /// Loads the 32-byte master key from `key_path`, or generates and persists a new one (`0600` on Unix).
    pub fn open_or_create(key_path: &Path) -> Result<Self, PasswordError> {
        let rng = SystemRandom::new();
        if key_path.exists() {
            let bytes = std::fs::read(key_path)?;
            if bytes.len() == 32 {
                let mut key = [0u8; 32];
                key.copy_from_slice(&bytes);
                return Ok(Self { key, rng });
            }
        }
        if let Some(parent) = key_path.parent() {
            std::fs::create_dir_all(parent)?;
        }
        let mut key = [0u8; 32];
        rng.fill(&mut key).map_err(|_| PasswordError::Crypto)?;
        std::fs::write(key_path, key)?;
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            let _ = std::fs::set_permissions(key_path, std::fs::Permissions::from_mode(0o600));
        }
        Ok(Self { key, rng })
    }

    /// Encrypts `plaintext` password bound to `origin` as AAD, returning `(ciphertext, nonce)`.
    pub fn encrypt(
        &self,
        origin: &str,
        plaintext: &str,
    ) -> Result<(Vec<u8>, Vec<u8>), PasswordError> {
        let unbound =
            UnboundKey::new(&AES_256_GCM, &self.key).map_err(|_| PasswordError::Crypto)?;
        let aead_key = LessSafeKey::new(unbound);

        let mut nonce_bytes = [0u8; NONCE_LEN];
        self.rng
            .fill(&mut nonce_bytes)
            .map_err(|_| PasswordError::Crypto)?;
        let nonce = Nonce::assume_unique_for_key(nonce_bytes);

        let mut in_out = plaintext.as_bytes().to_vec();
        aead_key
            .seal_in_place_append_tag(nonce, Aad::from(origin.as_bytes()), &mut in_out)
            .map_err(|_| PasswordError::Crypto)?;

        Ok((in_out, nonce_bytes.to_vec()))
    }

    /// Decrypts `ciphertext` with `nonce` bound to `origin` as AAD.
    pub fn decrypt(
        &self,
        origin: &str,
        ciphertext: &[u8],
        nonce_bytes: &[u8],
    ) -> Result<String, PasswordError> {
        if nonce_bytes.len() != NONCE_LEN {
            return Err(PasswordError::Crypto);
        }
        let unbound =
            UnboundKey::new(&AES_256_GCM, &self.key).map_err(|_| PasswordError::Crypto)?;
        let aead_key = LessSafeKey::new(unbound);

        let mut nonce_arr = [0u8; NONCE_LEN];
        nonce_arr.copy_from_slice(nonce_bytes);
        let nonce = Nonce::assume_unique_for_key(nonce_arr);

        let mut buf = ciphertext.to_vec();
        let plain = aead_key
            .open_in_place(nonce, Aad::from(origin.as_bytes()), &mut buf)
            .map_err(|_| PasswordError::Crypto)?;

        Ok(String::from_utf8(plain.to_vec())?)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn encrypt_decrypt_roundtrip_and_aad_binding() {
        let vault = PasswordVault::in_memory().expect("create vault");
        let (ct, nonce) = vault
            .encrypt("https://example.com", "s3cr3t-pass!")
            .expect("encrypt");
        let plain = vault
            .decrypt("https://example.com", &ct, &nonce)
            .expect("decrypt");
        assert_eq!(plain, "s3cr3t-pass!");

        // Wrong origin AAD must fail authentication.
        assert!(vault.decrypt("https://evil.example", &ct, &nonce).is_err());
    }
}

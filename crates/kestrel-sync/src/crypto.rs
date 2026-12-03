//! Client-side End-to-End Encryption (E2EE) for Lumen Sync.
//!
//! Keys are derived locally from the user's sync passphrase and per-user salt
//! via Argon2id. Payloads are encrypted with ChaCha20-Poly1305, binding the
//! entity UUID and [`SyncEntityKind`] in the AEAD Associated Authenticated Data
//! (AAD) to prevent ciphertext swapping across entities.

use argon2::{Algorithm, Argon2, Params, Version};
use base64::{engine::general_purpose::STANDARD as B64, Engine as _};
use ring::aead::{Aad, LessSafeKey, Nonce, UnboundKey, CHACHA20_POLY1305};
use ring::rand::{SecureRandom, SystemRandom};
use thiserror::Error;
use uuid::Uuid;
use zeroize::{Zeroize, ZeroizeOnDrop};

use crate::protocol::SyncEntityKind;

/// Length of the 256-bit symmetric sync key in bytes.
pub const SYNC_KEY_LEN: usize = 32;
/// Length of the ChaCha20-Poly1305 nonce in bytes.
pub const NONCE_LEN: usize = 12;
/// Length of the per-user E2EE salt in bytes.
pub const SALT_LEN: usize = 16;

/// Errors returned by E2EE key derivation, encryption, or decryption.
#[derive(Debug, Error)]
pub enum SyncCryptoError {
    /// Passphrase is empty.
    #[error("sync passphrase must not be empty")]
    EmptyPassphrase,
    /// Salt has an invalid length or encoding.
    #[error("invalid E2EE salt: {0}")]
    InvalidSalt(String),
    /// Argon2id key derivation failed.
    #[error("key derivation failed: {0}")]
    KeyDerivation(String),
    /// Random number generation failed.
    #[error("random number generation failed")]
    RngFailed,
    /// AEAD encryption failed.
    #[error("encryption failed")]
    EncryptionFailed,
    /// Base64 decoding failed.
    #[error("invalid base64 encoding: {0}")]
    InvalidBase64(#[from] base64::DecodeError),
    /// Nonce length is not 12 bytes.
    #[error("invalid nonce length: expected {NONCE_LEN}, got {0}")]
    InvalidNonceLength(usize),
    /// AEAD decryption or authentication tag verification failed.
    #[error("decryption failed: invalid key or corrupted ciphertext")]
    DecryptionFailed,
}

/// 256-bit symmetric key used to encrypt and decrypt [`crate::protocol::SyncEnvelope`] payloads.
#[derive(Clone, Zeroize, ZeroizeOnDrop)]
pub struct SyncKey([u8; SYNC_KEY_LEN]);

impl SyncKey {
    /// Creates a [`SyncKey`] from raw 32-byte key material.
    #[must_use]
    pub const fn from_bytes(bytes: [u8; SYNC_KEY_LEN]) -> Self {
        Self(bytes)
    }

    /// Returns a reference to the raw key bytes.
    #[must_use]
    pub const fn as_bytes(&self) -> &[u8; SYNC_KEY_LEN] {
        &self.0
    }
}

/// Generates a cryptographically random 16-byte salt encoded as base64.
pub fn generate_salt_b64() -> Result<String, SyncCryptoError> {
    let rng = SystemRandom::new();
    let mut salt = [0u8; SALT_LEN];
    rng.fill(&mut salt)
        .map_err(|_| SyncCryptoError::RngFailed)?;
    Ok(B64.encode(salt))
}

/// Derives a 256-bit [`SyncKey`] from a user passphrase and a base64-encoded salt using Argon2id.
pub fn derive_sync_key(passphrase: &str, salt_b64: &str) -> Result<SyncKey, SyncCryptoError> {
    if passphrase.is_empty() {
        return Err(SyncCryptoError::EmptyPassphrase);
    }

    let salt_bytes = B64
        .decode(salt_b64)
        .map_err(|e| SyncCryptoError::InvalidSalt(e.to_string()))?;
    if salt_bytes.len() < 8 {
        return Err(SyncCryptoError::InvalidSalt(
            "salt must be at least 8 bytes".to_owned(),
        ));
    }

    // Balanced parameters suitable for desktop clients and Raspberry Pi 4.
    let params = Params::new(19_456, 2, 1, Some(SYNC_KEY_LEN))
        .map_err(|e| SyncCryptoError::KeyDerivation(e.to_string()))?;
    let argon2 = Argon2::new(Algorithm::Argon2id, Version::V0x13, params);

    let mut out = [0u8; SYNC_KEY_LEN];
    argon2
        .hash_password_into(passphrase.as_bytes(), &salt_bytes, &mut out)
        .map_err(|e| SyncCryptoError::KeyDerivation(e.to_string()))?;

    Ok(SyncKey(out))
}

fn build_aad(id: &Uuid, kind: SyncEntityKind) -> Vec<u8> {
    let mut aad = Vec::with_capacity(16 + 1 + kind.as_str().len());
    aad.extend_from_slice(id.as_bytes());
    aad.push(b':');
    aad.extend_from_slice(kind.as_str().as_bytes());
    aad
}

/// Encrypts `plaintext` with ChaCha20-Poly1305, binding `id` and `kind` as AAD.
///
/// Returns `(nonce_b64, ciphertext_b64)`.
pub fn encrypt_payload(
    key: &SyncKey,
    id: &Uuid,
    kind: SyncEntityKind,
    plaintext: &[u8],
) -> Result<(String, String), SyncCryptoError> {
    let rng = SystemRandom::new();
    let mut nonce_bytes = [0u8; NONCE_LEN];
    rng.fill(&mut nonce_bytes)
        .map_err(|_| SyncCryptoError::RngFailed)?;

    let unbound = UnboundKey::new(&CHACHA20_POLY1305, &key.0)
        .map_err(|_| SyncCryptoError::EncryptionFailed)?;
    let sealing_key = LessSafeKey::new(unbound);

    let mut in_out = plaintext.to_vec();
    let aad_bytes = build_aad(id, kind);
    sealing_key
        .seal_in_place_append_tag(
            Nonce::assume_unique_for_key(nonce_bytes),
            Aad::from(&aad_bytes),
            &mut in_out,
        )
        .map_err(|_| SyncCryptoError::EncryptionFailed)?;

    Ok((B64.encode(nonce_bytes), B64.encode(in_out)))
}

/// Decrypts a base64-encoded ChaCha20-Poly1305 payload, verifying `id` and `kind` AAD.
pub fn decrypt_payload(
    key: &SyncKey,
    id: &Uuid,
    kind: SyncEntityKind,
    nonce_b64: &str,
    ciphertext_b64: &str,
) -> Result<Vec<u8>, SyncCryptoError> {
    let nonce_vec = B64.decode(nonce_b64)?;
    if nonce_vec.len() != NONCE_LEN {
        return Err(SyncCryptoError::InvalidNonceLength(nonce_vec.len()));
    }
    let mut nonce_bytes = [0u8; NONCE_LEN];
    nonce_bytes.copy_from_slice(&nonce_vec);

    let unbound = UnboundKey::new(&CHACHA20_POLY1305, &key.0)
        .map_err(|_| SyncCryptoError::DecryptionFailed)?;
    let opening_key = LessSafeKey::new(unbound);

    let mut in_out = B64.decode(ciphertext_b64)?;
    let aad_bytes = build_aad(id, kind);
    let plaintext = opening_key
        .open_in_place(
            Nonce::assume_unique_for_key(nonce_bytes),
            Aad::from(&aad_bytes),
            &mut in_out,
        )
        .map_err(|_| SyncCryptoError::DecryptionFailed)?;

    Ok(plaintext.to_vec())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn key_derivation_is_deterministic() {
        let salt = generate_salt_b64().expect("salt generation");
        let k1 = derive_sync_key("correct horse battery staple", &salt).expect("derive k1");
        let k2 = derive_sync_key("correct horse battery staple", &salt).expect("derive k2");
        let k3 = derive_sync_key("wrong passphrase", &salt).expect("derive k3");

        assert_eq!(k1.as_bytes(), k2.as_bytes());
        assert_ne!(k1.as_bytes(), k3.as_bytes());
    }

    #[test]
    fn encrypt_decrypt_roundtrip() {
        let salt = generate_salt_b64().expect("salt");
        let key = derive_sync_key("my-secret-passphrase", &salt).expect("derive");
        let id = Uuid::new_v4();
        let plaintext = br#"{"url":"https://example.com","title":"Example"}"#;

        let (nonce, ciphertext) =
            encrypt_payload(&key, &id, SyncEntityKind::Bookmark, plaintext).expect("encrypt");
        let decrypted = decrypt_payload(&key, &id, SyncEntityKind::Bookmark, &nonce, &ciphertext)
            .expect("decrypt");

        assert_eq!(decrypted, plaintext);
    }

    #[test]
    fn wrong_key_or_aad_fails_decryption() {
        let salt = generate_salt_b64().expect("salt");
        let key = derive_sync_key("passphrase-1", &salt).expect("derive 1");
        let wrong_key = derive_sync_key("passphrase-2", &salt).expect("derive 2");
        let id = Uuid::new_v4();
        let other_id = Uuid::new_v4();

        let (nonce, ciphertext) =
            encrypt_payload(&key, &id, SyncEntityKind::Password, b"secret-pw").expect("encrypt");

        // Wrong key
        assert!(decrypt_payload(
            &wrong_key,
            &id,
            SyncEntityKind::Password,
            &nonce,
            &ciphertext
        )
        .is_err());
        // Wrong entity ID (AAD mismatch)
        assert!(decrypt_payload(
            &key,
            &other_id,
            SyncEntityKind::Password,
            &nonce,
            &ciphertext
        )
        .is_err());
        // Wrong entity kind (AAD mismatch)
        assert!(decrypt_payload(&key, &id, SyncEntityKind::History, &nonce, &ciphertext).is_err());
    }
}

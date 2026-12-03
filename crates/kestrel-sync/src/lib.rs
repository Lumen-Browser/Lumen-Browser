//! Lumen/Kestrel Sync protocol, end-to-end encryption, and client primitives.
#![forbid(unsafe_code)]
#![warn(missing_docs)]

pub mod crypto;
pub mod protocol;

pub use crypto::{
    decrypt_payload, derive_sync_key, encrypt_payload, generate_salt_b64, SyncCryptoError, SyncKey,
};
pub use protocol::{
    AuthLoginRequest, AuthRegisterRequest, AuthResponse, HealthResponse, PullResponse,
    PushAccepted, PushConflict, PushRequest, PushResponse, SyncEntityKind, SyncEnvelope,
};

//! Lumen/Kestrel Sync protocol, end-to-end encryption, and background sync engine.
#![forbid(unsafe_code)]
#![warn(missing_docs)]

pub mod adapter;
pub mod client;
pub mod credentials;
pub mod crypto;
pub mod engine;
pub mod entities;
pub mod protocol;

pub use adapter::SqliteSyncDataSource;
pub use client::{SyncClient, SyncClientError};
pub use credentials::{
    CredentialStoreError, InMemoryCredentialStore, KeyringCredentialStore, SyncCredentialStore,
    SyncCredentials,
};
pub use crypto::{
    decrypt_payload, derive_sync_key, encrypt_payload, generate_salt_b64, SyncCryptoError, SyncKey,
};
pub use engine::{
    SyncDataSource, SyncEngine, SyncEngineError, SyncEntityPayload, SyncStatus, SyncWorkerConfig,
};
pub use protocol::{
    AuthLoginRequest, AuthRegisterRequest, AuthResponse, HealthResponse, PullResponse,
    PushAccepted, PushConflict, PushRequest, PushResponse, SyncEntityKind, SyncEnvelope,
};

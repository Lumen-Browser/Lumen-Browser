//! Background `tokio` sync engine, debouncing, exponential backoff, and conflict handling.

use std::{
    sync::{
        atomic::{AtomicBool, Ordering},
        Arc, RwLock,
    },
    time::{Duration, SystemTime, UNIX_EPOCH},
};

use thiserror::Error;
use tokio::sync::Notify;
use tracing::{debug, info, warn};
use uuid::Uuid;

use crate::{
    client::{SyncClient, SyncClientError},
    credentials::{CredentialStoreError, SyncCredentialStore, SyncCredentials},
    crypto::{decrypt_payload, derive_sync_key, encrypt_payload, SyncCryptoError},
    protocol::{AuthLoginRequest, AuthRegisterRequest, PushRequest, SyncEntityKind, SyncEnvelope},
};

/// Current status of the browser's sync engine.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum SyncStatus {
    /// No self-hosted server is linked.
    Disconnected,
    /// Linked and up-to-date.
    Idle {
        /// Microseconds since epoch of the last successful sync.
        last_sync_us: Option<i64>,
    },
    /// Currently pushing/pulling with the server.
    Syncing,
    /// Server is unreachable or returned an error; will retry automatically.
    Offline {
        /// Human-readable error summary.
        last_error: String,
        /// Seconds until next automatic retry.
        retry_in_secs: u64,
    },
}

/// Plaintext entity payload passed between [`SyncDataSource`] and [`SyncEngine`].
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SyncEntityPayload {
    /// Stable entity UUID.
    pub id: Uuid,
    /// Entity category.
    pub kind: SyncEntityKind,
    /// Known server sequence number (`0` if never pushed).
    pub server_seq: u64,
    /// Modification timestamp in microseconds since Unix epoch.
    pub updated_at_us: i64,
    /// Whether this entity is a deletion tombstone.
    pub deleted: bool,
    /// Serialized JSON/bytes payload (empty when `deleted == true`).
    pub plaintext: Vec<u8>,
}

/// Bridge implemented by `kestrel-storage` / Phase 3 entity adapters to supply dirty
/// items and apply pulled remote items.
pub trait SyncDataSource: Send + Sync {
    /// Collects up to `limit` locally modified or deleted items pending push.
    fn collect_dirty(&self, limit: usize) -> anyhow::Result<Vec<SyncEntityPayload>>;

    /// Applies decrypted remote items from the server (using LWW / entity-specific merge).
    fn apply_remote(&self, items: Vec<SyncEntityPayload>) -> anyhow::Result<()>;

    /// Marks pushed items as clean with their newly assigned server sequence numbers.
    fn mark_pushed(
        &self,
        accepted: &[(Uuid, SyncEntityKind, u64, i64, bool)],
    ) -> anyhow::Result<()>;

    /// Returns the last pulled server sequence cursor.
    fn last_pull_seq(&self) -> anyhow::Result<u64>;

    /// Persists the updated server sequence cursor.
    fn set_last_pull_seq(&self, seq: u64) -> anyhow::Result<()>;

    /// Clears local sync state when disconnecting from a server.
    fn reset_sync_state(&self) -> anyhow::Result<()>;
}

/// Configuration for the background [`SyncEngine`] worker loop.
#[derive(Debug, Clone)]
pub struct SyncWorkerConfig {
    /// Debounce delay after a local change before pushing (default: 5s).
    pub debounce: Duration,
    /// Periodic pull interval when idle (default: 60s).
    pub poll_interval: Duration,
    /// Initial backoff delay after an error (default: 5s).
    pub initial_backoff: Duration,
    /// Maximum backoff delay (default: 300s).
    pub max_backoff: Duration,
}

impl Default for SyncWorkerConfig {
    fn default() -> Self {
        Self {
            debounce: Duration::from_secs(5),
            poll_interval: Duration::from_secs(60),
            initial_backoff: Duration::from_secs(5),
            max_backoff: Duration::from_secs(300),
        }
    }
}

/// Errors returned by [`SyncEngine`] operations.
#[derive(Debug, Error)]
pub enum SyncEngineError {
    /// HTTP client error.
    #[error("sync client error: {0}")]
    Client(#[from] SyncClientError),
    /// E2EE cryptography error.
    #[error("sync crypto error: {0}")]
    Crypto(#[from] SyncCryptoError),
    /// Credential storage error.
    #[error("credential store error: {0}")]
    Credentials(#[from] CredentialStoreError),
    /// Local storage / data source error.
    #[error("data source error: {0}")]
    DataSource(#[from] anyhow::Error),
    /// Sync is not configured / user is not logged in.
    #[error("sync is not configured")]
    NotConfigured,
}

fn now_us() -> i64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_micros() as i64)
        .unwrap_or(0)
}

/// Coordinates authentication, E2EE encryption, and background delta sync.
pub struct SyncEngine {
    creds_store: Arc<dyn SyncCredentialStore>,
    data_source: Arc<dyn SyncDataSource>,
    status: RwLock<SyncStatus>,
    immediate_notify: Notify,
    dirty_notify: Notify,
    shutdown: AtomicBool,
}

impl SyncEngine {
    /// Creates a new [`SyncEngine`].
    #[must_use]
    pub fn new(
        creds_store: Arc<dyn SyncCredentialStore>,
        data_source: Arc<dyn SyncDataSource>,
    ) -> Self {
        let initial_status = match creds_store.load_credentials() {
            Ok(Some(_)) => SyncStatus::Idle { last_sync_us: None },
            _ => SyncStatus::Disconnected,
        };
        Self {
            creds_store,
            data_source,
            status: RwLock::new(initial_status),
            immediate_notify: Notify::new(),
            dirty_notify: Notify::new(),
            shutdown: AtomicBool::new(false),
        }
    }

    /// Returns the current [`SyncStatus`].
    #[must_use]
    pub fn status(&self) -> SyncStatus {
        self.status
            .read()
            .map(|s| s.clone())
            .unwrap_or(SyncStatus::Disconnected)
    }

    fn set_status(&self, next: SyncStatus) {
        if let Ok(mut guard) = self.status.write() {
            *guard = next;
        }
    }

    /// Registers a new account on `server_url`, derives the E2EE key, saves credentials,
    /// and wakes the sync worker.
    pub async fn register_and_connect(
        &self,
        server_url: &str,
        username: &str,
        password: &str,
        sync_passphrase: &str,
        device_name: &str,
    ) -> Result<SyncCredentials, SyncEngineError> {
        let client = SyncClient::new(server_url)?;
        let auth = client
            .register(&AuthRegisterRequest {
                username: username.to_owned(),
                password: password.to_owned(),
                device_name: device_name.to_owned(),
            })
            .await?;

        self.finish_connect(client.base_url(), username, sync_passphrase, auth)
    }

    /// Logs in to an existing account on `server_url`, derives the E2EE key, saves
    /// credentials, and wakes the sync worker.
    pub async fn login_and_connect(
        &self,
        server_url: &str,
        username: &str,
        password: &str,
        sync_passphrase: &str,
        device_name: &str,
    ) -> Result<SyncCredentials, SyncEngineError> {
        let client = SyncClient::new(server_url)?;
        let auth = client
            .login(&AuthLoginRequest {
                username: username.to_owned(),
                password: password.to_owned(),
                device_name: device_name.to_owned(),
            })
            .await?;

        self.finish_connect(client.base_url(), username, sync_passphrase, auth)
    }

    fn finish_connect(
        &self,
        base_url: &str,
        username: &str,
        sync_passphrase: &str,
        auth: crate::protocol::AuthResponse,
    ) -> Result<SyncCredentials, SyncEngineError> {
        let sync_key = derive_sync_key(sync_passphrase, &auth.salt)?;
        let creds = SyncCredentials {
            server_url: base_url.to_owned(),
            username: username.to_owned(),
            user_id: auth.user_id,
            device_id: auth.device_id,
            token: auth.token,
            salt: auth.salt,
        };
        self.creds_store.save_credentials(&creds)?;
        self.creds_store.save_sync_key(&sync_key)?;
        self.set_status(SyncStatus::Idle { last_sync_us: None });
        self.trigger_sync();
        Ok(creds)
    }

    /// Disconnects from the self-hosted server and clears stored credentials & sync state.
    pub fn disconnect(&self) -> Result<(), SyncEngineError> {
        self.creds_store.clear()?;
        self.data_source.reset_sync_state()?;
        self.set_status(SyncStatus::Disconnected);
        Ok(())
    }

    /// Notifies the worker that local data changed (triggers a debounced push).
    pub fn notify_local_change(&self) {
        self.dirty_notify.notify_one();
    }

    /// Requests an immediate sync cycle.
    pub fn trigger_sync(&self) {
        self.immediate_notify.notify_one();
    }

    /// Signals the background worker loop to exit.
    pub fn shutdown(&self) {
        self.shutdown.store(true, Ordering::Relaxed);
        self.immediate_notify.notify_waiters();
        self.dirty_notify.notify_waiters();
    }

    /// Executes a single full pull + push sync cycle.
    pub async fn sync_once(&self) -> Result<(), SyncEngineError> {
        let Some(creds) = self.creds_store.load_credentials()? else {
            self.set_status(SyncStatus::Disconnected);
            return Err(SyncEngineError::NotConfigured);
        };
        let Some(sync_key) = self.creds_store.load_sync_key()? else {
            self.set_status(SyncStatus::Disconnected);
            return Err(SyncEngineError::NotConfigured);
        };

        self.set_status(SyncStatus::Syncing);

        let client = SyncClient::new(&creds.server_url)?;

        // 1. Pull remote deltas
        loop {
            let since = self.data_source.last_pull_seq()?;
            let pull_resp = client.pull(&creds.token, since, 200).await?;

            if !pull_resp.items.is_empty() {
                let mut decrypted = Vec::with_capacity(pull_resp.items.len());
                for env in &pull_resp.items {
                    let plaintext = if env.deleted {
                        Vec::new()
                    } else {
                        decrypt_payload(&sync_key, &env.id, env.kind, &env.nonce, &env.ciphertext)?
                    };
                    decrypted.push(SyncEntityPayload {
                        id: env.id,
                        kind: env.kind,
                        server_seq: env.seq,
                        updated_at_us: env.updated_at_us,
                        deleted: env.deleted,
                        plaintext,
                    });
                }
                self.data_source.apply_remote(decrypted)?;
                self.data_source.set_last_pull_seq(pull_resp.latest_seq)?;
            }

            if !pull_resp.has_more {
                break;
            }
        }

        // 2. Push local dirty items
        let dirty = self.data_source.collect_dirty(100)?;
        if !dirty.is_empty() {
            let mut envelopes = Vec::with_capacity(dirty.len());
            let mut meta_by_id = Vec::with_capacity(dirty.len());

            for item in dirty {
                let (nonce, ciphertext) = if item.deleted {
                    (String::new(), String::new())
                } else {
                    encrypt_payload(&sync_key, &item.id, item.kind, &item.plaintext)?
                };
                meta_by_id.push((item.id, item.kind, item.updated_at_us, item.deleted));
                envelopes.push(SyncEnvelope {
                    id: item.id,
                    kind: item.kind,
                    seq: item.server_seq,
                    updated_at_us: item.updated_at_us,
                    deleted: item.deleted,
                    nonce,
                    ciphertext,
                });
            }

            let push_resp = client
                .push(
                    &creds.token,
                    &PushRequest {
                        device_id: creds.device_id,
                        items: envelopes,
                    },
                )
                .await?;

            let mut accepted_updates = Vec::with_capacity(push_resp.accepted.len());
            for acc in push_resp.accepted {
                if let Some((_, kind, updated_at_us, deleted)) =
                    meta_by_id.iter().find(|(id, _, _, _)| *id == acc.id)
                {
                    accepted_updates.push((acc.id, *kind, acc.seq, *updated_at_us, *deleted));
                }
            }
            if !accepted_updates.is_empty() {
                self.data_source.mark_pushed(&accepted_updates)?;
            }
            if !push_resp.conflicts.is_empty() {
                warn!(
                    count = push_resp.conflicts.len(),
                    "sync push reported conflicts; next pull will reconcile"
                );
            }
        }

        let ts = now_us();
        self.set_status(SyncStatus::Idle {
            last_sync_us: Some(ts),
        });
        debug!("sync cycle completed");
        Ok(())
    }

    /// Spawns the background `tokio` sync worker task.
    pub fn spawn_worker(self: &Arc<Self>, config: SyncWorkerConfig) -> tokio::task::JoinHandle<()> {
        let engine = Arc::clone(self);
        tokio::spawn(async move {
            let mut current_backoff = config.initial_backoff;

            loop {
                if engine.shutdown.load(Ordering::Relaxed) {
                    info!("sync worker shutting down");
                    break;
                }

                // Wait for immediate trigger, debounced dirty notification, or poll timer.
                tokio::select! {
                    _ = engine.immediate_notify.notified() => {}
                    _ = engine.dirty_notify.notified() => {
                        tokio::time::sleep(config.debounce).await;
                    }
                    _ = tokio::time::sleep(config.poll_interval) => {}
                }

                if engine.shutdown.load(Ordering::Relaxed) {
                    break;
                }

                match engine.sync_once().await {
                    Ok(()) => {
                        current_backoff = config.initial_backoff;
                    }
                    Err(SyncEngineError::NotConfigured) => {
                        current_backoff = config.initial_backoff;
                    }
                    Err(err) => {
                        let secs = current_backoff.as_secs();
                        warn!(error = %err, retry_in_secs = secs, "sync cycle failed");
                        engine.set_status(SyncStatus::Offline {
                            last_error: err.to_string(),
                            retry_in_secs: secs,
                        });
                        tokio::select! {
                            _ = tokio::time::sleep(current_backoff) => {}
                            _ = engine.immediate_notify.notified() => {}
                        }
                        current_backoff = (current_backoff * 2).min(config.max_backoff);
                    }
                }
            }
        })
    }
}

//! HTTP client for communicating with the self-hosted `sync-server`.

use std::time::Duration;

use reqwest::StatusCode;
use serde::Deserialize;
use thiserror::Error;

use crate::protocol::{
    AuthLoginRequest, AuthRegisterRequest, AuthResponse, HealthResponse, PullResponse, PushRequest,
    PushResponse,
};

/// Errors returned by [`SyncClient`].
#[derive(Debug, Error)]
pub enum SyncClientError {
    /// Network or TLS transport error.
    #[error("network error: {0}")]
    Transport(#[from] reqwest::Error),
    /// Server returned a non-success HTTP status code.
    #[error("server returned {status}: {message}")]
    Api {
        /// HTTP status code.
        status: StatusCode,
        /// Server error message.
        message: String,
    },
    /// Invalid server base URL.
    #[error("invalid server URL: {0}")]
    InvalidUrl(String),
}

#[derive(Debug, Deserialize)]
struct ApiErrorPayload {
    error: String,
}

/// Async HTTP client for `sync-server`.
#[derive(Clone)]
pub struct SyncClient {
    base_url: String,
    http: reqwest::Client,
}

impl SyncClient {
    /// Creates a new [`SyncClient`] targeting `base_url` (e.g. `https://lumen.sidharthprabhu.co.in`).
    pub fn new(base_url: impl Into<String>) -> Result<Self, SyncClientError> {
        let raw = base_url.into();
        let trimmed = raw.trim().trim_end_matches('/').to_owned();
        if !trimmed.starts_with("http://") && !trimmed.starts_with("https://") {
            return Err(SyncClientError::InvalidUrl(
                "URL must start with http:// or https://".to_owned(),
            ));
        }

        let http = reqwest::Client::builder()
            .timeout(Duration::from_secs(15))
            .connect_timeout(Duration::from_secs(10))
            .build()?;

        Ok(Self {
            base_url: trimmed,
            http,
        })
    }

    /// Returns the normalized base URL.
    #[must_use]
    pub fn base_url(&self) -> &str {
        &self.base_url
    }

    /// Checks server health (`GET /health`).
    pub async fn health(&self) -> Result<HealthResponse, SyncClientError> {
        let resp = self
            .http
            .get(format!("{}/health", self.base_url))
            .send()
            .await?;
        Self::parse_json(resp).await
    }

    /// Registers a new user and device (`POST /api/v1/auth/register`).
    pub async fn register(
        &self,
        req: &AuthRegisterRequest,
    ) -> Result<AuthResponse, SyncClientError> {
        let resp = self
            .http
            .post(format!("{}/api/v1/auth/register", self.base_url))
            .json(req)
            .send()
            .await?;
        Self::parse_json(resp).await
    }

    /// Logs in an existing user and registers a new device session (`POST /api/v1/auth/login`).
    pub async fn login(&self, req: &AuthLoginRequest) -> Result<AuthResponse, SyncClientError> {
        let resp = self
            .http
            .post(format!("{}/api/v1/auth/login", self.base_url))
            .json(req)
            .send()
            .await?;
        Self::parse_json(resp).await
    }

    /// Pushes a batch of encrypted envelopes (`POST /api/v1/sync/push`).
    pub async fn push(
        &self,
        token: &str,
        req: &PushRequest,
    ) -> Result<PushResponse, SyncClientError> {
        let resp = self
            .http
            .post(format!("{}/api/v1/sync/push", self.base_url))
            .bearer_auth(token)
            .json(req)
            .send()
            .await?;
        Self::parse_json(resp).await
    }

    /// Pulls encrypted envelopes with `seq > since` (`GET /api/v1/sync/pull`).
    pub async fn pull(
        &self,
        token: &str,
        since: u64,
        limit: u64,
    ) -> Result<PullResponse, SyncClientError> {
        let resp = self
            .http
            .get(format!(
                "{}/api/v1/sync/pull?since={since}&limit={limit}",
                self.base_url
            ))
            .bearer_auth(token)
            .send()
            .await?;
        Self::parse_json(resp).await
    }

    async fn parse_json<T: serde::de::DeserializeOwned>(
        resp: reqwest::Response,
    ) -> Result<T, SyncClientError> {
        let status = resp.status();
        if status.is_success() {
            return Ok(resp.json::<T>().await?);
        }
        let body_text = resp.text().await.unwrap_or_default();
        let message = serde_json::from_str::<ApiErrorPayload>(&body_text)
            .map(|p| p.error)
            .unwrap_or(body_text);
        Err(SyncClientError::Api { status, message })
    }
}

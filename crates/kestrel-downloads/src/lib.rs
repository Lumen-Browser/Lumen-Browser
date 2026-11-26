//! Download manager, dangerous-file policy, path sanitization, and quarantine tagging.
#![forbid(unsafe_code)]
#![warn(missing_docs)]

use serde::{Deserialize, Serialize};
use std::collections::HashMap;
use std::path::{Path, PathBuf};

/// Lifecycle state of a download item.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum DownloadState {
    /// Actively downloading.
    InProgress,
    /// Paused by user.
    Paused,
    /// Successfully completed.
    Completed,
    /// Canceled by user.
    Canceled,
    /// Interrupted due to network or disk error.
    Interrupted,
}

/// Risk classification for a downloaded file.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum DangerLevel {
    /// Safe document, image, or media file.
    Safe,
    /// Executable, script, or installer requiring user confirmation before opening.
    Warning,
}

/// Decision for external protocol navigation (`mailto:`, `tel:`, etc.).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ExternalProtocolDecision {
    /// Handled internally by the browser.
    Internal,
    /// Prompt user before launching external OS handler.
    Prompt,
    /// Block dangerous scheme.
    Block,
}

/// Metadata and progress for a single download.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct DownloadRecord {
    /// CEF download ID.
    pub id: u32,
    /// Source URL.
    pub url: String,
    /// Target file path on disk.
    pub target_path: PathBuf,
    /// MIME type if known.
    pub mime_type: String,
    /// Current state.
    pub state: DownloadState,
    /// Bytes received so far.
    pub received_bytes: i64,
    /// Total expected bytes (`<= 0` if unknown).
    pub total_bytes: i64,
    /// Current speed in bytes/sec.
    pub speed_bps: i64,
    /// Danger classification.
    pub danger: DangerLevel,
}

/// Classifies a download's risk based on file extension and MIME type.
pub fn classify_danger(filename: &str, mime_type: &str) -> DangerLevel {
    let ext = Path::new(filename)
        .extension()
        .and_then(|e| e.to_str())
        .map(str::to_ascii_lowercase)
        .unwrap_or_default();

    let dangerous_ext = matches!(
        ext.as_str(),
        "exe"
            | "msi"
            | "bat"
            | "cmd"
            | "ps1"
            | "vbs"
            | "js"
            | "jse"
            | "dmg"
            | "pkg"
            | "app"
            | "command"
            | "sh"
            | "deb"
            | "rpm"
            | "apk"
            | "jar"
    );
    let dangerous_mime = matches!(
        mime_type.to_ascii_lowercase().as_str(),
        "application/x-msdownload"
            | "application/x-apple-diskimage"
            | "application/x-sh"
            | "application/x-executable"
    );

    if dangerous_ext || dangerous_mime {
        DangerLevel::Warning
    } else {
        DangerLevel::Safe
    }
}

/// Classifies how an external URL scheme should be handled.
pub fn classify_external_scheme(scheme: &str) -> ExternalProtocolDecision {
    match scheme.to_ascii_lowercase().as_str() {
        "http" | "https" | "kestrel" | "about" | "blob" | "data" => {
            ExternalProtocolDecision::Internal
        }
        "mailto" | "tel" | "webcal" => ExternalProtocolDecision::Prompt,
        _ => ExternalProtocolDecision::Block,
    }
}

/// Sanitizes a suggested filename and picks a non-colliding path inside `dir`.
pub fn unique_download_path(dir: &Path, suggested_name: &str) -> PathBuf {
    let raw_name = Path::new(suggested_name)
        .file_name()
        .and_then(|n| n.to_str())
        .unwrap_or("download");
    let sanitized: String = raw_name
        .chars()
        .map(|c| {
            if matches!(c, '/' | '\\' | '\0' | ':') {
                '_'
            } else {
                c
            }
        })
        .collect();
    let base_name = if sanitized.is_empty() || sanitized == "." || sanitized == ".." {
        "download".to_string()
    } else {
        sanitized
    };

    let candidate = dir.join(&base_name);
    if !candidate.exists() {
        return candidate;
    }

    let path = Path::new(&base_name);
    let stem = path
        .file_stem()
        .and_then(|s| s.to_str())
        .unwrap_or("download");
    let ext = path.extension().and_then(|e| e.to_str());

    for idx in 1..10_000 {
        let numbered = match ext {
            Some(e) => format!("{stem} ({idx}).{e}"),
            None => format!("{stem} ({idx})"),
        };
        let p = dir.join(numbered);
        if !p.exists() {
            return p;
        }
    }
    dir.join(format!("{stem}_{}", uuid::Uuid::new_v4()))
}

/// Applies OS download quarantine / Mark-of-the-Web metadata to a completed file.
pub fn apply_quarantine_metadata(path: &Path, _source_url: &str) {
    #[cfg(target_os = "macos")]
    {
        let value = format!(
            "0081;{:08x};Kestrel;",
            std::time::SystemTime::now()
                .duration_since(std::time::UNIX_EPOCH)
                .map(|d| d.as_secs())
                .unwrap_or(0)
        );
        let _ = std::process::Command::new("xattr")
            .arg("-w")
            .arg("com.apple.quarantine")
            .arg(value)
            .arg(path)
            .status();
    }
    #[cfg(not(target_os = "macos"))]
    let _ = path;
}

/// In-memory download manager tracking active and completed downloads.
#[derive(Debug, Default)]
pub struct DownloadManager {
    downloads: HashMap<u32, DownloadRecord>,
}

impl DownloadManager {
    /// Creates an empty [`DownloadManager`].
    pub fn new() -> Self {
        Self::default()
    }

    /// Inserts or updates a download record.
    pub fn upsert(&mut self, record: DownloadRecord) {
        self.downloads.insert(record.id, record);
    }

    /// Returns a download record by ID.
    pub fn get(&self, id: u32) -> Option<&DownloadRecord> {
        self.downloads.get(&id)
    }

    /// Lists all downloads ordered by ID descending (newest first).
    pub fn list(&self) -> Vec<&DownloadRecord> {
        let mut items: Vec<_> = self.downloads.values().collect();
        items.sort_by_key(|b| std::cmp::Reverse(b.id));
        items
    }

    /// Removes completed/canceled/interrupted downloads from the list.
    pub fn clear_finished(&mut self) {
        self.downloads
            .retain(|_, r| matches!(r.state, DownloadState::InProgress | DownloadState::Paused));
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn classifies_dangerous_extensions_and_mimes() {
        assert_eq!(classify_danger("installer.dmg", ""), DangerLevel::Warning);
        assert_eq!(classify_danger("setup.EXE", ""), DangerLevel::Warning);
        assert_eq!(
            classify_danger("report.pdf", "application/pdf"),
            DangerLevel::Safe
        );
    }

    #[test]
    fn sanitizes_traversal_and_deduplicates_paths() {
        let dir = std::env::temp_dir().join("kestrel_dl_test");
        let _ = std::fs::create_dir_all(&dir);
        let safe = unique_download_path(&dir, "../../evil:file.txt");
        assert_eq!(safe.parent(), Some(dir.as_path()));
        assert_eq!(safe.file_name().unwrap().to_str().unwrap(), "evil_file.txt");
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[test]
    fn external_protocol_policy_blocks_unknown_schemes() {
        assert_eq!(
            classify_external_scheme("https"),
            ExternalProtocolDecision::Internal
        );
        assert_eq!(
            classify_external_scheme("mailto"),
            ExternalProtocolDecision::Prompt
        );
        assert_eq!(
            classify_external_scheme("javascript"),
            ExternalProtocolDecision::Block
        );
    }
}

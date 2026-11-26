//! Omnibox input classification, URL normalization, and search query routing.
#![forbid(unsafe_code)]
#![warn(missing_docs)]

use serde::{Deserialize, Serialize};
use std::net::IpAddr;
use url::Url;

/// Classified result of user input in the omnibox.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub enum OmniboxInput {
    /// Direct navigation to a parsed URL.
    Url(Url),
    /// Web search query using the default search engine.
    Search {
        /// Search query text.
        query: String,
    },
    /// Scoped keyword search (e.g. `@bookmarks foo`, `@history bar`, `@tabs baz`).
    Keyword {
        /// Keyword prefix without `@`.
        keyword: String,
        /// Remaining query text.
        query: String,
    },
}

/// Default search engine URL template (`{query}` placeholder).
pub const DEFAULT_SEARCH_TEMPLATE: &str = "https://duckduckgo.com/?q={query}";

/// Classifies raw omnibox text into a URL, keyword search, or web search.
pub fn classify_input(raw: &str) -> OmniboxInput {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return OmniboxInput::Search {
            query: String::new(),
        };
    }

    // Keyword prefix: `@bookmarks <q>`, `@history <q>`, `@tabs <q>`
    if let Some(rest) = trimmed.strip_prefix('@') {
        if let Some((kw, q)) = rest.split_once(char::is_whitespace) {
            let kw_lower = kw.to_ascii_lowercase();
            if matches!(kw_lower.as_str(), "bookmarks" | "history" | "tabs") {
                return OmniboxInput::Keyword {
                    keyword: kw_lower,
                    query: q.trim().to_string(),
                };
            }
        }
    }

    // Any whitespace outside a valid scheme URL is treated as a search query.
    if trimmed.contains(char::is_whitespace) {
        return OmniboxInput::Search {
            query: trimmed.to_string(),
        };
    }

    // Explicit scheme (`https://...`, `http://...`, `kestrel://...`, `about:...`, `file://...`)
    if let Some((scheme, _)) = trimmed.split_once("://") {
        if is_valid_scheme(scheme) {
            if let Ok(url) = Url::parse(trimmed) {
                return OmniboxInput::Url(url);
            }
        }
    }
    if trimmed.starts_with("about:") {
        if let Ok(url) = Url::parse(trimmed) {
            return OmniboxInput::Url(url);
        }
    }

    // `localhost` or `localhost:port/...` -> http://
    if is_localhost(trimmed) {
        if let Ok(url) = Url::parse(&format!("http://{trimmed}")) {
            return OmniboxInput::Url(url);
        }
    }

    // IPv4 / bracketed IPv6 (with optional :port) -> http://
    if is_ip_host(trimmed) {
        if let Ok(url) = Url::parse(&format!("http://{trimmed}")) {
            return OmniboxInput::Url(url);
        }
    }

    // `host:port` (e.g. `myserver:8080/path`) -> http://
    if has_valid_host_port(trimmed) {
        if let Ok(url) = Url::parse(&format!("http://{trimmed}")) {
            return OmniboxInput::Url(url);
        }
    }

    // Domain-like (`example.com`, `sub.domain.org/path`) -> https://
    if looks_like_domain(trimmed) {
        if let Ok(url) = Url::parse(&format!("https://{trimmed}")) {
            return OmniboxInput::Url(url);
        }
    }

    OmniboxInput::Search {
        query: trimmed.to_string(),
    }
}

/// Converts an [`OmniboxInput`] into a concrete navigation [`Url`].
pub fn resolve_to_url(input: &OmniboxInput, search_template: &str) -> Url {
    match input {
        OmniboxInput::Url(url) => url.clone(),
        OmniboxInput::Search { query } => {
            if query.is_empty() {
                return Url::parse("kestrel://newtab").expect("static URL");
            }
            let encoded: String = url::form_urlencoded::byte_serialize(query.as_bytes()).collect();
            let target = search_template.replace("{query}", &encoded);
            Url::parse(&target).unwrap_or_else(|_| Url::parse("kestrel://newtab").expect("static"))
        }
        OmniboxInput::Keyword { keyword, query } => {
            let encoded: String = url::form_urlencoded::byte_serialize(query.as_bytes()).collect();
            Url::parse(&format!("kestrel://{keyword}?q={encoded}"))
                .unwrap_or_else(|_| Url::parse("kestrel://newtab").expect("static"))
        }
    }
}

fn is_valid_scheme(s: &str) -> bool {
    !s.is_empty()
        && s.bytes()
            .all(|b| b.is_ascii_alphanumeric() || matches!(b, b'+' | b'-' | b'.'))
}

fn is_localhost(s: &str) -> bool {
    let host_port = s.split('/').next().unwrap_or(s);
    let host = host_port.split(':').next().unwrap_or(host_port);
    host.eq_ignore_ascii_case("localhost")
}

fn is_ip_host(s: &str) -> bool {
    let host_port = s.split('/').next().unwrap_or(s);
    if host_port.starts_with('[') {
        if let Some(end) = host_port.find(']') {
            return host_port[1..end].parse::<IpAddr>().is_ok();
        }
        return false;
    }
    let host = host_port.split(':').next().unwrap_or(host_port);
    host.parse::<IpAddr>().is_ok()
}

fn has_valid_host_port(s: &str) -> bool {
    let host_port = s.split('/').next().unwrap_or(s);
    if let Some((host, port)) = host_port.rsplit_once(':') {
        !host.is_empty()
            && !port.is_empty()
            && port.parse::<u16>().is_ok()
            && host
                .bytes()
                .all(|b| b.is_ascii_alphanumeric() || matches!(b, b'-' | b'.'))
    } else {
        false
    }
}

fn looks_like_domain(s: &str) -> bool {
    let host_path = s.split('?').next().unwrap_or(s);
    let host = host_path.split('/').next().unwrap_or(host_path);
    if !host.contains('.') || host.starts_with('.') || host.ends_with('.') {
        return false;
    }
    let Some(tld) = host.rsplit('.').next() else {
        return false;
    };
    tld.len() >= 2
        && tld.bytes().all(|b| b.is_ascii_alphabetic())
        && host
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || matches!(b, b'-' | b'.'))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn classifies_explicit_urls_and_internal_pages() {
        assert!(matches!(
            classify_input("https://example.com/path"),
            OmniboxInput::Url(u) if u.as_str() == "https://example.com/path"
        ));
        assert!(matches!(
            classify_input("kestrel://settings"),
            OmniboxInput::Url(u) if u.scheme() == "kestrel"
        ));
        assert!(matches!(
            classify_input("about:blank"),
            OmniboxInput::Url(u) if u.as_str() == "about:blank"
        ));
    }

    #[test]
    fn classifies_localhost_ips_and_ports() {
        assert!(matches!(
            classify_input("localhost:3000/api"),
            OmniboxInput::Url(u) if u.as_str() == "http://localhost:3000/api"
        ));
        assert!(matches!(
            classify_input("127.0.0.1:8080"),
            OmniboxInput::Url(u) if u.as_str() == "http://127.0.0.1:8080/"
        ));
        assert!(matches!(
            classify_input("[::1]:8000"),
            OmniboxInput::Url(u) if u.as_str() == "http://[::1]:8000/"
        ));
        assert!(matches!(
            classify_input("mybox:9000"),
            OmniboxInput::Url(u) if u.as_str() == "http://mybox:9000/"
        ));
    }

    #[test]
    fn classifies_domains_vs_searches_and_keywords() {
        assert!(matches!(
            classify_input("rust-lang.org"),
            OmniboxInput::Url(u) if u.as_str() == "https://rust-lang.org/"
        ));
        assert_eq!(
            classify_input("rust lang book"),
            OmniboxInput::Search {
                query: "rust lang book".to_string()
            }
        );
        assert_eq!(
            classify_input("@bookmarks rust"),
            OmniboxInput::Keyword {
                keyword: "bookmarks".to_string(),
                query: "rust".to_string()
            }
        );
        let resolved = resolve_to_url(&classify_input("hello world"), DEFAULT_SEARCH_TEMPLATE);
        assert_eq!(resolved.as_str(), "https://duckduckgo.com/?q=hello+world");
    }
}

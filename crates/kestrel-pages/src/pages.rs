//! Embedded HTML/CSS/JS rendering for `kestrel://` internal pages and safe error pages.

/// HTTP-like response produced for a `kestrel://` request.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PageResponse {
    /// Status code (`200` or `404`).
    pub status: u16,
    /// MIME type (`text/html`, `text/css`, etc.).
    pub mime_type: &'static str,
    /// Strict Content-Security-Policy header value.
    pub csp: &'static str,
    /// UTF-8 body bytes.
    pub body: Vec<u8>,
}

/// Strict CSP applied to all `kestrel://` pages.
pub const INTERNAL_CSP: &str =
    "default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; object-src 'none'; base-uri 'none';";

/// Categories of browser network/navigation errors.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ErrorKind {
    /// DNS resolution failed.
    DnsFailed,
    /// Device is offline.
    Offline,
    /// TCP connection refused.
    ConnectionRefused,
    /// Connection timed out.
    TimedOut,
    /// TLS certificate error.
    SslError,
    /// Renderer process crashed.
    Crashed,
    /// Blocked by policy or Safe Browsing.
    Blocked,
    /// Generic load failure.
    Other,
}

/// Escapes HTML special characters so untrusted URLs/error text cannot inject scripts.
pub fn escape_html(input: &str) -> String {
    let mut out = String::with_capacity(input.len());
    for ch in input.chars() {
        match ch {
            '&' => out.push_str("&amp;"),
            '<' => out.push_str("&lt;"),
            '>' => out.push_str("&gt;"),
            '"' => out.push_str("&quot;"),
            '\'' => out.push_str("&#x27;"),
            _ => out.push(ch),
        }
    }
    out
}

/// Renders an internal `kestrel://<host>` page from embedded assets.
pub fn render_internal_page(host: &str) -> PageResponse {
    if host == "chrome" {
        return PageResponse {
            status: 200,
            mime_type: "text/html",
            csp: INTERNAL_CSP,
            body: crate::chrome::render_chrome_html().as_bytes().to_vec(),
        };
    }
    if host == "popover" {
        return PageResponse {
            status: 200,
            mime_type: "text/html",
            csp: INTERNAL_CSP,
            body: crate::popover::render_popover_html().as_bytes().to_vec(),
        };
    }
    if host == "settings" {
        return PageResponse {
            status: 200,
            mime_type: "text/html",
            csp: INTERNAL_CSP,
            body: crate::settings::render_settings_html().as_bytes().to_vec(),
        };
    }
    let (status, title, heading, body_html) = match host {
        "newtab" => (
            200,
            "New Tab",
            "Kestrel Browser",
            r#"
            <p class="subtitle">Fast, private, Rust-powered browsing on Chromium.</p>
            <form class="search" onsubmit="event.preventDefault(); const q = document.getElementById('q').value.trim(); if (q) window.location.href = q.includes('.') && !q.includes(' ') ? 'https://' + q : 'https://duckduckgo.com/?q=' + encodeURIComponent(q);">
              <input id="q" type="text" placeholder="Search the web or enter URL..." autofocus />
              <button type="submit">Go</button>
            </form>
            <div class="grid">
              <a class="card" href="https://example.com">Example.com</a>
              <a class="card" href="https://www.rust-lang.org">Rust Lang</a>
              <a class="card" href="kestrel://settings">Settings</a>
              <a class="card" href="kestrel://version">Version</a>
            </div>
            "#,
        ),
        "version" => (
            200,
            "About Kestrel",
            "Kestrel Version",
            r#"
            <table class="kv">
              <tr><td>Browser</td><td>Kestrel 0.1.0</td></tr>
              <tr><td>Engine</td><td>Chromium 156 (Direct Embedder)</td></tr>
              <tr><td>Language</td><td>Rust (stable)</td></tr>
              <tr><td>Internal Scheme</td><td><code>kestrel://</code></td></tr>
            </table>
            "#,
        ),
        "settings" => (
            200,
            "Settings",
            "Settings",
            r#"
            <section class="panel">
              <h2>Profiles</h2>
              <div id="profiles-list" class="list"></div>
              <div class="row">
                <input id="new-profile-name" type="text" placeholder="New profile name..." />
                <button onclick="const n = document.getElementById('new-profile-name').value.trim() || 'Work'; ipc('profiles.create', { name: n });">Create Profile</button>
                <button onclick="ipc('profiles.incognito', {})">New Incognito Window</button>
              </div>
            </section>
            <section class="panel">
              <h2>Privacy &amp; Data</h2>
              <label><input type="checkbox" checked disabled /> Block unrequested popups</label>
              <label><input type="checkbox" checked disabled /> Sandbox &amp; Site Isolation enabled</label>
              <div class="row">
                <button onclick="ipc('settings.clear_data', { history: true, favicons: true, site_settings: false })">Clear History &amp; Favicons</button>
                <button onclick="ipc('settings.clear_data', { history: true, favicons: true, site_settings: true })">Clear All Site Data</button>
              </div>
              <p id="clear-status" class="detail"></p>
            </section>
            <section class="panel">
              <h2>Saved Passwords</h2>
              <div id="logins-list" class="list"></div>
            </section>
            <section class="panel">
              <h2>Search</h2>
              <p>Default search engine: DuckDuckGo (<code>https://duckduckgo.com/?q={query}</code>)</p>
            </section>
            <script>
              function ipc(method, params) { console.debug('__KESTREL_IPC__:' + JSON.stringify({ method, params })); }
              window.__kestrelPageData = (data) => {
                if (data.cleared) document.getElementById('clear-status').textContent = 'Browsing data cleared.';
                const el = document.getElementById('profiles-list');
                if (data.profiles) {
                  el.innerHTML = data.profiles.map(p => `<div class="item"><span>${p.name} (${p.kind})</span><button onclick="ipc('profiles.switch',{profile_id:'${p.id}'})">Open Window</button></div>`).join('');
                }
                const loginsEl = document.getElementById('logins-list');
                if (loginsEl && Array.isArray(data.logins)) {
                  loginsEl.replaceChildren();
                  if (data.logins.length === 0) {
                    const empty = document.createElement('p');
                    empty.className = 'detail';
                    empty.textContent = 'No saved passwords yet.';
                    loginsEl.appendChild(empty);
                  } else {
                    for (const l of data.logins) {
                      const row = document.createElement('div');
                      row.className = 'item';
                      const info = document.createElement('span');
                      info.textContent = l.origin + ' — ' + l.username;
                      const del = document.createElement('button');
                      del.textContent = 'Delete';
                      del.onclick = () => ipc('passwords.delete', { id: l.id });
                      row.append(info, del);
                      loginsEl.appendChild(row);
                    }
                  }
                }
              };
            </script>
            "#,
        ),
        "history" => (
            200,
            "History",
            "History",
            r#"
            <div class="row">
              <input id="q" type="text" placeholder="Search history..." oninput="ipc('history.query', { query: this.value })" />
              <button onclick="ipc('history.clear', {})">Clear All History</button>
            </div>
            <div id="list" class="list"></div>
            <script>
              function ipc(method, params) { console.debug('__KESTREL_IPC__:' + JSON.stringify({ method, params })); }
              window.__kestrelPageData = (data) => {
                const list = document.getElementById('list');
                const items = data.history || [];
                list.innerHTML = items.length ? '' : '<p class="detail">No history entries.</p>';
                for (const h of items) {
                  const row = document.createElement('div');
                  row.className = 'item';
                  const a = document.createElement('a');
                  a.href = h.url;
                  a.textContent = (h.title || h.url) + ' — ' + h.url;
                  row.appendChild(a);
                  list.appendChild(row);
                }
              };
            </script>
            "#,
        ),
        "bookmarks" => (
            200,
            "Bookmarks",
            "Bookmarks",
            r#"
            <div class="row">
              <input id="bm-title" type="text" placeholder="Title" />
              <input id="bm-url" type="text" placeholder="https://..." />
              <button onclick="const t=document.getElementById('bm-title').value.trim(), u=document.getElementById('bm-url').value.trim(); if(u) ipc('bookmarks.add',{title:t||u,url:u});">Add</button>
            </div>
            <div id="list" class="list"></div>
            <script>
              function ipc(method, params) { console.debug('__KESTREL_IPC__:' + JSON.stringify({ method, params })); }
              window.__kestrelPageData = (data) => {
                const list = document.getElementById('list');
                const items = data.bookmarks || [];
                list.innerHTML = items.length ? '' : '<p class="detail">No bookmarks saved yet.</p>';
                for (const b of items) {
                  const row = document.createElement('div');
                  row.className = 'item';
                  const a = document.createElement('a');
                  a.href = b.url || '#';
                  a.textContent = b.title + (b.url ? ' — ' + b.url : '');
                  const del = document.createElement('button');
                  del.textContent = 'Delete';
                  del.onclick = () => ipc('bookmarks.delete', { id: b.id });
                  row.appendChild(a);
                  row.appendChild(del);
                  list.appendChild(row);
                }
              };
            </script>
            "#,
        ),
        "downloads" => (
            200,
            "Downloads",
            "Downloads",
            r#"
            <div id="list" class="list"></div>
            <script>
              window.__kestrelPageData = (data) => {
                const list = document.getElementById('list');
                const items = data.downloads || [];
                list.innerHTML = items.length ? '' : '<p class="detail">No downloads yet.</p>';
                for (const d of items) {
                  const row = document.createElement('div');
                  row.className = 'item';
                  row.textContent = `${d.target_path} — ${d.state} (${d.received_bytes} bytes)`;
                  list.appendChild(row);
                }
              };
            </script>
            "#,
        ),
        _ => {
            let safe_host = escape_html(host);
            let html = format!(
                r#"<!DOCTYPE html><html lang="en"><head><meta charset="utf-8"><title>404 - Kestrel</title><style>{BASE_CSS}</style></head><body><main><h1>Page Not Found</h1><p>Unknown internal page: <code>kestrel://{safe_host}</code></p><p><a href="kestrel://newtab">Return to New Tab</a></p></main></body></html>"#
            );
            return PageResponse {
                status: 404,
                mime_type: "text/html",
                csp: INTERNAL_CSP,
                body: html.into_bytes(),
            };
        }
    };

    let html = format!(
        r#"<!DOCTYPE html><html lang="en"><head><meta charset="utf-8"><title>{title} — Kestrel</title><style>{BASE_CSS}</style></head><body><main><h1>{heading}</h1>{body_html}</main></body></html>"#
    );

    PageResponse {
        status,
        mime_type: "text/html",
        csp: INTERNAL_CSP,
        body: html.into_bytes(),
    }
}

/// Renders an error/interstitial page with escaped untrusted strings.
pub fn render_error_page(kind: ErrorKind, failed_url: &str, detail: &str) -> PageResponse {
    let (title, summary) = match kind {
        ErrorKind::DnsFailed => (
            "Site Not Found",
            "The server's DNS address could not be found.",
        ),
        ErrorKind::Offline => ("No Internet", "You appear to be offline."),
        ErrorKind::ConnectionRefused => {
            ("Connection Refused", "The server refused the connection.")
        }
        ErrorKind::TimedOut => (
            "Connection Timed Out",
            "The server took too long to respond.",
        ),
        ErrorKind::SslError => (
            "Your Connection Is Not Private",
            "TLS certificate verification failed.",
        ),
        ErrorKind::Crashed => (
            "Aw, Snap!",
            "Something went wrong while displaying this webpage.",
        ),
        ErrorKind::Blocked => (
            "Page Blocked",
            "This page was blocked by browser security policy.",
        ),
        ErrorKind::Other => (
            "Page Failed to Load",
            "An unexpected network error occurred.",
        ),
    };

    let safe_url = escape_html(failed_url);
    let safe_detail = escape_html(detail);
    let html = format!(
        r#"<!DOCTYPE html><html lang="en"><head><meta charset="utf-8"><title>{title}</title><style>{BASE_CSS}</style></head><body><main><h1>{title}</h1><p>{summary}</p><p>URL: <code>{safe_url}</code></p><p class="detail">{safe_detail}</p><button onclick="window.location.reload()">Reload</button></main></body></html>"#
    );

    PageResponse {
        status: 200,
        mime_type: "text/html",
        csp: INTERNAL_CSP,
        body: html.into_bytes(),
    }
}

const BASE_CSS: &str = r#"
:root { color-scheme: light dark; font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", sans-serif; }
body { margin: 0; padding: 48px 24px; background: #0f1115; color: #e6e8ec; }
@media (prefers-color-scheme: light) { body { background: #f6f7f9; color: #1a1d24; } .card, .panel { background: #ffffff; border-color: #dde1e8; } }
main { max-width: 720px; margin: 0 auto; }
h1 { font-size: 28px; margin-bottom: 8px; }
.subtitle { opacity: 0.75; margin-bottom: 24px; }
.search { display: flex; gap: 8px; margin-bottom: 28px; }
.search input { flex: 1; padding: 12px 14px; border-radius: 10px; border: 1px solid #3a404d; background: transparent; color: inherit; font-size: 15px; }
.search button, main > button { padding: 10px 18px; border-radius: 10px; border: none; background: #3b82f6; color: #fff; font-weight: 600; cursor: pointer; }
.grid { display: grid; grid-template-columns: repeat(auto-fill, minmax(150px, 1fr)); gap: 12px; }
.card, .panel { display: block; padding: 16px; border-radius: 12px; background: #181b22; border: 1px solid #2a2f3a; color: inherit; text-decoration: none; margin-bottom: 12px; }
.card:hover { border-color: #3b82f6; }
.kv { width: 100%; border-collapse: collapse; }
.kv td { padding: 8px 12px; border-bottom: 1px solid #2a2f3a; }
label { display: block; margin: 8px 0; }
.detail { opacity: 0.7; font-size: 13px; }
.row { display: flex; gap: 8px; margin: 12px 0; flex-wrap: wrap; }
.row input { flex: 1; min-width: 160px; padding: 8px 12px; border-radius: 8px; border: 1px solid #3a404d; background: transparent; color: inherit; }
.row button, .item button { padding: 8px 14px; border-radius: 8px; border: none; background: #3b82f6; color: #fff; font-weight: 600; cursor: pointer; }
.list { display: flex; flex-direction: column; gap: 8px; margin-top: 12px; }
.item { display: flex; align-items: center; justify-content: space-between; gap: 12px; padding: 10px 14px; border-radius: 10px; background: #181b22; border: 1px solid #2a2f3a; }
.item a { color: inherit; text-decoration: none; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
@media (prefers-color-scheme: light) { .item { background: #ffffff; border-color: #dde1e8; } }
"#;

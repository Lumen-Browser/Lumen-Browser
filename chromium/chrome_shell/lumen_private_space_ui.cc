// Copyright 2026 Lumen Browser Authors.

#include "chrome/browser/ui/kestrel_shell/lumen_private_space_ui.h"

#include <string>
#include <utility>

#include "base/functional/bind.h"
#include "base/json/json_writer.h"
#include "base/memory/ref_counted_memory.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/kestrel_shell/lumen_private_space_service.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "url/gurl.h"

namespace lumen {

namespace {

constexpr char kPrivateSpaceHtml[] = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>Private Space</title>
<style>
  :root {
    color-scheme: light dark;
    --bg: #f8f9fa;
    --surface: #ffffff;
    --input-bg: #f1f3f4;
    --border: rgba(0, 0, 0, 0.10);
    --text: #202124;
    --muted: #5f6368;
    --accent: #1a73e8;
    --accent-text: #ffffff;
    --tonal-bg: #e8f0fe;
    --tonal-text: #1967d2;
    --danger: #d93025;
    --danger-bg: rgba(217, 48, 37, 0.08);
    --hover: rgba(32, 33, 36, 0.04);
    --switch-off: #bdc1c6;
    --switch-knob: #ffffff;
    --shadow: 0 1px 2px rgba(60, 64, 67, 0.10), 0 1px 3px 1px rgba(60, 64, 67, 0.05);
  }
  @media (prefers-color-scheme: dark) {
    :root {
      --bg: #202124;
      --surface: #292a2d;
      --input-bg: #35363a;
      --border: rgba(255, 255, 255, 0.09);
      --text: #e8eaed;
      --muted: #9aa0a6;
      --accent: #8ab4f8;
      --accent-text: #202124;
      --tonal-bg: rgba(138, 180, 248, 0.15);
      --tonal-text: #8ab4f8;
      --danger: #f28b82;
      --danger-bg: rgba(242, 139, 130, 0.12);
      --hover: rgba(232, 234, 237, 0.05);
      --switch-off: #5f6368;
      --switch-knob: #e8eaed;
      --shadow: 0 1px 3px rgba(0, 0, 0, 0.35);
    }
  }
  * { box-sizing: border-box; }
  body {
    margin: 0;
    padding: 0;
    font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif;
    font-size: 13px;
    line-height: 1.45;
    background: var(--bg);
    color: var(--text);
    -webkit-font-smoothing: antialiased;
  }
  .container {
    max-width: 740px;
    margin: 0 auto;
    padding: 32px 24px 64px;
  }
  .header {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 16px;
    margin-bottom: 28px;
  }
  .header-left {
    display: flex;
    align-items: flex-start;
    gap: 14px;
  }
  .header-icon {
    width: 40px;
    height: 40px;
    border-radius: 12px;
    background: var(--tonal-bg);
    color: var(--tonal-text);
    display: flex;
    align-items: center;
    justify-content: center;
    flex-shrink: 0;
    margin-top: 2px;
  }
  .title {
    font-size: 22px;
    font-weight: 500;
    margin: 0;
    letter-spacing: -0.01em;
  }
  .subtitle {
    font-size: 13px;
    color: var(--muted);
    margin-top: 3px;
  }
  .badge {
    flex-shrink: 0;
    font-size: 12px;
    font-weight: 500;
    padding: 6px 12px;
    border-radius: 9999px;
    background: var(--surface);
    border: 1px solid var(--border);
    color: var(--muted);
    white-space: nowrap;
  }
  .section-title {
    font-size: 13px;
    font-weight: 500;
    color: var(--muted);
    margin: 24px 0 8px 4px;
  }
  .card {
    background: var(--surface);
    border: 1px solid var(--border);
    border-radius: 12px;
    box-shadow: var(--shadow);
    overflow: hidden;
  }
  .row {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 16px;
    padding: 14px 20px;
    min-height: 56px;
    transition: background-color 0.12s;
  }
  .row.site-row:hover {
    background: var(--hover);
  }
  .row + .row {
    border-top: 1px solid var(--border);
  }
  .add-row {
    display: flex;
    align-items: center;
    gap: 10px;
    padding: 16px 20px;
  }
  input[type="text"] {
    height: 36px;
    padding: 0 12px;
    border-radius: 8px;
    border: 1px solid var(--border);
    background: var(--input-bg);
    color: var(--text);
    font-size: 13px;
    outline: none;
    transition: border-color 0.15s, box-shadow 0.15s;
  }
  #siteTitle { flex: 1; min-width: 140px; }
  #siteUrl { flex: 1.5; min-width: 200px; }
  input[type="text"]:focus {
    border-color: var(--accent);
    box-shadow: 0 0 0 2px var(--tonal-bg);
  }
  button {
    height: 32px;
    padding: 0 14px;
    border-radius: 9999px;
    border: 1px solid var(--border);
    background: transparent;
    color: var(--accent);
    font-size: 12px;
    font-weight: 500;
    cursor: pointer;
    white-space: nowrap;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    gap: 6px;
    transition: background-color 0.12s, border-color 0.12s, color 0.12s;
  }
  button:hover:not(:disabled) {
    background: var(--hover);
  }
  button:disabled {
    opacity: 0.35;
    cursor: default;
  }
  button.primary {
    background: var(--accent);
    color: var(--accent-text);
    border-color: transparent;
    padding: 0 16px;
  }
  button.primary:hover:not(:disabled) {
    filter: brightness(1.06);
    background: var(--accent);
  }
  button.tonal {
    background: var(--tonal-bg);
    color: var(--tonal-text);
    border-color: transparent;
  }
  button.tonal:hover:not(:disabled) {
    filter: brightness(1.05);
    background: var(--tonal-bg);
  }
  button.danger-subtle {
    color: var(--muted);
    border-color: transparent;
  }
  button.danger-subtle:hover:not(:disabled) {
    color: var(--danger);
    background: var(--danger-bg);
  }
  button.danger {
    color: var(--danger);
    border-color: var(--border);
  }
  button.danger:hover:not(:disabled) {
    background: var(--danger-bg);
    border-color: transparent;
  }
  button.icon-btn {
    width: 30px;
    height: 30px;
    padding: 0;
    border-color: transparent;
    color: var(--muted);
  }
  button.icon-btn:hover:not(:disabled) {
    color: var(--text);
    background: var(--hover);
  }
  .switch-wrap {
    display: inline-flex;
    align-items: center;
    gap: 8px;
    cursor: pointer;
    font-size: 12px;
    color: var(--muted);
    user-select: none;
    flex-shrink: 0;
  }
  .switch {
    position: relative;
    display: inline-block;
    width: 34px;
    height: 18px;
    flex-shrink: 0;
  }
  .switch input {
    opacity: 0;
    width: 0;
    height: 0;
    position: absolute;
  }
  .slider {
    position: absolute;
    inset: 0;
    background-color: var(--switch-off);
    border-radius: 9999px;
    transition: background-color 0.18s;
  }
  .slider::before {
    content: "";
    position: absolute;
    height: 14px;
    width: 14px;
    left: 2px;
    top: 2px;
    background-color: var(--switch-knob);
    border-radius: 50%;
    transition: transform 0.18s;
    box-shadow: 0 1px 2px rgba(0, 0, 0, 0.25);
  }
  .switch input:checked + .slider {
    background-color: var(--accent);
  }
  .switch input:checked + .slider::before {
    transform: translateX(16px);
    background-color: var(--accent-text);
  }
  .site-info {
    display: flex;
    align-items: center;
    gap: 12px;
    min-width: 0;
    flex: 1;
    cursor: pointer;
  }
  .site-avatar {
    width: 34px;
    height: 34px;
    border-radius: 9px;
    background: var(--tonal-bg);
    color: var(--tonal-text);
    display: flex;
    align-items: center;
    justify-content: center;
    font-weight: 600;
    font-size: 13px;
    flex-shrink: 0;
  }
  .site-text {
    min-width: 0;
    flex: 1;
  }
  .site-title {
    font-weight: 500;
    font-size: 13px;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }
  .site-url {
    font-size: 12px;
    color: var(--muted);
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }
  .site-controls {
    display: flex;
    align-items: center;
    gap: 6px;
    flex-shrink: 0;
  }
  .divider-v {
    width: 1px;
    height: 18px;
    background: var(--border);
    margin: 0 4px;
  }
  .empty-state {
    padding: 32px 20px;
    text-align: center;
    color: var(--muted);
    font-size: 13px;
  }
  .row-label {
    font-weight: 500;
    font-size: 13px;
  }
  .row-sub {
    font-size: 12px;
    color: var(--muted);
    margin-top: 2px;
  }
  .btn-group {
    display: flex;
    align-items: center;
    gap: 8px;
    flex-shrink: 0;
  }
  .toast {
    position: fixed;
    bottom: 20px;
    left: 50%;
    transform: translateX(-50%) translateY(12px);
    background: var(--surface);
    color: var(--text);
    border: 1px solid var(--border);
    box-shadow: var(--shadow);
    padding: 8px 16px;
    border-radius: 9999px;
    font-size: 12px;
    font-weight: 500;
    opacity: 0;
    pointer-events: none;
    transition: opacity 0.18s, transform 0.18s;
  }
  .toast.show {
    opacity: 1;
    transform: translateX(-50%) translateY(0);
  }
</style>
</head>
<body>
  <div class="container">
    <div class="header">
      <div class="header-left">
        <div class="header-icon" aria-hidden="true">
          <svg width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">
            <path d="M12 22s8-4 8-10V5l-8-3-8 3v7c0 6 8 10 8 10z"/>
          </svg>
        </div>
        <div>
          <h1 class="title">Private Space</h1>
          <div class="subtitle">Isolated persistent space for your frequent sites &mdash; cookies, cache, and storage stay separate from regular browsing.</div>
        </div>
      </div>
      <span class="badge" id="storageBadge">0 KB used</span>
    </div>

    <div class="section-title">Add website</div>
    <div class="card">
      <div class="add-row">
        <input id="siteTitle" type="text" placeholder="Label (optional)">
        <input id="siteUrl" type="text" placeholder="https://example.com">
        <label class="switch-wrap">
          <span class="switch">
            <input id="sitePreload" type="checkbox" checked>
            <span class="slider"></span>
          </span>
          <span>Preload</span>
        </label>
        <button class="primary" id="addSiteBtn" type="button">Add site</button>
      </div>
    </div>

    <div class="section-title">Saved websites</div>
    <div class="card" id="siteList">
      <div class="empty-state">No websites in Private Space yet. Add one above for isolated quick access.</div>
    </div>

    <div class="section-title">Storage &amp; cache</div>
    <div class="card">
      <div class="row">
        <div>
          <div class="row-label">Auto-preload saved sites</div>
          <div class="row-sub">Preload &amp; cache selected sites in the isolated partition on startup</div>
        </div>
        <label class="switch-wrap">
          <span class="switch">
            <input id="globalPreload" type="checkbox">
            <span class="slider"></span>
          </span>
        </label>
      </div>
      <div class="row">
        <div>
          <div class="row-label">Isolated partition storage</div>
          <div class="row-sub" id="storageDetail">Calculating isolated partition usage...</div>
        </div>
        <div class="btn-group">
          <button id="preloadAllBtn" type="button">Preload Now</button>
          <button id="clearCacheBtn" type="button">Clear Cache</button>
          <button class="danger" id="clearAllBtn" type="button">Clear All Data</button>
        </div>
      </div>
    </div>
  </div>
  <div class="toast" id="toast"></div>
  <script src="private_space.js"></script>
</body>
</html>)HTML";

constexpr char kPrivateSpaceJs[] = R"JS(
function send(type, payload = {}) {
  chrome.send('lumenPrivateSpace', [{ type, ...payload }]);
}

let toastTimer = null;
function showToast(msg) {
  const el = document.getElementById('toast');
  el.textContent = msg;
  el.classList.add('show');
  if (toastTimer) clearTimeout(toastTimer);
  toastTimer = setTimeout(() => el.classList.remove('show'), 2200);
}

function makeSvgIcon(pathD) {
  const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
  svg.setAttribute('width', '14');
  svg.setAttribute('height', '14');
  svg.setAttribute('viewBox', '0 0 24 24');
  svg.setAttribute('fill', 'none');
  svg.setAttribute('stroke', 'currentColor');
  svg.setAttribute('stroke-width', '2');
  svg.setAttribute('stroke-linecap', 'round');
  svg.setAttribute('stroke-linejoin', 'round');
  const path = document.createElementNS('http://www.w3.org/2000/svg', 'path');
  path.setAttribute('d', pathD);
  svg.appendChild(path);
  return svg;
}

function addSite() {
  const urlEl = document.getElementById('siteUrl');
  const titleEl = document.getElementById('siteTitle');
  const url = urlEl.value.trim();
  if (!url) {
    urlEl.focus();
    return;
  }
  const title = titleEl.value.trim();
  const preload = document.getElementById('sitePreload').checked;
  send('add', { title, url, preload });
  urlEl.value = '';
  titleEl.value = '';
  showToast('Added to Private Space');
}

function formatBytes(b) {
  if (!b || b <= 0) return '0 KB';
  if (b < 1024 * 1024) return Math.round(b / 1024) + ' KB';
  return (b / (1024 * 1024)).toFixed(1) + ' MB';
}

window.__lumenPrivateSpaceUpdate = function(state) {
  document.getElementById('globalPreload').checked = !!state.globalPreload;
  const usage = formatBytes(state.storageBytes || 0);
  document.getElementById('storageBadge').textContent = usage + ' used';
  document.getElementById('storageDetail').textContent =
      'Currently using ' + usage + ' (isolated from regular browsing)';

  const list = document.getElementById('siteList');
  list.replaceChildren();
  const sites = state.sites || [];
  if (sites.length === 0) {
    const empty = document.createElement('div');
    empty.className = 'empty-state';
    empty.textContent =
        'No websites in Private Space yet. Add one above for isolated quick access.';
    list.appendChild(empty);
    return;
  }

  sites.forEach((s, idx) => {
    const row = document.createElement('div');
    row.className = 'row site-row';

    const info = document.createElement('div');
    info.className = 'site-info';
    info.title = 'Open in Private Space';
    info.addEventListener('click', () => send('open', { url: s.url }));

    const avatar = document.createElement('div');
    avatar.className = 'site-avatar';
    const letter = (s.title || s.url || '?').trim().charAt(0).toUpperCase();
    avatar.textContent = letter || '?';

    const text = document.createElement('div');
    text.className = 'site-text';
    const titleDiv = document.createElement('div');
    titleDiv.className = 'site-title';
    titleDiv.textContent = s.title || s.url;
    const urlDiv = document.createElement('div');
    urlDiv.className = 'site-url';
    urlDiv.textContent = s.url;
    text.appendChild(titleDiv);
    text.appendChild(urlDiv);
    info.appendChild(avatar);
    info.appendChild(text);

    const controls = document.createElement('div');
    controls.className = 'site-controls';

    const switchWrap = document.createElement('label');
    switchWrap.className = 'switch-wrap';
    switchWrap.title = 'Preload & cache this site';
    const switchSpan = document.createElement('span');
    switchSpan.className = 'switch';
    const preloadCb = document.createElement('input');
    preloadCb.type = 'checkbox';
    preloadCb.checked = !!s.preload;
    preloadCb.addEventListener('change', (e) => {
      send('set_site_preload', { id: s.id, preload: e.target.checked });
    });
    const slider = document.createElement('span');
    slider.className = 'slider';
    switchSpan.appendChild(preloadCb);
    switchSpan.appendChild(slider);
    const labelSpan = document.createElement('span');
    labelSpan.textContent = 'Preload';
    switchWrap.appendChild(switchSpan);
    switchWrap.appendChild(labelSpan);

    const divider = document.createElement('span');
    divider.className = 'divider-v';

    const upBtn = document.createElement('button');
    upBtn.className = 'icon-btn';
    upBtn.type = 'button';
    upBtn.title = 'Move up';
    upBtn.disabled = idx === 0;
    upBtn.appendChild(makeSvgIcon('M12 19V5M5 12l7-7 7 7'));
    upBtn.addEventListener('click', () => send('move', { id: s.id, delta: -1 }));

    const downBtn = document.createElement('button');
    downBtn.className = 'icon-btn';
    downBtn.type = 'button';
    downBtn.title = 'Move down';
    downBtn.disabled = idx === sites.length - 1;
    downBtn.appendChild(makeSvgIcon('M12 5v14M19 12l-7 7-7-7'));
    downBtn.addEventListener('click', () => send('move', { id: s.id, delta: 1 }));

    const openBtn = document.createElement('button');
    openBtn.className = 'tonal';
    openBtn.type = 'button';
    openBtn.textContent = 'Open';
    openBtn.addEventListener('click', () => send('open', { url: s.url }));

    const removeBtn = document.createElement('button');
    removeBtn.className = 'icon-btn danger-subtle';
    removeBtn.type = 'button';
    removeBtn.title = 'Remove from Private Space';
    removeBtn.appendChild(makeSvgIcon('M18 6L6 18M6 6l12 12'));
    removeBtn.addEventListener('click', () => {
      send('remove', { id: s.id });
      showToast('Removed site');
    });

    controls.appendChild(switchWrap);
    controls.appendChild(divider);
    controls.appendChild(upBtn);
    controls.appendChild(downBtn);
    controls.appendChild(openBtn);
    controls.appendChild(removeBtn);

    row.appendChild(info);
    row.appendChild(controls);
    list.appendChild(row);
  });
};

document.getElementById('addSiteBtn').addEventListener('click', addSite);
document.getElementById('siteUrl').addEventListener('keydown', (e) => {
  if (e.key === 'Enter') addSite();
});
document.getElementById('globalPreload').addEventListener('change', (e) => {
  send('set_global_preload', { enabled: e.target.checked });
});
document.getElementById('preloadAllBtn').addEventListener('click', () => {
  send('preload_all');
  showToast('Preloading saved sites...');
});
document.getElementById('clearCacheBtn').addEventListener('click', () => {
  send('clear_cache');
  showToast('Private Space cache cleared');
});
document.getElementById('clearAllBtn').addEventListener('click', () => {
  send('clear_all');
  showToast('All Private Space data cleared');
});

send('init');
)JS";

bool ShouldHandleRequest(const std::string& path) {
  return path.empty() || path == "index.html" || path == "private_space.js";
}

void HandleRequest(const std::string& path,
                   content::WebUIDataSource::GotDataCallback callback) {
  if (path == "private_space.js") {
    std::move(callback).Run(
        base::MakeRefCounted<base::RefCountedString>(std::string(kPrivateSpaceJs)));
    return;
  }
  std::move(callback).Run(
      base::MakeRefCounted<base::RefCountedString>(std::string(kPrivateSpaceHtml)));
}

}  // namespace

LumenPrivateSpaceUIConfig::LumenPrivateSpaceUIConfig()
    : DefaultWebUIConfig("chrome", kChromePrivateSpaceHost) {}

LumenPrivateSpaceUI::LumenPrivateSpaceUI(content::WebUI* web_ui)
    : content::WebUIController(web_ui) {
  Profile* profile = Profile::FromWebUI(web_ui);
  content::WebUIDataSource* source =
      content::WebUIDataSource::CreateAndAdd(profile, kChromePrivateSpaceHost);
  source->SetRequestFilter(base::BindRepeating(&ShouldHandleRequest),
                           base::BindRepeating(&HandleRequest));
  web_ui->AddMessageHandler(
      std::make_unique<LumenPrivateSpaceMessageHandler>());
}

LumenPrivateSpaceMessageHandler::LumenPrivateSpaceMessageHandler() = default;
LumenPrivateSpaceMessageHandler::~LumenPrivateSpaceMessageHandler() = default;

void LumenPrivateSpaceMessageHandler::RegisterMessages() {
  web_ui()->RegisterMessageCallback(
      "lumenPrivateSpace",
      base::BindRepeating(&LumenPrivateSpaceMessageHandler::HandleAction,
                          base::Unretained(this)));
}

void LumenPrivateSpaceMessageHandler::HandleAction(const base::ListValue& args) {
  if (args.empty() || !args[0].is_dict()) {
    return;
  }
  const base::DictValue& action = args[0].GetDict();
  const std::string* type = action.FindString("type");
  if (!type) {
    return;
  }

  AllowJavascript();
  Profile* profile = Profile::FromWebUI(web_ui());
  if (*type == "init") {
    SendState();
  } else if (*type == "add") {
    const std::string* url = action.FindString("url");
    const std::string* title = action.FindString("title");
    bool preload = action.FindBool("preload").value_or(true);
    if (url) {
      LumenPrivateSpaceService::AddSite(profile, title ? *title : "", *url,
                                        preload);
    }
    SendState();
  } else if (*type == "remove") {
    if (const std::string* id = action.FindString("id")) {
      LumenPrivateSpaceService::RemoveSite(profile, *id);
    }
    SendState();
  } else if (*type == "move") {
    const std::string* id = action.FindString("id");
    std::optional<int> delta = action.FindInt("delta");
    if (id && delta) {
      LumenPrivateSpaceService::MoveSite(profile, *id, *delta);
    }
    SendState();
  } else if (*type == "set_site_preload") {
    const std::string* id = action.FindString("id");
    std::optional<bool> preload = action.FindBool("preload");
    if (id && preload) {
      LumenPrivateSpaceService::SetSitePreload(profile, *id, *preload);
    }
    SendState();
  } else if (*type == "set_global_preload") {
    if (std::optional<bool> enabled = action.FindBool("enabled")) {
      if (profile && profile->GetPrefs()) {
        profile->GetPrefs()->SetBoolean(prefs::kLumenPrivateSpacePreloadEnabled,
                                        *enabled);
      }
    }
    SendState();
  } else if (*type == "preload_all") {
    LumenPrivateSpaceService::PreloadSites(profile);
    SendState();
  } else if (*type == "clear_cache") {
    LumenPrivateSpaceService::ClearCache(
        profile, base::BindOnce(&LumenPrivateSpaceMessageHandler::SendState,
                                weak_factory_.GetWeakPtr()));
  } else if (*type == "clear_all") {
    LumenPrivateSpaceService::ClearAllData(
        profile, base::BindOnce(&LumenPrivateSpaceMessageHandler::SendState,
                                weak_factory_.GetWeakPtr()));
  } else if (*type == "open") {
    if (const std::string* url = action.FindString("url")) {
      BrowserWindowInterface* bwi =
          GlobalBrowserCollection::GetInstance()->FindBrowserWithTab(
              web_ui()->GetWebContents());
      if (!bwi) {
        bwi = GetLastActiveBrowserWindowInterfaceWithAnyProfile();
      }
      LumenPrivateSpaceService::OpenUrlInPrivateSpace(bwi, GURL(*url));
    }
  }
}

void LumenPrivateSpaceMessageHandler::SendState() {
  Profile* profile = Profile::FromWebUI(web_ui());
  LumenPrivateSpaceService::GetStorageUsageBytes(
      profile, base::BindOnce(&LumenPrivateSpaceMessageHandler::OnStorageUsage,
                              weak_factory_.GetWeakPtr()));
}

void LumenPrivateSpaceMessageHandler::OnStorageUsage(int64_t bytes) {
  if (!IsJavascriptAllowed()) {
    return;
  }
  Profile* profile = Profile::FromWebUI(web_ui());
  base::DictValue state;
  state.Set("sites", LumenPrivateSpaceService::GetSitesAsValue(profile));
  state.Set("storageBytes", static_cast<double>(bytes));
  state.Set("globalPreload",
            profile && profile->GetPrefs() &&
                profile->GetPrefs()->GetBoolean(
                    prefs::kLumenPrivateSpacePreloadEnabled));

  CallJavascriptFunction("window.__lumenPrivateSpaceUpdate",
                         base::Value(std::move(state)));
}

}  // namespace lumen

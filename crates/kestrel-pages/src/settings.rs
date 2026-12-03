//! Full Chrome-style `kestrel://settings` internal page.
//!
//! Uses only TrustedHTML-safe DOM APIs (`createElement`, `createElementNS`,
//! `textContent`, `replaceChildren`) with zero `innerHTML`.

/// Returns the full HTML document for `kestrel://settings`.
pub fn render_settings_html() -> &'static str {
    r#"<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8" />
<meta name="viewport" content="width=device-width, initial-scale=1" />
<title>Settings — Kestrel</title>
<style>
  :root {
    --bg: #f6f7fb;
    --surface: #ffffff;
    --surface-2: #f1eff8;
    --hover: #ece8f7;
    --border: rgba(109, 40, 217, 0.14);
    --text: #1b1726;
    --text-muted: #655d7a;
    --accent: #7c3aed;
    --accent-soft: rgba(124, 58, 237, 0.12);
    --danger: #dc2626;
    --green: #16a34a;
    --shadow: 0 1px 3px rgba(20, 14, 40, 0.08);
  }
  @media (prefers-color-scheme: dark) {
    :root {
      --bg: #14121b;
      --surface: #1e1b26;
      --surface-2: #272233;
      --hover: #312a40;
      --border: rgba(196, 181, 253, 0.14);
      --text: #f3effa;
      --text-muted: #a69bb9;
      --accent: #a78bfa;
      --accent-soft: rgba(167, 139, 250, 0.16);
      --danger: #f87171;
      --green: #34d399;
      --shadow: 0 1px 4px rgba(0, 0, 0, 0.35);
    }
  }
  html.dark {
    --bg: #14121b;
    --surface: #1e1b26;
    --surface-2: #272233;
    --hover: #312a40;
    --border: rgba(196, 181, 253, 0.14);
    --text: #f3effa;
    --text-muted: #a69bb9;
    --accent: #a78bfa;
    --accent-soft: rgba(167, 139, 250, 0.16);
    --danger: #f87171;
    --green: #34d399;
    --shadow: 0 1px 4px rgba(0, 0, 0, 0.35);
  }
  html.light {
    --bg: #f6f7fb;
    --surface: #ffffff;
    --surface-2: #f1eff8;
    --hover: #ece8f7;
    --border: rgba(109, 40, 217, 0.14);
    --text: #1b1726;
    --text-muted: #655d7a;
    --accent: #7c3aed;
    --accent-soft: rgba(124, 58, 237, 0.12);
    --danger: #dc2626;
    --green: #16a34a;
    --shadow: 0 1px 3px rgba(20, 14, 40, 0.08);
  }
  * { box-sizing: border-box; margin: 0; padding: 0; }
  body {
    font-family: -apple-system, BlinkMacSystemFont, "SF Pro Text", "Segoe UI", system-ui, sans-serif;
    font-size: 13.5px;
    line-height: 1.45;
    background: var(--bg);
    color: var(--text);
    min-height: 100vh;
    display: flex;
    flex-direction: column;
  }
  .topbar {
    position: sticky;
    top: 0;
    z-index: 20;
    height: 58px;
    background: var(--surface);
    border-bottom: 1px solid var(--border);
    display: flex;
    align-items: center;
    padding: 0 24px;
    gap: 24px;
  }
  .brand {
    width: 224px;
    display: flex;
    align-items: center;
    gap: 10px;
    font-size: 16px;
    font-weight: 650;
    flex-shrink: 0;
  }
  .brand-dot {
    width: 26px;
    height: 26px;
    border-radius: 8px;
    background: var(--accent);
    color: #fff;
    display: flex;
    align-items: center;
    justify-content: center;
    font-size: 14px;
    font-weight: 700;
  }
  .search-wrap {
    flex: 1;
    max-width: 660px;
    margin: 0 auto;
    position: relative;
  }
  .search-input {
    width: 100%;
    height: 38px;
    padding: 0 14px 0 38px;
    border-radius: 999px;
    border: 1px solid var(--border);
    background: var(--surface-2);
    color: var(--text);
    font: inherit;
    outline: none;
  }
  .search-input:focus {
    border-color: var(--accent);
    background: var(--surface);
  }
  .search-icon {
    position: absolute;
    left: 13px;
    top: 50%;
    transform: translateY(-50%);
    color: var(--text-muted);
    pointer-events: none;
    display: flex;
  }
  .layout {
    display: flex;
    flex: 1;
    max-width: 1200px;
    width: 100%;
    margin: 0 auto;
    padding: 20px 24px 48px;
    gap: 28px;
  }
  .sidebar {
    width: 224px;
    flex-shrink: 0;
    position: sticky;
    top: 78px;
    align-self: flex-start;
    display: flex;
    flex-direction: column;
    gap: 2px;
  }
  .nav-item {
    display: flex;
    align-items: center;
    gap: 11px;
    padding: 9px 14px;
    border-radius: 999px;
    border: none;
    background: transparent;
    color: var(--text-muted);
    font: inherit;
    font-weight: 500;
    cursor: pointer;
    text-align: left;
    transition: background 0.12s, color 0.12s;
  }
  .nav-item:hover { background: var(--hover); color: var(--text); }
  .nav-item.active {
    background: var(--accent-soft);
    color: var(--accent);
    font-weight: 600;
  }
  .content {
    flex: 1;
    min-width: 0;
    max-width: 720px;
    display: flex;
    flex-direction: column;
    gap: 24px;
  }
  .section-group {
    display: flex;
    flex-direction: column;
    gap: 8px;
  }
  .section-group.hidden { display: none; }
  .section-title {
    font-size: 14px;
    font-weight: 600;
    color: var(--text);
    padding: 0 4px 2px;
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
    padding: 13px 18px;
    border-bottom: 1px solid var(--border);
  }
  .row:last-child { border-bottom: none; }
  .row.hidden { display: none; }
  .row-col {
    flex-direction: column;
    align-items: stretch;
    gap: 10px;
  }
  .row-info { flex: 1; min-width: 0; }
  .row-title { font-weight: 500; font-size: 13.5px; }
  .row-desc { font-size: 12px; color: var(--text-muted); margin-top: 2px; }
  .controls { display: flex; align-items: center; gap: 8px; flex-wrap: wrap; }
  .switch {
    position: relative;
    width: 36px;
    height: 20px;
    border-radius: 999px;
    background: var(--surface-2);
    border: 1px solid var(--border);
    cursor: pointer;
    flex-shrink: 0;
    transition: background 0.15s;
  }
  .switch.on { background: var(--accent); border-color: var(--accent); }
  .switch::after {
    content: "";
    position: absolute;
    top: 2px;
    left: 2px;
    width: 14px;
    height: 14px;
    border-radius: 50%;
    background: #ffffff;
    box-shadow: 0 1px 2px rgba(0,0,0,0.25);
    transition: transform 0.15s;
  }
  .switch.on::after { transform: translateX(16px); }
  select, input[type="text"] {
    padding: 6px 10px;
    border-radius: 8px;
    border: 1px solid var(--border);
    background: var(--surface-2);
    color: var(--text);
    font: inherit;
    font-size: 13px;
  }
  button.btn {
    padding: 7px 14px;
    border-radius: 8px;
    border: 1px solid var(--border);
    background: var(--surface-2);
    color: var(--text);
    font: inherit;
    font-size: 12.5px;
    font-weight: 550;
    cursor: pointer;
  }
  button.btn:hover { background: var(--hover); }
  button.btn-primary {
    background: var(--accent);
    border-color: var(--accent);
    color: #fff;
  }
  button.btn-primary:hover { opacity: 0.92; background: var(--accent); }
  button.btn-danger {
    color: var(--danger);
    border-color: rgba(220, 38, 38, 0.3);
  }
  .sub-list {
    display: flex;
    flex-direction: column;
    gap: 6px;
  }
  .sub-item {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 10px;
    padding: 9px 12px;
    border-radius: 9px;
    background: var(--surface-2);
    border: 1px solid var(--border);
  }
  .sub-item-main { min-width: 0; flex: 1; }
  .sub-item-title {
    font-weight: 500;
    font-size: 13px;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }
  .sub-item-sub {
    font-size: 11.5px;
    color: var(--text-muted);
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
  }
  .badge {
    font-size: 11.5px;
    font-weight: 600;
    padding: 3px 9px;
    border-radius: 999px;
    background: var(--accent-soft);
    color: var(--accent);
  }
  .badge.ok { background: rgba(22, 163, 74, 0.14); color: var(--green); }
  .radio-row {
    display: flex;
    align-items: center;
    gap: 8px;
    cursor: pointer;
    font-size: 13px;
  }
  .toast {
    position: fixed;
    bottom: 20px;
    left: 50%;
    transform: translateX(-50%);
    background: var(--surface);
    border: 1px solid var(--border);
    box-shadow: 0 6px 20px rgba(0,0,0,0.22);
    padding: 9px 16px;
    border-radius: 999px;
    font-size: 12.5px;
    font-weight: 500;
    opacity: 0;
    pointer-events: none;
    transition: opacity 0.18s;
  }
  .toast.show { opacity: 1; }
  @media (max-width: 780px) {
    .sidebar { display: none; }
    .brand { width: auto; }
  }
</style>
</head>
<body>
  <header class="topbar">
    <div class="brand">
      <div class="brand-dot">K</div>
      <span>Settings</span>
    </div>
    <div class="search-wrap">
      <span class="search-icon">
        <svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2">
          <circle cx="11" cy="11" r="8"/><path d="M21 21l-4.35-4.35"/>
        </svg>
      </span>
      <input id="settings-search" class="search-input" type="text" placeholder="Search settings" />
    </div>
  </header>

  <div class="layout">
    <nav class="sidebar" id="sidebar"></nav>
    <main class="content" id="content"></main>
  </div>
  <div id="toast" class="toast"></div>

<script>
(() => {
  function ipc(method, params) {
    const payload = { method, params: params || {} };
    if (typeof chrome !== 'undefined' && typeof chrome.send === 'function') {
      chrome.send('kestrelSettings', [payload]);
    } else {
      console.debug('__KESTREL_IPC__:' + JSON.stringify(payload));
    }
  }

  function el(tag, cls, text) {
    const n = document.createElement(tag);
    if (cls) n.className = cls;
    if (text !== undefined && text !== null) n.textContent = text;
    return n;
  }

  function showToast(msg) {
    const t = document.getElementById('toast');
    t.textContent = msg;
    t.classList.add('show');
    clearTimeout(window.__toastTimer);
    window.__toastTimer = setTimeout(() => t.classList.remove('show'), 2200);
  }

  const SECTIONS = [
    { id: 'you', label: 'You and Kestrel' },
    { id: 'sync', label: 'Cloud sync' },
    { id: 'passwords', label: 'Autofill and passwords' },
    { id: 'privacy', label: 'Privacy and security' },
    { id: 'appearance', label: 'Appearance' },
    { id: 'search', label: 'Search engine' },
    { id: 'startup', label: 'On startup' },
    { id: 'downloads', label: 'Downloads' },
    { id: 'system', label: 'System and reset' },
    { id: 'about', label: 'About Kestrel' }
  ];

  let state = {
    profiles: [],
    logins: [],
    login_blocklist: [],
    permissions: [],
    prefs: {},
    revealed: {},
    sync: {
      connected: false,
      status: 'disconnected',
      server_url: '',
      username: '',
      device_id: '',
      last_sync_us: null,
      last_error: null,
      toggles: {
        history: true,
        bookmark: true,
        password: true,
        space: true,
        theme: true,
        pref: true,
        extension: true
      }
    }
  };
  let activeSection = 'you';
  let searchQuery = '';

  const sidebar = document.getElementById('sidebar');
  const content = document.getElementById('content');
  const searchInput = document.getElementById('settings-search');

  searchInput.addEventListener('input', () => {
    searchQuery = searchInput.value.trim().toLowerCase();
    applyFilter();
  });

  function applyFilter() {
    const groups = content.querySelectorAll('.section-group');
    groups.forEach((g) => {
      if (!searchQuery) {
        g.classList.remove('hidden');
        g.querySelectorAll('.row').forEach((r) => r.classList.remove('hidden'));
        return;
      }
      let anyVisible = false;
      g.querySelectorAll('.row').forEach((r) => {
        const match = (r.textContent || '').toLowerCase().includes(searchQuery);
        r.classList.toggle('hidden', !match);
        if (match) anyVisible = true;
      });
      g.classList.toggle('hidden', !anyVisible);
    });
  }

  function renderSidebar() {
    sidebar.replaceChildren();
    for (const sec of SECTIONS) {
      const btn = el('button', 'nav-item' + (activeSection === sec.id ? ' active' : ''), sec.label);
      btn.addEventListener('click', () => {
        activeSection = sec.id;
        renderSidebar();
        const target = document.getElementById('sec-' + sec.id);
        if (target) target.scrollIntoView({ behavior: 'smooth', block: 'start' });
      });
      sidebar.appendChild(btn);
    }
  }

  function makeToggleRow(title, desc, prefKey, defaultVal) {
    const row = el('div', 'row');
    const info = el('div', 'row-info');
    info.appendChild(el('div', 'row-title', title));
    if (desc) info.appendChild(el('div', 'row-desc', desc));
    const cur = state.prefs[prefKey] !== undefined ? Boolean(state.prefs[prefKey]) : defaultVal;
    const sw = el('div', 'switch' + (cur ? ' on' : ''));
    sw.addEventListener('click', () => {
      const next = !cur;
      state.prefs[prefKey] = next;
      sw.classList.toggle('on', next);
      ipc('settings.set', { key: prefKey, value: next });
      showToast('Setting saved');
    });
    row.append(info, sw);
    return row;
  }

  function makeSelectRow(title, desc, prefKey, defaultVal, options) {
    const row = el('div', 'row');
    const info = el('div', 'row-info');
    info.appendChild(el('div', 'row-title', title));
    if (desc) info.appendChild(el('div', 'row-desc', desc));
    const sel = document.createElement('select');
    const cur = state.prefs[prefKey] !== undefined ? String(state.prefs[prefKey]) : defaultVal;
    for (const [val, label] of options) {
      const opt = document.createElement('option');
      opt.value = val;
      opt.textContent = label;
      if (val === cur) opt.selected = true;
      sel.appendChild(opt);
    }
    sel.addEventListener('change', () => {
      state.prefs[prefKey] = sel.value;
      ipc('settings.set', { key: prefKey, value: sel.value });
      showToast('Setting saved');
    });
    row.append(info, sel);
    return row;
  }

  function makeSection(id, title) {
    const grp = el('section', 'section-group');
    grp.id = 'sec-' + id;
    grp.appendChild(el('h2', 'section-title', title));
    const card = el('div', 'card');
    grp.appendChild(card);
    return { grp, card };
  }

  function render() {
    const dark = Boolean(state.prefs['ui.dark_mode']);
    document.documentElement.classList.toggle('dark', dark);
    document.documentElement.classList.toggle('light', !dark);

    renderSidebar();
    content.replaceChildren();

    // 1. You and Kestrel
    {
      const { grp, card } = makeSection('you', 'You and Kestrel');
      const profRow = el('div', 'row row-col');
      const info = el('div', 'row-info');
      info.appendChild(el('div', 'row-title', 'Profiles'));
      info.appendChild(el('div', 'row-desc', 'Manage browser profiles and open Incognito windows.'));
      const list = el('div', 'sub-list');
      for (const p of state.profiles) {
        const item = el('div', 'sub-item');
        const main = el('div', 'sub-item-main');
        main.appendChild(el('div', 'sub-item-title', p.name));
        main.appendChild(el('div', 'sub-item-sub', p.kind));
        const openBtn = el('button', 'btn', 'Open Window');
        openBtn.addEventListener('click', () => ipc('profiles.switch', { profile_id: p.id }));
        item.append(main, openBtn);
        list.appendChild(item);
      }
      const addCtrls = el('div', 'controls');
      const nameIn = document.createElement('input');
      nameIn.type = 'text';
      nameIn.placeholder = 'New profile name...';
      const addBtn = el('button', 'btn btn-primary', 'Add profile');
      addBtn.addEventListener('click', () => {
        const n = nameIn.value.trim() || 'Work';
        nameIn.value = '';
        ipc('profiles.create', { name: n });
      });
      const incogBtn = el('button', 'btn', 'New Incognito window');
      incogBtn.addEventListener('click', () => ipc('profiles.incognito', {}));
      addCtrls.append(nameIn, addBtn, incogBtn);
      profRow.append(info, list, addCtrls);
      card.appendChild(profRow);
      content.appendChild(grp);
    }

    // 1b. Self-Hosted Cloud Sync
    {
      const { grp, card } = makeSection('sync', 'Self-Hosted Cloud Sync');
      const syncState = state.sync || {};
      const connected = Boolean(syncState.connected);

      if (!connected) {
        const setupRow = el('div', 'row row-col');
        const info = el('div', 'row-info');
        info.appendChild(el('div', 'row-title', 'Connect to your self-hosted sync server'));
        info.appendChild(el('div', 'row-desc', 'Link your Lumen sync server URL or IP. All data is end-to-end encrypted locally before leaving this device.'));

        const form = el('div', 'controls');
        form.style.flexDirection = 'column';
        form.style.alignItems = 'stretch';
        form.style.gap = '10px';
        form.style.maxWidth = '460px';

        const urlIn = document.createElement('input');
        urlIn.type = 'url';
        urlIn.placeholder = 'Server URL or IP (e.g. https://lumen.sidharthprabhu.co.in)';
        urlIn.value = syncState.server_url || '';

        const userIn = document.createElement('input');
        userIn.type = 'text';
        userIn.placeholder = 'Username (min 3 chars)';
        userIn.value = syncState.username || '';

        const passIn = document.createElement('input');
        passIn.type = 'password';
        passIn.placeholder = 'Account password (min 8 chars)';

        const e2eeIn = document.createElement('input');
        e2eeIn.type = 'password';
        e2eeIn.placeholder = 'E2EE encryption passphrase (never sent to server)';

        const devIn = document.createElement('input');
        devIn.type = 'text';
        devIn.placeholder = 'Device name (e.g. MacBook Pro)';

        const btnRow = el('div', 'controls');
        const testBtn = el('button', 'btn', 'Test Connection');
        testBtn.addEventListener('click', () => {
          const u = urlIn.value.trim();
          if (!u) { showToast('Enter a server URL first'); return; }
          ipc('sync.test_connection', { server_url: u });
          showToast('Testing server connection...');
        });

        const submitSync = (isRegister) => {
          const server_url = urlIn.value.trim();
          const username = userIn.value.trim();
          const password = passIn.value;
          const passphrase = e2eeIn.value;
          const device_name = devIn.value.trim() || 'Lumen Desktop';
          if (!server_url || username.length < 3 || password.length < 8 || !passphrase) {
            showToast('Please fill server URL, username, password (8+ chars), and E2EE passphrase');
            return;
          }
          ipc('sync.login', { server_url, username, password, passphrase, device_name, register: isRegister });
          showToast(isRegister ? 'Registering and starting sync...' : 'Signing in and starting sync...');
        };

        const loginBtn = el('button', 'btn btn-primary', 'Sign in & Sync');
        loginBtn.addEventListener('click', () => submitSync(false));

        const regBtn = el('button', 'btn', 'Create Account');
        regBtn.addEventListener('click', () => submitSync(true));

        btnRow.append(testBtn, loginBtn, regBtn);
        form.append(urlIn, userIn, passIn, e2eeIn, devIn, btnRow);
        setupRow.append(info, form);
        card.appendChild(setupRow);
      } else {
        const statusRow = el('div', 'row');
        const info = el('div', 'row-info');
        const statusLabel = syncState.status === 'syncing'
          ? 'Syncing...'
          : syncState.status === 'offline'
            ? 'Offline (will retry automatically)'
            : 'Connected & Synced';
        info.appendChild(el('div', 'row-title', statusLabel));
        info.appendChild(el(
          'div',
          'row-desc',
          (syncState.username || 'User') + ' @ ' + (syncState.server_url || '')
        ));

        const ctrls = el('div', 'controls');
        const nowBtn = el('button', 'btn btn-primary', 'Sync Now');
        nowBtn.addEventListener('click', () => {
          ipc('sync.trigger', {});
          showToast('Sync started');
        });
        const discBtn = el('button', 'btn', 'Disconnect');
        discBtn.addEventListener('click', () => {
          ipc('sync.disconnect', {});
          showToast('Sync disconnected');
        });
        ctrls.append(nowBtn, discBtn);
        statusRow.append(info, ctrls);
        card.appendChild(statusRow);

        const toggles = syncState.toggles || {};
        const syncItems = [
          ['history', 'Browsing history', 'Sync visited URLs across your devices.'],
          ['bookmark', 'Bookmarks', 'Sync bookmark folders and saved links.'],
          ['password', 'Saved passwords', 'Sync encrypted login credentials.'],
          ['space', 'Spaces & open tabs', 'Sync workspaces, tab groups, and open tabs.'],
          ['theme', 'Themes', 'Sync custom themes and appearance colors.'],
          ['pref', 'Preferences & search engines', 'Sync browser settings and custom search engines.'],
          ['extension', 'Installed extensions', 'Sync installed MV3 extensions and their settings.']
        ];
        for (const [kind, title, desc] of syncItems) {
          const r = el('div', 'row');
          const ri = el('div', 'row-info');
          ri.appendChild(el('div', 'row-title', title));
          ri.appendChild(el('div', 'row-desc', desc));
          const lbl = el('label', 'switch');
          const inp = document.createElement('input');
          inp.type = 'checkbox';
          inp.checked = toggles[kind] !== false;
          inp.addEventListener('change', () => {
            ipc('sync.set_toggle', { kind, enabled: inp.checked });
            showToast(title + (inp.checked ? ' sync enabled' : ' sync paused'));
          });
          const sl = el('span', 'slider');
          lbl.append(inp, sl);
          r.append(ri, lbl);
          card.appendChild(r);
        }
      }
      content.appendChild(grp);
    }

    // 2. Autofill and passwords
    {
      const { grp, card } = makeSection('passwords', 'Autofill and passwords');
      card.appendChild(makeToggleRow(
        'Offer to save passwords',
        'Prompt to save credentials when signing in on websites.',
        'passwords.offer_save',
        true
      ));
      card.appendChild(makeToggleRow(
        'Autofill saved passwords',
        'Automatically fill saved usernames and passwords on sign-in forms.',
        'passwords.autofill',
        true
      ));

      const pwRow = el('div', 'row row-col');
      const pwInfo = el('div', 'row-info');
      pwInfo.appendChild(el('div', 'row-title', 'Saved Passwords (' + state.logins.length + ')'));
      pwInfo.appendChild(el('div', 'row-desc', 'Encrypted with AES-256-GCM in your local vault.'));
      const pwList = el('div', 'sub-list');
      if (state.logins.length === 0) {
        pwList.appendChild(el('div', 'row-desc', 'No saved passwords yet.'));
      } else {
        for (const l of state.logins) {
          const item = el('div', 'sub-item');
          const main = el('div', 'sub-item-main');
          main.appendChild(el('div', 'sub-item-title', l.origin));
          const rev = state.revealed[l.id];
          main.appendChild(el('div', 'sub-item-sub', l.username + (rev ? ' • ' + rev : ' • ••••••••')));
          const ctrls = el('div', 'controls');
          const showBtn = el('button', 'btn', rev ? 'Hide' : 'Show');
          showBtn.addEventListener('click', () => {
            if (state.revealed[l.id]) {
              delete state.revealed[l.id];
              render();
            } else {
              ipc('passwords.reveal', { id: l.id });
            }
          });
          const delBtn = el('button', 'btn btn-danger', 'Delete');
          delBtn.addEventListener('click', () => ipc('passwords.delete', { id: l.id }));
          ctrls.append(showBtn, delBtn);
          item.append(main, ctrls);
          pwList.appendChild(item);
        }
      }
      pwRow.append(pwInfo, pwList);
      card.appendChild(pwRow);

      if (state.login_blocklist.length > 0) {
        const blRow = el('div', 'row row-col');
        blRow.appendChild(el('div', 'row-title', 'Never saved sites'));
        const blList = el('div', 'sub-list');
        for (const orig of state.login_blocklist) {
          const item = el('div', 'sub-item');
          item.appendChild(el('div', 'sub-item-title', orig));
          const remBtn = el('button', 'btn', 'Remove');
          remBtn.addEventListener('click', () => ipc('passwords.unblock', { origin: orig }));
          item.appendChild(remBtn);
          blList.appendChild(item);
        }
        blRow.appendChild(blList);
        card.appendChild(blRow);
      }
      content.appendChild(grp);
    }

    // 3. Privacy and security
    {
      const { grp, card } = makeSection('privacy', 'Privacy and security');

      // Clear browsing data
      const clrRow = el('div', 'row row-col');
      const clrInfo = el('div', 'row-info');
      clrInfo.appendChild(el('div', 'row-title', 'Clear browsing data'));
      clrInfo.appendChild(el('div', 'row-desc', 'Clear history, favicons, site permissions, or saved passwords.'));
      const clrCtrls = el('div', 'controls');
      const rangeSel = document.createElement('select');
      for (const [v, l] of [['hour', 'Last hour'], ['day', 'Last 24 hours'], ['week', 'Last 7 days'], ['all', 'All time']]) {
        const o = document.createElement('option');
        o.value = v;
        o.textContent = l;
        if (v === 'all') o.selected = true;
        rangeSel.appendChild(o);
      }
      const clrHistBtn = el('button', 'btn', 'Clear history & favicons');
      clrHistBtn.addEventListener('click', () => {
        ipc('settings.clear_data', { history: true, favicons: true, site_settings: false, passwords: false, range: rangeSel.value });
      });
      const clrAllBtn = el('button', 'btn btn-danger', 'Clear all site data');
      clrAllBtn.addEventListener('click', () => {
        ipc('settings.clear_data', { history: true, favicons: true, site_settings: true, passwords: false, range: rangeSel.value });
      });
      clrCtrls.append(rangeSel, clrHistBtn, clrAllBtn);
      clrRow.append(clrInfo, clrCtrls);
      card.appendChild(clrRow);

      card.appendChild(makeSelectRow(
        'Ad and Tracker Blocker',
        'Block ads, trackers, and analytics scripts.',
        'privacy.blocker_level',
        'strong',
        [['off', 'Off'], ['light', 'Light'], ['strong', 'Strong (Recommended)'], ['aggressive', 'Aggressive']]
      ));
      card.appendChild(makeToggleRow(
        'Always use secure connections (HTTPS-Only Mode)',
        'Upgrade plain HTTP navigations to HTTPS whenever possible.',
        'privacy.https_only',
        true
      ));
      card.appendChild(makeToggleRow(
        'Strip tracking URL parameters',
        'Remove fbclid, gclid, utm_*, and similar tracking parameters from URLs.',
        'privacy.strip_tracking_params',
        true
      ));
      card.appendChild(makeToggleRow(
        'Send Global Privacy Control (Sec-GPC: 1)',
        'Notify websites that you do not want your data sold or shared.',
        'privacy.send_gpc',
        true
      ));
      card.appendChild(makeToggleRow(
        'Block pop-ups and redirects',
        'Block sites from opening unrequested pop-up windows.',
        'privacy.block_popups',
        true
      ));

      // Site Permissions table
      const permRow = el('div', 'row row-col');
      const permInfo = el('div', 'row-info');
      permInfo.appendChild(el('div', 'row-title', 'Site permissions (' + state.permissions.length + ')'));
      permInfo.appendChild(el('div', 'row-desc', 'Review and change camera, microphone, location, and notification permissions.'));
      const permList = el('div', 'sub-list');
      if (state.permissions.length === 0) {
        permList.appendChild(el('div', 'row-desc', 'No custom site permissions saved yet.'));
      } else {
        for (const p of state.permissions) {
          const item = el('div', 'sub-item');
          const main = el('div', 'sub-item-main');
          main.appendChild(el('div', 'sub-item-title', p.origin));
          main.appendChild(el('div', 'sub-item-sub', p.permission));
          const sel = document.createElement('select');
          for (const [v, l] of [['allow', 'Allow'], ['block', 'Block'], ['ask', 'Ask (Reset)']]) {
            const o = document.createElement('option');
            o.value = v;
            o.textContent = l;
            if (v === p.decision) o.selected = true;
            sel.appendChild(o);
          }
          sel.addEventListener('change', () => {
            ipc('permissions.set', { origin: p.origin, permission: p.permission, decision: sel.value });
            showToast('Permission updated');
          });
          item.append(main, sel);
          permList.appendChild(item);
        }
      }
      permRow.append(permInfo, permList);
      card.appendChild(permRow);
      content.appendChild(grp);
    }

    // 4. Appearance
    {
      const { grp, card } = makeSection('appearance', 'Appearance');
      card.appendChild(makeToggleRow(
        'Dark mode',
        'Apply dark theme globally across Kestrel chrome, DevTools, and websites.',
        'ui.dark_mode',
        false
      ));
      card.appendChild(makeToggleRow(
        'Show Home button',
        'Display a Home button in the browser toolbar.',
        'appearance.show_home_button',
        true
      ));
      card.appendChild(makeSelectRow(
        'Page zoom',
        'Default zoom level for web pages.',
        'appearance.default_zoom',
        '100',
        [['75', '75%'], ['90', '90%'], ['100', '100%'], ['110', '110%'], ['125', '125%'], ['150', '150%']]
      ));
      content.appendChild(grp);
    }

    // 5. Search engine
    {
      const { grp, card } = makeSection('search', 'Search engine');
      card.appendChild(makeSelectRow(
        'Search engine used in the address bar',
        'Choose your default search provider for omnibox queries.',
        'search.engine',
        'duckduckgo',
        [
          ['duckduckgo', 'DuckDuckGo'],
          ['google', 'Google'],
          ['bing', 'Bing'],
          ['brave', 'Brave Search'],
          ['startpage', 'Startpage'],
          ['kagi', 'Kagi']
        ]
      ));
      content.appendChild(grp);
    }

    // 6. On startup
    {
      const { grp, card } = makeSection('startup', 'On startup');
      const stRow = el('div', 'row row-col');
      const stMode = state.prefs['startup.mode'] || 'newtab';
      const stUrl = state.prefs['startup.url'] || 'https://example.com';

      const r1 = el('label', 'radio-row');
      const i1 = document.createElement('input');
      i1.type = 'radio';
      i1.name = 'startup-mode';
      i1.checked = stMode !== 'custom';
      i1.addEventListener('change', () => {
        if (i1.checked) {
          ipc('settings.set', { key: 'startup.mode', value: 'newtab' });
          showToast('Startup preference saved');
        }
      });
      r1.append(i1, el('span', null, 'Open the New Tab page'));

      const r2 = el('label', 'radio-row');
      const i2 = document.createElement('input');
      i2.type = 'radio';
      i2.name = 'startup-mode';
      i2.checked = stMode === 'custom';
      i2.addEventListener('change', () => {
        if (i2.checked) {
          ipc('settings.set', { key: 'startup.mode', value: 'custom' });
          showToast('Startup preference saved');
        }
      });
      r2.append(i2, el('span', null, 'Open a specific page:'));

      const urlCtrls = el('div', 'controls');
      const urlIn = document.createElement('input');
      urlIn.type = 'text';
      urlIn.value = stUrl;
      urlIn.placeholder = 'https://example.com';
      const saveUrlBtn = el('button', 'btn', 'Save URL');
      saveUrlBtn.addEventListener('click', () => {
        ipc('settings.set', { key: 'startup.mode', value: 'custom' });
        ipc('settings.set', { key: 'startup.url', value: urlIn.value.trim() || 'https://example.com' });
        showToast('Startup URL saved');
      });
      urlCtrls.append(urlIn, saveUrlBtn);

      stRow.append(r1, r2, urlCtrls);
      card.appendChild(stRow);
      content.appendChild(grp);
    }

    // 7. Downloads
    {
      const { grp, card } = makeSection('downloads', 'Downloads');
      card.appendChild(makeToggleRow(
        'Ask where to save each file before downloading',
        'Prompt for a destination folder when starting a download.',
        'downloads.ask_location',
        false
      ));
      const dlRow = el('div', 'row');
      const dlInfo = el('div', 'row-info');
      dlInfo.appendChild(el('div', 'row-title', 'Downloads Manager'));
      dlInfo.appendChild(el('div', 'row-desc', 'View active and completed downloads.'));
      const dlBtn = el('button', 'btn', 'Open Downloads');
      dlBtn.addEventListener('click', () => { window.location.href = 'kestrel://downloads'; });
      dlRow.append(dlInfo, dlBtn);
      card.appendChild(dlRow);
      content.appendChild(grp);
    }

    // 8. System and reset
    {
      const { grp, card } = makeSection('system', 'System and reset');
      const sbRow = el('div', 'row');
      const sbInfo = el('div', 'row-info');
      sbInfo.appendChild(el('div', 'row-title', 'Chromium Sandbox & Site Isolation'));
      sbInfo.appendChild(el('div', 'row-desc', 'Hardware-enforced process sandboxing and strict origin isolation.'));
      sbRow.append(sbInfo, el('span', 'badge ok', 'Enabled'));
      card.appendChild(sbRow);

      const rstRow = el('div', 'row');
      const rstInfo = el('div', 'row-info');
      rstInfo.appendChild(el('div', 'row-title', 'Restore settings to their original defaults'));
      rstInfo.appendChild(el('div', 'row-desc', 'Resets theme, privacy toggles, search engine, and startup settings.'));
      const rstBtn = el('button', 'btn btn-danger', 'Reset settings');
      rstBtn.addEventListener('click', () => ipc('settings.reset_defaults', {}));
      rstRow.append(rstInfo, rstBtn);
      card.appendChild(rstRow);
      content.appendChild(grp);
    }

    // 9. About Kestrel
    {
      const { grp, card } = makeSection('about', 'About Kestrel');
      const verRow = el('div', 'row');
      const verInfo = el('div', 'row-info');
      verInfo.appendChild(el('div', 'row-title', 'Kestrel Browser'));
      verInfo.appendChild(el('div', 'row-desc', 'Version 0.1.0 • Chromium 156 Direct Embedder • Rust'));
      verRow.append(verInfo, el('span', 'badge', 'Up to date'));
      card.appendChild(verRow);
      content.appendChild(grp);
    }

    applyFilter();
  }

  window.__kestrelPageData = (data) => {
    if (!data) return;
    if (data.cleared) showToast('Browsing data cleared');
    if (data.reset) showToast('Settings restored to defaults');
    if (data.profiles) state.profiles = data.profiles;
    if (data.logins) state.logins = data.logins;
    if (data.login_blocklist) state.login_blocklist = data.login_blocklist;
    if (data.permissions) state.permissions = data.permissions;
    if (data.prefs) state.prefs = data.prefs;
    if (data.revealed && data.revealed.id !== undefined) {
      state.revealed[data.revealed.id] = data.revealed.password;
    }
    render();
  };

  render();
})();
</script>
</body>
</html>
"#
}

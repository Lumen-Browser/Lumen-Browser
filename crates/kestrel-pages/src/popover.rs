//! Embedded HTML/CSS/JS for `kestrel://popover` (Permission Prompt & Site Info / SSL popover).

/// Returns the HTML document for `kestrel://popover`.
pub fn render_popover_html() -> &'static str {
    POPOVER_HTML
}

const POPOVER_HTML: &str = r#"<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8" />
<title>Kestrel Popover</title>
<style>
  * { box-sizing: border-box; margin: 0; padding: 0; user-select: none; }
  html, body {
    width: 100%;
    height: 100%;
    overflow: hidden;
    font-family: -apple-system, BlinkMacSystemFont, "SF Pro Text", "Segoe UI", sans-serif;
    background: #ffffff;
    color: #18181b;
    font-size: 13px;
  }
  body.dark {
    background: #27272a;
    color: #f4f4f5;
  }
  .card {
    width: 100%;
    height: 100%;
    padding: 16px;
    display: flex;
    flex-direction: column;
    gap: 12px;
  }
  /* Permission Prompt Card */
  .perm-head {
    display: flex;
    align-items: flex-start;
    gap: 12px;
  }
  .perm-icon {
    width: 36px;
    height: 36px;
    border-radius: 10px;
    background: rgba(168, 85, 247, 0.14);
    color: #9333ea;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    flex-shrink: 0;
  }
  body.dark .perm-icon {
    background: rgba(168, 85, 247, 0.22);
    color: #c084fc;
  }
  .perm-title {
    font-size: 14px;
    font-weight: 600;
    line-height: 1.35;
  }
  .perm-sub {
    font-size: 12px;
    opacity: 0.7;
    margin-top: 3px;
  }
  .perm-actions {
    display: flex;
    justify-content: flex-end;
    gap: 8px;
    margin-top: auto;
  }
  .btn {
    height: 32px;
    padding: 0 14px;
    border-radius: 8px;
    border: 1px solid #d4d4d8;
    background: #f4f4f5;
    color: #18181b;
    font-size: 12.5px;
    font-weight: 600;
    cursor: pointer;
    transition: background 0.12s, border-color 0.12s;
  }
  .btn:hover { background: #e4e4e7; }
  body.dark .btn {
    background: #3f3f46;
    border-color: #52525b;
    color: #f4f4f5;
  }
  body.dark .btn:hover { background: #52525b; }
  .btn-primary {
    background: #6366f1;
    border-color: #6366f1;
    color: #ffffff;
  }
  .btn-primary:hover { background: #4f46e5; border-color: #4f46e5; }
  body.dark .btn-primary {
    background: #818cf8;
    border-color: #818cf8;
    color: #18181b;
  }
  body.dark .btn-primary:hover { background: #6366f1; color: #ffffff; }

  /* Site Info / SSL Popover */
  .row {
    display: flex;
    align-items: center;
    gap: 10px;
    padding: 7px 8px;
    border-radius: 8px;
    cursor: pointer;
    transition: background 0.12s;
  }
  .row:hover { background: rgba(0,0,0,0.05); }
  body.dark .row:hover { background: rgba(255,255,255,0.07); }
  .row.static { cursor: default; }
  .row.static:hover { background: transparent; }
  .row-icon {
    width: 18px;
    height: 18px;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    opacity: 0.85;
    flex-shrink: 0;
  }
  .row-icon.secure { color: #22c55e; opacity: 1; }
  .row-icon.insecure { color: #ef4444; opacity: 1; }
  .row-label { flex: 1; font-size: 13px; font-weight: 500; }
  .row-meta { font-size: 11.5px; opacity: 0.65; }
  .sep { height: 1px; background: #e4e4e7; margin: 2px 0; }
  body.dark .sep { background: #3f3f46; }

  /* Toggle switch */
  .switch {
    position: relative;
    width: 34px;
    height: 20px;
    border-radius: 999px;
    background: #d4d4d8;
    border: none;
    cursor: pointer;
    transition: background 0.15s;
    flex-shrink: 0;
  }
  body.dark .switch { background: #52525b; }
  .switch.on { background: #6366f1; }
  body.dark .switch.on { background: #818cf8; }
  .switch::after {
    content: "";
    position: absolute;
    top: 2px;
    left: 2px;
    width: 16px;
    height: 16px;
    border-radius: 999px;
    background: #ffffff;
    transition: transform 0.15s;
  }
  .switch.on::after { transform: translateX(14px); }

  .seg {
    display: grid;
    grid-template-columns: repeat(4, 1fr);
    background: #f4f4f5;
    border: 1px solid #e4e4e7;
    border-radius: 8px;
    padding: 3px;
    gap: 2px;
  }
  body.dark .seg {
    background: #18181b;
    border-color: #3f3f46;
  }
  .seg-btn {
    height: 26px;
    border: none;
    border-radius: 6px;
    background: transparent;
    color: inherit;
    font-size: 11.5px;
    font-weight: 500;
    cursor: pointer;
    opacity: 0.75;
  }
  .seg-btn.active {
    background: #ffffff;
    color: #18181b;
    font-weight: 600;
    opacity: 1;
    box-shadow: 0 1px 3px rgba(0,0,0,0.12);
  }
  body.dark .seg-btn.active {
    background: #27272a;
    color: #818cf8;
  }
  .section-title {
    font-size: 12.5px;
    font-weight: 600;
    opacity: 0.9;
  }
</style>
</head>
<body>
<div class="card" id="root"></div>
<script>
  const p = new URLSearchParams(location.search);
  const mode = p.get('mode') || 'siteinfo';
  const winId = Number(p.get('win') || '1');
  if (p.get('dark') === '1') document.body.classList.add('dark');

  function send(action) {
    console.debug('__KESTREL_IPC__:' + JSON.stringify(action));
  }

  const root = document.getElementById('root');

  if (mode === 'permission') {
    const reqId = Number(p.get('req') || '0');
    const origin = p.get('origin') || 'This site';
    const label = p.get('label') || 'Site permission';
    let host = origin;
    try { host = new URL(origin).host || origin; } catch (_) {}

    root.innerHTML = `
      <div class="perm-head">
        <div class="perm-icon">
          <svg width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2">
            <path d="M12 22s8-4 8-10V5l-8-3-8 3v7c0 6 8 10 8 10z"/>
          </svg>
        </div>
        <div>
          <div class="perm-title">${escapeHtml(host)} wants to use your ${escapeHtml(label)}</div>
          <div class="perm-sub">You can change this decision anytime from the address bar.</div>
        </div>
      </div>
      <div class="perm-actions">
        <button class="btn" id="block-btn">Block</button>
        <button class="btn btn-primary" id="allow-btn">Allow</button>
      </div>
    `;
    document.getElementById('allow-btn').onclick = () => send({ type: 'permission_decide', req_id: reqId, allow: true });
    document.getElementById('block-btn').onclick = () => send({ type: 'permission_decide', req_id: reqId, allow: false });
  } else {
    const origin = p.get('origin') || 'kestrel://newtab';
    const secure = p.get('secure') || 'secure';
    const permsRaw = p.get('perms') || '';
    const labelMap = {
      camera: 'Camera',
      microphone: 'Microphone',
      geolocation: 'Location',
      notifications: 'Notifications',
      clipboard: 'Clipboard',
      midi: 'MIDI devices',
      unknown: 'Site permission',
    };
    const requestedPerms = [];
    if (permsRaw) {
      for (const pair of permsRaw.split(',')) {
        const [k, v] = pair.split(':');
        if (k) requestedPerms.push({ key: k, label: labelMap[k] || k, allowed: v === 'allow' });
      }
    }

    const connText = secure === 'secure'
      ? 'Connection is secure (HTTPS)'
      : (secure === 'internal' ? 'Internal Kestrel Page' : 'Connection is not secure');
    const connClass = secure === 'insecure' ? 'insecure' : 'secure';

    root.innerHTML = `
      <div class="row static">
        <span class="row-icon ${connClass}">
          <svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2">
            <rect x="4" y="11" width="16" height="10" rx="2"/><path d="M8 11V7a4 4 0 0 1 8 0v4"/>
          </svg>
        </span>
        <div>
          <div class="row-label">${connText}</div>
          <div class="row-meta">${escapeHtml(origin)}</div>
        </div>
      </div>
      <div class="row" id="site-settings-btn">
        <span class="row-icon">
          <svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2">
            <circle cx="12" cy="12" r="3"/><path d="M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06a2 2 0 1 1-2.83 2.83l-.06-.06a1.65 1.65 0 0 0-1.82-.33 1.65 1.65 0 0 0-1 1.51V21a2 2 0 1 1-4 0v-.09A1.65 1.65 0 0 0 9 19.4a1.65 1.65 0 0 0-1.82.33l-.06.06a2 2 0 1 1-2.83-2.83l.06-.06a1.65 1.65 0 0 0 .33-1.82 1.65 1.65 0 0 0-1.51-1H3a2 2 0 1 1 0-4h.09A1.65 1.65 0 0 0 4.6 9a1.65 1.65 0 0 0-.33-1.82l-.06-.06a2 2 0 1 1 2.83-2.83l.06.06a1.65 1.65 0 0 0 1.82.33H9a1.65 1.65 0 0 0 1-1.51V3a2 2 0 1 1 4 0v.09a1.65 1.65 0 0 0 1 1.51 1.65 1.65 0 0 0 1.82-.33l.06-.06a2 2 0 1 1 2.83 2.83l-.06.06a1.65 1.65 0 0 0-.33 1.82V9a1.65 1.65 0 0 0 1.51 1H21a2 2 0 1 1 0 4h-.09a1.65 1.65 0 0 0-1.51 1z"/>
          </svg>
        </span>
        <span class="row-label">Site Settings…</span>
      </div>
      <div class="sep"></div>
      <div id="perm-rows"></div>
      <div id="reset-wrap" style="${requestedPerms.length === 0 ? 'display:none' : ''}">
        <button class="btn" id="reset-perms-btn" style="width:100%">Reset Permissions</button>
      </div>
      <div class="sep"></div>
      <div class="section-title">Ad and Tracker Blocker</div>
      <div class="seg" id="blocker-seg">
        <button class="seg-btn" data-level="off">Off</button>
        <button class="seg-btn" data-level="light">Light</button>
        <button class="seg-btn active" data-level="strong">Strong</button>
        <button class="seg-btn" data-level="aggressive">Aggressive</button>
      </div>
    `;

    const permRows = document.getElementById('perm-rows');
    if (requestedPerms.length === 0) {
      permRows.innerHTML = `<div class="row static"><span class="row-meta">No permissions requested by this site.</span></div>`;
    } else {
      for (const item of requestedPerms) {
        const row = document.createElement('div');
        row.className = 'row static';
        row.innerHTML = `<span class="row-label">${escapeHtml(item.label)}</span><button class="switch ${item.allowed ? 'on' : ''}" type="button"></button>`;
        const sw = row.querySelector('.switch');
        sw.onclick = () => {
          const next = !sw.classList.contains('on');
          sw.classList.toggle('on', next);
          send({ type: 'toggle_permission', origin, permission: item.key, allow: next });
        };
        permRows.appendChild(row);
      }
    }

    document.getElementById('site-settings-btn').onclick = () => {
      send({ type: 'open_settings', window_id: winId });
    };
    document.getElementById('reset-perms-btn').onclick = () => {
      send({ type: 'reset_permissions', origin });
    };
    document.querySelectorAll('#blocker-seg .seg-btn').forEach(btn => {
      btn.onclick = () => {
        document.querySelectorAll('#blocker-seg .seg-btn').forEach(b => b.classList.remove('active'));
        btn.classList.add('active');
      };
    });
  }

  function escapeHtml(s) {
    return String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');
  }
</script>
</body>
</html>
"#;

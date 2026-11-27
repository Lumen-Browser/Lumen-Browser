//! Native `kestrel://popover` Site Info, Security subview, and Certificate Viewer UI.
//!
//! Uses only TrustedHTML-safe DOM APIs (`createElement`, `createElementNS`,
//! `textContent`, `replaceChildren`) with zero `innerHTML`.

/// Returns the full HTML document for `kestrel://popover`.
pub fn render_popover_html() -> &'static str {
    r#"<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8" />
<meta name="viewport" content="width=device-width, initial-scale=1" />
<title>Kestrel</title>
<style>
  :root {
    --bg: #ffffff;
    --bg-elev: #f7f4fc;
    --bg-hover: #efe8fb;
    --bg-active: #e4d8fa;
    --header-bg: linear-gradient(135deg, #f3ebff 0%, #ffffff 100%);
    --border: rgba(109, 40, 217, 0.14);
    --text: #1c1629;
    --text-muted: #655a7c;
    --accent: #7c3aed;
    --accent-soft: rgba(124, 58, 237, 0.12);
    --green: #16a34a;
    --green-soft: rgba(22, 163, 74, 0.14);
    --warn: #d97706;
    --danger: #dc2626;
    --shadow: 0 2px 8px rgba(46, 16, 101, 0.06);
  }
  html.dark {
    --bg: #1e1b26;
    --bg-elev: #282334;
    --bg-hover: #322c42;
    --bg-active: #3d3452;
    --header-bg: linear-gradient(135deg, #2a223b 0%, #1e1b26 100%);
    --border: rgba(196, 181, 253, 0.14);
    --text: #f3effa;
    --text-muted: #a69bb9;
    --accent: #a78bfa;
    --accent-soft: rgba(167, 139, 250, 0.16);
    --green: #34d399;
    --green-soft: rgba(52, 211, 153, 0.16);
    --warn: #fbbf24;
    --danger: #f87171;
    --shadow: 0 2px 10px rgba(0, 0, 0, 0.35);
  }
  * { box-sizing: border-box; margin: 0; padding: 0; }
  html, body {
    width: 100%;
    height: auto;
    font-family: -apple-system, BlinkMacSystemFont, "SF Pro Text", "Segoe UI", system-ui, sans-serif;
    font-size: 13px;
    line-height: 1.4;
    color: var(--text);
    background: transparent;
    -webkit-font-smoothing: antialiased;
    user-select: none;
    overflow: hidden;
  }
  .shell {
    display: flex;
    flex-direction: column;
    height: auto;
    background: var(--bg);
    border: 1px solid var(--border);
    border-radius: 16px;
    overflow: hidden;
  }
  .header {
    display: flex;
    align-items: center;
    justify-content: space-between;
    padding: 13px 16px;
    background: var(--header-bg);
    border-bottom: 1px solid var(--border);
    gap: 10px;
    flex-shrink: 0;
  }
  .origin-wrap {
    display: flex;
    align-items: center;
    gap: 9px;
    min-width: 0;
  }
  .favicon-badge {
    width: 24px;
    height: 24px;
    border-radius: 7px;
    background: var(--accent-soft);
    color: var(--accent);
    display: flex;
    align-items: center;
    justify-content: center;
    flex-shrink: 0;
  }
  .origin-text {
    font-weight: 600;
    font-size: 13.5px;
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
  }
  .sub-title {
    font-size: 12px;
    color: var(--text-muted);
    font-weight: 500;
  }
  .close-btn {
    width: 26px;
    height: 26px;
    border-radius: 7px;
    border: none;
    background: transparent;
    color: var(--text-muted);
    display: flex;
    align-items: center;
    justify-content: center;
    cursor: pointer;
    flex-shrink: 0;
    transition: background 0.12s, color 0.12s;
  }
  .close-btn:hover { background: var(--bg-hover); color: var(--text); }

  .section {
    padding: 8px 10px;
    display: flex;
    flex-direction: column;
    gap: 2px;
  }
  .row {
    display: flex;
    align-items: center;
    justify-content: space-between;
    padding: 8px 10px;
    border-radius: 9px;
    cursor: pointer;
    transition: background 0.12s;
    gap: 10px;
  }
  .row:hover { background: var(--bg-hover); }
  .row-left {
    display: flex;
    align-items: center;
    gap: 10px;
    min-width: 0;
  }
  .row-icon {
    width: 18px;
    height: 18px;
    display: flex;
    align-items: center;
    justify-content: center;
    color: var(--text-muted);
    flex-shrink: 0;
  }
  .row-icon.secure { color: var(--green); }
  .row-icon.insecure { color: var(--danger); }
  .row-icon.internal { color: var(--accent); }
  .row-label {
    font-size: 13px;
    font-weight: 500;
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
  }
  .row-right {
    display: flex;
    align-items: center;
    gap: 6px;
    color: var(--text-muted);
    flex-shrink: 0;
  }

  /* Toggle switch */
  .switch {
    position: relative;
    width: 34px;
    height: 19px;
    border-radius: 999px;
    background: var(--bg-active);
    border: 1px solid var(--border);
    cursor: pointer;
    transition: background 0.15s;
    flex-shrink: 0;
  }
  .switch.on {
    background: var(--accent);
    border-color: var(--accent);
  }
  .switch::after {
    content: "";
    position: absolute;
    top: 2px;
    left: 2px;
    width: 13px;
    height: 13px;
    border-radius: 50%;
    background: #ffffff;
    box-shadow: 0 1px 2px rgba(0, 0, 0, 0.25);
    transition: transform 0.15s;
  }
  .switch.on::after { transform: translateX(15px); }

  .divider {
    height: 1px;
    background: var(--border);
    margin: 2px 0;
  }

  /* Ad & Tracker Blocker */
  .blocker-section {
    padding: 12px 16px 14px;
    display: flex;
    flex-direction: column;
    gap: 11px;
    flex: 1;
    background: var(--bg-elev);
  }
  .blocker-title {
    font-size: 12.5px;
    font-weight: 600;
    color: var(--text);
  }
  .segmented {
    display: grid;
    grid-template-columns: repeat(4, 1fr);
    background: var(--bg);
    border: 1px solid var(--border);
    border-radius: 10px;
    padding: 3px;
    gap: 2px;
  }
  .seg-btn {
    border: none;
    background: transparent;
    color: var(--text-muted);
    font-family: inherit;
    font-size: 12px;
    font-weight: 500;
    padding: 6px 4px;
    border-radius: 7px;
    cursor: pointer;
    display: flex;
    align-items: center;
    justify-content: center;
    gap: 4px;
    transition: background 0.12s, color 0.12s;
  }
  .seg-btn:hover { color: var(--text); background: var(--bg-hover); }
  .seg-btn.active {
    background: var(--accent-soft);
    color: var(--accent);
    font-weight: 600;
  }
  .seg-dot {
    width: 6px;
    height: 6px;
    border-radius: 50%;
    background: currentColor;
  }

  .stat-row {
    display: flex;
    align-items: baseline;
    gap: 10px;
    padding: 2px 2px 0;
  }
  .stat-num {
    font-size: 26px;
    font-weight: 700;
    letter-spacing: -0.02em;
    color: var(--text);
  }
  .stat-label {
    font-size: 12.5px;
    color: var(--text-muted);
    font-weight: 500;
  }
  .stat-bar {
    height: 4px;
    border-radius: 999px;
    background: var(--green-soft);
    overflow: hidden;
  }
  .stat-bar-fill {
    height: 100%;
    width: 100%;
    border-radius: 999px;
    background: linear-gradient(90deg, var(--accent), var(--green));
  }

  .hint-card {
    background: var(--bg);
    border: 1px solid var(--border);
    border-radius: 10px;
    padding: 10px 12px;
    font-size: 12px;
    color: var(--text-muted);
    line-height: 1.45;
  }
  .hint-link {
    color: var(--accent);
    text-decoration: underline;
    cursor: pointer;
    font-weight: 500;
  }

  .footer {
    display: flex;
    align-items: center;
    gap: 8px;
    margin-top: auto;
  }
  .btn {
    display: inline-flex;
    align-items: center;
    justify-content: center;
    gap: 6px;
    padding: 7px 14px;
    border-radius: 9px;
    border: 1px solid var(--border);
    background: var(--bg);
    color: var(--text);
    font-family: inherit;
    font-size: 12.5px;
    font-weight: 500;
    cursor: pointer;
    box-shadow: var(--shadow);
    transition: background 0.12s, border-color 0.12s;
  }
  .btn:hover { background: var(--bg-hover); border-color: var(--accent); }
  .btn-icon { padding: 7px 9px; }

  /* Security Subview */
  .security-body {
    padding: 16px;
    display: flex;
    flex-direction: column;
    gap: 14px;
    flex: 1;
  }
  .sec-status-head {
    display: flex;
    align-items: flex-start;
    gap: 11px;
  }
  .sec-status-title {
    font-size: 14px;
    font-weight: 600;
    color: var(--text);
    margin-bottom: 4px;
  }
  .sec-status-desc {
    font-size: 12.5px;
    color: var(--text-muted);
    line-height: 1.45;
  }
  .sec-actions {
    margin-top: auto;
    display: flex;
    align-items: center;
    justify-content: flex-start;
  }

  /* Certificate Viewer Mode */
  .cert-header {
    display: flex;
    align-items: center;
    justify-content: space-between;
    padding: 12px 16px;
    background: var(--header-bg);
    border-bottom: 1px solid var(--border);
    flex-shrink: 0;
  }
  .cert-title {
    font-size: 14px;
    font-weight: 600;
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
  }
  .tabs-bar {
    display: flex;
    align-items: center;
    gap: 4px;
    padding: 8px 16px 0;
    border-bottom: 1px solid var(--border);
    background: var(--bg);
    flex-shrink: 0;
  }
  .tab-btn {
    border: 1px solid transparent;
    border-bottom: none;
    background: transparent;
    color: var(--text-muted);
    font-family: inherit;
    font-size: 12.5px;
    font-weight: 500;
    padding: 7px 14px;
    border-radius: 8px 8px 0 0;
    cursor: pointer;
    position: relative;
    top: 1px;
  }
  .tab-btn:hover { color: var(--text); }
  .tab-btn.active {
    color: var(--accent);
    font-weight: 600;
    background: var(--bg-elev);
    border-color: var(--border);
    border-bottom-color: var(--bg-elev);
  }
  .cert-content {
    padding: 16px;
    background: var(--bg-elev);
    display: flex;
    flex-direction: column;
    gap: 16px;
  }
  .cert-section-title {
    font-size: 12.5px;
    font-weight: 600;
    color: var(--text);
    margin-bottom: 6px;
  }
  .cert-grid {
    display: grid;
    grid-template-columns: 165px 1fr;
    gap: 5px 12px;
    padding-left: 12px;
  }
  .cert-key {
    font-size: 12px;
    color: var(--text-muted);
  }
  .cert-val {
    font-size: 12px;
    color: var(--text);
    word-break: break-word;
    user-select: text;
  }
  .cert-val.muted { color: var(--text-muted); }
  .cert-val.mono {
    font-family: ui-monospace, "SF Mono", Menlo, monospace;
    font-size: 11.5px;
    line-height: 1.45;
  }

  /* Details tab trees */
  .box-panel {
    background: var(--bg);
    border: 1px solid var(--border);
    border-radius: 8px;
    overflow-y: auto;
  }
  .hier-box { height: 108px; padding: 4px 0; }
  .fields-box { height: 205px; padding: 4px 0; }
  .value-box {
    height: 110px;
    padding: 8px 10px;
    font-family: ui-monospace, "SF Mono", Menlo, monospace;
    font-size: 11.5px;
    line-height: 1.45;
    white-space: pre-wrap;
    word-break: break-word;
    user-select: text;
  }
  .tree-row {
    display: flex;
    align-items: center;
    gap: 6px;
    padding: 4px 10px;
    font-size: 12.5px;
    cursor: pointer;
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
  }
  .tree-row:hover { background: var(--bg-hover); }
  .tree-row.selected {
    background: var(--accent-soft);
    color: var(--accent);
    font-weight: 600;
  }
  .tree-caret {
    width: 12px;
    font-size: 9px;
    color: var(--text-muted);
    display: inline-flex;
    align-items: center;
    justify-content: center;
    flex-shrink: 0;
  }
  .cert-footer {
    display: flex;
    justify-content: flex-end;
    padding-top: 2px;
  }
  /* Permission Prompt & Site Info Permissions */
  .perm-body {
    padding: 14px 16px 16px;
    display: flex;
    flex-direction: column;
    gap: 12px;
  }
  .perm-prompt-title {
    font-size: 13px;
    font-weight: 500;
    color: var(--text-muted);
  }
  .perm-list {
    display: flex;
    flex-direction: column;
    gap: 8px;
  }
  .perm-item {
    display: flex;
    align-items: center;
    gap: 10px;
    padding: 9px 12px;
    background: var(--bg-elev);
    border: 1px solid var(--border);
    border-radius: 10px;
    font-size: 13px;
    font-weight: 500;
  }
  .perm-remember {
    display: flex;
    align-items: center;
    gap: 8px;
    font-size: 12px;
    color: var(--text-muted);
    cursor: pointer;
  }
  .perm-remember input {
    accent-color: var(--accent);
    width: 14px;
    height: 14px;
    cursor: pointer;
  }
  .perm-actions {
    display: grid;
    grid-template-columns: 1fr 1fr;
    gap: 8px;
  }
  .perm-btn-primary {
    background: var(--accent);
    border-color: var(--accent);
    color: #ffffff;
  }
  .perm-btn-primary:hover {
    opacity: 0.92;
    background: var(--accent);
  }
  .perm-sec-header {
    padding: 4px 10px 2px;
    font-size: 11px;
    font-weight: 600;
    text-transform: uppercase;
    letter-spacing: 0.04em;
    color: var(--text-muted);
  }
  .perm-scroll {
    max-height: 112px;
    overflow-y: auto;
    display: flex;
    flex-direction: column;
    gap: 2px;
    scrollbar-width: thin;
  }
  .perm-scroll::-webkit-scrollbar { width: 5px; }
  .perm-scroll::-webkit-scrollbar-thumb {
    background: var(--border);
    border-radius: 999px;
  }
  .perm-state-label {
    font-size: 11.5px;
    color: var(--text-muted);
    margin-right: 4px;
  }
  .perm-state-label.allowed { color: var(--green); }
  .perm-state-label.blocked { color: var(--danger); }
</style>
</head>
<body>
<div class="shell" id="shell"></div>
<script>
(() => {
  const qs = new URLSearchParams(window.location.search);
  const mode = qs.get('mode') || 'siteinfo';
  const win = Number(qs.get('win') || '1');
  const dark = qs.get('dark') === '1';
  if (dark) document.documentElement.classList.add('dark');

  function send(action) {
    console.debug('__KESTREL_IPC__:' + JSON.stringify(action));
  }

  window.addEventListener('blur', () => {
    if (mode === 'siteinfo') {
      send({ type: 'close_popover', window_id: win });
    }
  });
  window.addEventListener('keydown', (e) => {
    if (e.key === 'Escape') {
      if (mode === 'siteinfo') {
        send({ type: 'close_popover', window_id: win });
      } else if (mode === 'cert') {
        send({ type: 'close_cert_viewer', window_id: win });
      }
    }
  });

  function fitHeight(ipcType, width) {
    requestAnimationFrame(() => {
      const h = Math.ceil(shell.getBoundingClientRect().height);
      if (h > 0) {
        send({ type: ipcType, window_id: win, width, height: h });
      }
    });
  }

  function el(tag, cls, text) {
    const node = document.createElement(tag);
    if (cls) node.className = cls;
    if (text !== undefined && text !== null) node.textContent = text;
    return node;
  }

  function svgIcon(paths, size = 16) {
    const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
    svg.setAttribute('width', String(size));
    svg.setAttribute('height', String(size));
    svg.setAttribute('viewBox', '0 0 24 24');
    svg.setAttribute('fill', 'none');
    svg.setAttribute('stroke', 'currentColor');
    svg.setAttribute('stroke-width', '1.9');
    svg.setAttribute('stroke-linecap', 'round');
    svg.setAttribute('stroke-linejoin', 'round');
    for (const d of paths) {
      const p = document.createElementNS('http://www.w3.org/2000/svg', 'path');
      p.setAttribute('d', d);
      svg.appendChild(p);
    }
    return svg;
  }

  const ICONS = {
    globe: ['M12 2a10 10 0 1 0 0 20 10 10 0 0 0 0-20z', 'M2 12h20', 'M12 2a15.3 15.3 0 0 1 4 10 15.3 15.3 0 0 1-4 10 15.3 15.3 0 0 1-4-10 15.3 15.3 0 0 1 4-10z'],
    lock: ['M7 11V7a5 5 0 0 1 10 0v4', 'M5 11h14a2 2 0 0 1 2 2v7a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-7a2 2 0 0 1 2-2z'],
    warn: ['M10.29 3.86L1.82 18a2 2 0 0 0 1.71 3h16.94a2 2 0 0 0 1.71-3L13.71 3.86a2 2 0 0 0-3.42 0z', 'M12 9v4', 'M12 17h.01'],
    cookie: ['M12 2a10 10 0 1 0 10 10 4 4 0 0 1-5-5 4 4 0 0 1-5-5', 'M8.5 8.5v.01', 'M16 15.5v.01', 'M12 12v.01'],
    sliders: ['M4 21v-7', 'M4 10V3', 'M12 21v-9', 'M12 8V3', 'M20 21v-5', 'M20 12V3', 'M1 14h6', 'M9 8h6', 'M17 16h6'],
    code: ['M16 18l6-6-6-6', 'M8 6l-6 6 6 6'],
    chevron: ['M9 18l6-6-6-6'],
    ext: ['M18 13v6a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V8a2 2 0 0 1 2-2h6', 'M15 3h6v6', 'M10 14L21 3'],
    close: ['M18 6L6 18', 'M6 6l12 12'],
    chart: ['M3 3v18h18', 'M7 14l4-4 4 3 5-6'],
    gear: ['M12 15a3 3 0 1 0 0-6 3 3 0 0 0 0 6z', 'M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06a2 2 0 1 1-2.83 2.83l-.06-.06a1.65 1.65 0 0 0-1.82-.33 1.65 1.65 0 0 0-1 1.51V21a2 2 0 1 1-4 0v-.09A1.65 1.65 0 0 0 9 19.4a1.65 1.65 0 0 0-1.82.33l-.06.06a2 2 0 1 1-2.83-2.83l.06-.06a1.65 1.65 0 0 0 .33-1.82 1.65 1.65 0 0 0-1.51-1H3a2 2 0 1 1 0-4h.09A1.65 1.65 0 0 0 4.6 9a1.65 1.65 0 0 0-.33-1.82l-.06-.06a2 2 0 1 1 2.83-2.83l.06.06a1.65 1.65 0 0 0 1.82.33H9a1.65 1.65 0 0 0 1-1.51V3a2 2 0 1 1 4 0v.09a1.65 1.65 0 0 0 1 1.51 1.65 1.65 0 0 0 1.82-.33l.06-.06a2 2 0 1 1 2.83 2.83l-.06.06a1.65 1.65 0 0 0-.33 1.82V9a1.65 1.65 0 0 0 1.51 1H21a2 2 0 1 1 0 4h-.09a1.65 1.65 0 0 0-1.51 1z'],
    cert: ['M14 2H6a2 2 0 0 0-2 2v16a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V8z', 'M14 2v6h6', 'M9 15l2 2 4-4'],
    camera: ['M23 7l-7 5 7 5V7z', 'M14 5H3a2 2 0 0 0-2 2v10a2 2 0 0 0 2 2h11a2 2 0 0 0 2-2V7a2 2 0 0 0-2-2z'],
    mic: ['M12 1a3 3 0 0 0-3 3v8a3 3 0 0 0 6 0V4a3 3 0 0 0-3-3z', 'M19 10v2a7 7 0 0 1-14 0v-2', 'M12 19v4', 'M8 23h8'],
    location: ['M21 10c0 7-9 13-9 13s-9-6-9-13a9 9 0 0 1 18 0z', 'M12 10a3 3 0 1 0 0 .01'],
    bell: ['M18 8A6 6 0 0 0 6 8c0 7-3 9-3 9h18s-3-2-3-9', 'M13.73 21a2 2 0 0 1-3.46 0'],
    clipboard: ['M16 4h2a2 2 0 0 1 2 2v14a2 2 0 0 1-2 2H6a2 2 0 0 1-2-2V6a2 2 0 0 1 2-2h2', 'M9 2h6a1 1 0 0 1 1 1v2a1 1 0 0 1-1 1H9a1 1 0 0 1-1-1V3a1 1 0 0 1 1-1z'],
    midi: ['M9 18V5l12-2v13', 'M6 18a3 3 0 1 0 0-6 3 3 0 0 0 0 6z', 'M18 16a3 3 0 1 0 0-6 3 3 0 0 0 0 6z']
  };

  const PERM_META = {
    geolocation: { label: 'Location', icon: ICONS.location },
    camera: { label: 'Camera', icon: ICONS.camera },
    microphone: { label: 'Microphone', icon: ICONS.mic },
    notifications: { label: 'Notifications', icon: ICONS.bell },
    clipboard: { label: 'Clipboard', icon: ICONS.clipboard },
    midi: { label: 'MIDI devices', icon: ICONS.midi }
  };

  const shell = document.getElementById('shell');

  if (mode === 'save_password') {
    const originUrl = qs.get('origin') || '';
    const initialUser = qs.get('user') || '';
    const initialPass = qs.get('pass') || '';

    let hostLabel = originUrl;
    try {
      const u = new URL(originUrl);
      hostLabel = u.host || originUrl;
    } catch (_) {}

    const respond = (decision, username, password) => {
      send({
        type: 'save_login_response',
        window_id: win,
        origin: originUrl,
        username: username || '',
        password: password || '',
        decision
      });
    };

    window.addEventListener('keydown', (e) => {
      if (e.key === 'Escape') respond(2, '', '');
    });

    const header = el('div', 'header');
    const originWrap = el('div', 'origin-wrap');
    const badge = el('div', 'favicon-badge');
    badge.appendChild(svgIcon(ICONS.lock, 15));
    const titleBox = el('div');
    titleBox.style.minWidth = '0';
    titleBox.appendChild(el('div', 'origin-text', hostLabel || 'This site'));
    titleBox.appendChild(el('div', 'sub-title', 'Save Password?'));
    originWrap.append(badge, titleBox);

    const closeBtn = el('button', 'close-btn');
    closeBtn.appendChild(svgIcon(ICONS.close, 15));
    closeBtn.addEventListener('click', () => respond(2, '', ''));
    header.append(originWrap, closeBtn);
    shell.appendChild(header);

    const body = el('div', 'perm-body');
    const uInput = document.createElement('input');
    uInput.type = 'text';
    uInput.value = initialUser;
    uInput.placeholder = 'Username';
    uInput.style.cssText = 'width:100%;padding:8px 10px;border-radius:8px;border:1px solid var(--border);background:var(--bg-elev);color:var(--text);font:inherit;';

    const pInput = document.createElement('input');
    pInput.type = 'password';
    pInput.value = initialPass;
    pInput.placeholder = 'Password';
    pInput.style.cssText = 'width:100%;padding:8px 10px;border-radius:8px;border:1px solid var(--border);background:var(--bg-elev);color:var(--text);font:inherit;';

    body.append(uInput, pInput);

    const actions = el('div', 'perm-actions');
    const neverBtn = el('button', 'btn', 'Never');
    neverBtn.addEventListener('click', () => respond(1, '', ''));
    const saveBtn = el('button', 'btn perm-btn-primary', 'Save');
    saveBtn.addEventListener('click', () => respond(0, uInput.value.trim(), pInput.value));
    actions.append(neverBtn, saveBtn);
    body.appendChild(actions);

    shell.appendChild(body);
    fitHeight('resize_password_prompt', 340);
    return;
  }

  if (mode === 'permission') {
    const reqId = Number(qs.get('req') || '0');
    const originUrl = qs.get('origin') || '';
    const permsCsv = qs.get('perms') || '';
    const permList = permsCsv.split(',').map((s) => s.trim()).filter(Boolean);

    let hostLabel = originUrl;
    try {
      const u = new URL(originUrl);
      hostLabel = u.host || originUrl;
    } catch (_) {}

    const respond = (decision, remember) => {
      send({
        type: 'permission_response',
        window_id: win,
        request_id: reqId,
        origin: originUrl,
        permissions: permList,
        decision,
        remember
      });
    };

    window.addEventListener('keydown', (e) => {
      if (e.key === 'Escape') respond(2, false);
    });

    const header = el('div', 'header');
    const originWrap = el('div', 'origin-wrap');
    const badge = el('div', 'favicon-badge');
    badge.appendChild(svgIcon(ICONS.globe, 15));
    const titleBox = el('div');
    titleBox.style.minWidth = '0';
    titleBox.appendChild(el('div', 'origin-text', hostLabel || 'This site'));
    titleBox.appendChild(el('div', 'sub-title', 'Permission Request'));
    originWrap.append(badge, titleBox);

    const closeBtn = el('button', 'close-btn');
    closeBtn.appendChild(svgIcon(ICONS.close, 15));
    closeBtn.addEventListener('click', () => respond(2, false));
    header.append(originWrap, closeBtn);
    shell.appendChild(header);

    const body = el('div', 'perm-body');
    body.appendChild(el('div', 'perm-prompt-title', (hostLabel || 'This site') + ' wants to:'));

    const list = el('div', 'perm-list');
    for (const p of permList) {
      const meta = PERM_META[p] || { label: p, icon: ICONS.sliders };
      const item = el('div', 'perm-item');
      const ic = el('div', 'row-icon');
      ic.appendChild(svgIcon(meta.icon, 16));
      item.append(ic, el('span', null, meta.label));
      list.appendChild(item);
    }
    body.appendChild(list);

    const remLabel = el('label', 'perm-remember');
    const remCheck = document.createElement('input');
    remCheck.type = 'checkbox';
    remCheck.checked = true;
    remLabel.append(remCheck, el('span', null, 'Remember this decision'));
    body.appendChild(remLabel);

    const actions = el('div', 'perm-actions');
    const blockBtn = el('button', 'btn', 'Block');
    blockBtn.addEventListener('click', () => respond(1, remCheck.checked));
    const allowBtn = el('button', 'btn perm-btn-primary', 'Allow');
    allowBtn.addEventListener('click', () => respond(0, remCheck.checked));
    actions.append(blockBtn, allowBtn);
    body.appendChild(actions);

    shell.appendChild(body);
    fitHeight('resize_permission_prompt', 340);
    return;
  }

  if (mode === 'cert') {
    let payload = { certs: [] };
    try {
      const rawB64 = qs.get('data') || '';
      const bin = atob(rawB64);
      const bytes = Uint8Array.from(bin, (c) => c.charCodeAt(0));
      payload = JSON.parse(new TextDecoder().decode(bytes));
    } catch (_) {}

    const certs = Array.isArray(payload.certs) ? payload.certs : [];
    const leaf = certs[0] || {
      display_name: 'Certificate',
      subject: { cn: '', o: '', ou: '', dn: '' },
      issuer: { cn: '', o: '', ou: '', dn: '' },
      valid_start_ms: 0,
      valid_expiry_ms: 0,
      sha256_cert: '',
      sha256_spki: '',
      serial: '',
      sig_alg: '',
      key_info: '',
      san: ''
    };

    const leafCn = (leaf.subject && leaf.subject.cn) || leaf.display_name || 'Certificate';
    let activeTab = 'general';
    let selectedCertIdx = 0; // index into `certs` (0 = leaf)
    let selectedFieldVal = '';
    let selectedFieldKey = '';

    const fmtDate = (ms) => {
      if (!ms) return '<Unknown>';
      try {
        return new Intl.DateTimeFormat(undefined, {
          weekday: 'long',
          year: 'numeric',
          month: 'long',
          day: 'numeric',
          hour: 'numeric',
          minute: '2-digit',
          second: '2-digit'
        }).format(new Date(ms));
      } catch (_) {
        return new Date(ms).toUTCString();
      }
    };

    const orNotPresent = (v) => (v && v.trim() ? v : '<Not Part Of Certificate>');

    const header = el('div', 'cert-header');
    header.appendChild(el('div', 'cert-title', 'Certificate Viewer: ' + leafCn));
    const closeBtn = el('button', 'close-btn');
    closeBtn.appendChild(svgIcon(ICONS.close, 15));
    closeBtn.addEventListener('click', () => send({ type: 'close_cert_viewer', window_id: win }));
    header.appendChild(closeBtn);
    shell.appendChild(header);

    const tabsBar = el('div', 'tabs-bar');
    const genTabBtn = el('button', 'tab-btn active', 'General');
    const detTabBtn = el('button', 'tab-btn', 'Details');
    tabsBar.append(genTabBtn, detTabBtn);
    shell.appendChild(tabsBar);

    const content = el('div', 'cert-content');
    shell.appendChild(content);

    const renderGeneral = () => {
      content.replaceChildren();
      const addSection = (title, rows) => {
        const sec = el('div');
        sec.appendChild(el('div', 'cert-section-title', title));
        const grid = el('div', 'cert-grid');
        for (const [k, v, mono] of rows) {
          grid.appendChild(el('div', 'cert-key', k));
          const valText = v || '<Not Part Of Certificate>';
          const cls = 'cert-val' + (v ? '' : ' muted') + (mono ? ' mono' : '');
          grid.appendChild(el('div', cls, valText));
        }
        sec.appendChild(grid);
        content.appendChild(sec);
      };

      const s = leaf.subject || {};
      const i = leaf.issuer || {};
      addSection('Issued To', [
        ['Common Name (CN)', s.cn, false],
        ['Organization (O)', s.o, false],
        ['Organizational Unit (OU)', s.ou, false]
      ]);
      addSection('Issued By', [
        ['Common Name (CN)', i.cn, false],
        ['Organization (O)', i.o, false],
        ['Organizational Unit (OU)', i.ou, false]
      ]);
      addSection('Validity Period', [
        ['Issued On', fmtDate(leaf.valid_start_ms), false],
        ['Expires On', fmtDate(leaf.valid_expiry_ms), false]
      ]);
      addSection('SHA-256 Fingerprints', [
        ['Certificate', leaf.sha256_cert, true],
        ['Public Key', leaf.sha256_spki, true]
      ]);
      fitHeight('resize_cert_viewer', 520);
    };

    const renderDetails = () => {
      content.replaceChildren();
      const cur = certs[selectedCertIdx] || leaf;
      const curCn = (cur.subject && cur.subject.cn) || cur.display_name || 'Certificate';

      const hierSec = el('div');
      hierSec.appendChild(el('div', 'cert-section-title', 'Certificate Hierarchy'));
      const hierBox = el('div', 'box-panel hier-box');
      // Display root/intermediate top-down to leaf (reverse order of `certs`)
      const order = certs.map((_, idx) => idx).reverse();
      order.forEach((certIdx, depth) => {
        const c = certs[certIdx];
        const name = (c.subject && c.subject.cn) || c.display_name || 'Certificate';
        const row = el('div', 'tree-row' + (certIdx === selectedCertIdx ? ' selected' : ''));
        row.style.paddingLeft = (10 + depth * 18) + 'px';
        row.appendChild(el('span', 'tree-caret', depth < order.length - 1 ? '\u25BE' : ''));
        row.appendChild(el('span', null, name));
        row.addEventListener('click', () => {
          selectedCertIdx = certIdx;
          selectedFieldKey = '';
          selectedFieldVal = '';
          renderDetails();
        });
        hierBox.appendChild(row);
      });
      hierSec.appendChild(hierBox);
      content.appendChild(hierSec);

      const fieldsSec = el('div');
      fieldsSec.appendChild(el('div', 'cert-section-title', 'Certificate Fields'));
      const fieldsBox = el('div', 'box-panel fields-box');

      const addTreeRow = (label, depth, caret, valueOnSelect) => {
        const key = depth + ':' + label;
        const row = el('div', 'tree-row' + (selectedFieldKey === key ? ' selected' : ''));
        row.style.paddingLeft = (10 + depth * 16) + 'px';
        row.appendChild(el('span', 'tree-caret', caret || ''));
        row.appendChild(el('span', null, label));
        row.addEventListener('click', () => {
          selectedFieldKey = key;
          selectedFieldVal = valueOnSelect || '';
          renderDetails();
        });
        fieldsBox.appendChild(row);
      };

      addTreeRow(curCn, 0, '\u25BE', curCn);
      addTreeRow('Certificate', 1, '\u25BE', '');
      addTreeRow('Version', 2, '', '3 (0x2)');
      addTreeRow('Serial Number', 2, '', cur.serial || '');
      addTreeRow('Certificate Signature Algorithm', 2, '', cur.sig_alg || '');
      addTreeRow('Issuer', 2, '', (cur.issuer && cur.issuer.dn) || '');
      addTreeRow('Validity', 2, '\u25BE', '');
      addTreeRow('Not Before', 3, '', fmtDate(cur.valid_start_ms));
      addTreeRow('Not After', 3, '', fmtDate(cur.valid_expiry_ms));
      addTreeRow('Subject', 2, '', (cur.subject && cur.subject.dn) || '');
      addTreeRow('Subject Public Key Info', 2, '', cur.key_info || '');
      if (cur.san) {
        addTreeRow('Subject Alternative Name', 2, '', cur.san);
      }

      fieldsSec.appendChild(fieldsBox);
      content.appendChild(fieldsSec);

      const valSec = el('div');
      valSec.appendChild(el('div', 'cert-section-title', 'Field Value'));
      const valBox = el('div', 'box-panel value-box', selectedFieldVal);
      valSec.appendChild(valBox);
      content.appendChild(valSec);

      const footer = el('div', 'cert-footer');
      const exportBtn = el('button', 'btn', 'Export...');
      exportBtn.addEventListener('click', () => {
        send({ type: 'export_cert_pem', window_id: win, cert_index: selectedCertIdx });
      });
      footer.appendChild(exportBtn);
      content.appendChild(footer);
      fitHeight('resize_cert_viewer', 520);
    };

    genTabBtn.addEventListener('click', () => {
      if (activeTab === 'general') return;
      activeTab = 'general';
      genTabBtn.classList.add('active');
      detTabBtn.classList.remove('active');
      renderGeneral();
    });
    detTabBtn.addEventListener('click', () => {
      if (activeTab === 'details') return;
      activeTab = 'details';
      detTabBtn.classList.add('active');
      genTabBtn.classList.remove('active');
      renderDetails();
    });

    renderGeneral();
    return;
  }

  // Default: mode === 'siteinfo'
  const originUrl = qs.get('origin') || '';
  const secure = qs.get('secure') || 'insecure';
  const certValid = qs.get('cert_valid') === '1';
  const blocker = (qs.get('blocker') || 'strong').toLowerCase();
  const blockedCount = qs.get('blocked') || '0';
  let sitePerms = {};
  try {
    sitePerms = JSON.parse(qs.get('perms') || '{}') || {};
  } catch (_) {}

  let hostLabel = originUrl;
  try {
    const u = new URL(originUrl);
    hostLabel = u.host || u.pathname.replace(/^\/+/, '') || originUrl;
  } catch (_) {}

  let viewMode = 'main'; // 'main' | 'security'
  let jsEnabled = true;
  let activeLevel = blocker;

  const renderSiteInfo = () => {
    shell.replaceChildren();

    const header = el('div', 'header');
    const originWrap = el('div', 'origin-wrap');
    const badge = el('div', 'favicon-badge');
    badge.appendChild(svgIcon(ICONS.globe, 15));
    const titleBox = el('div');
    titleBox.style.minWidth = '0';
    titleBox.appendChild(el('div', 'origin-text', hostLabel || 'kestrel'));
    if (viewMode === 'security') {
      titleBox.appendChild(el('div', 'sub-title', 'Security'));
    }
    originWrap.append(badge, titleBox);

    const closeBtn = el('button', 'close-btn');
    closeBtn.appendChild(svgIcon(ICONS.close, 15));
    closeBtn.addEventListener('click', () => send({ type: 'close_popover', window_id: win }));
    header.append(originWrap, closeBtn);
    shell.appendChild(header);

    if (viewMode === 'security') {
      const body = el('div', 'security-body');
      const statusHead = el('div', 'sec-status-head');
      const iconWrap = el(
        'div',
        'row-icon ' + (secure === 'secure' ? 'secure' : secure === 'internal' ? 'internal' : 'insecure')
      );
      iconWrap.style.marginTop = '2px';
      iconWrap.appendChild(svgIcon(secure === 'insecure' ? ICONS.warn : ICONS.lock, 18));

      const statusCopy = el('div');
      const statusTitle =
        secure === 'internal'
          ? 'Internal Kestrel page'
          : secure === 'secure'
            ? 'Connection is secure'
            : 'Connection is not secure';
      const statusDesc =
        secure === 'internal'
          ? 'This page is served directly by Kestrel from trusted local resources.'
          : secure === 'secure'
            ? 'Your information (for example, passwords or credit card numbers) is private when it is sent to this site.'
            : 'Information you send or receive on this site could be read by others on the network.';
      statusCopy.appendChild(el('div', 'sec-status-title', statusTitle));
      statusCopy.appendChild(el('div', 'sec-status-desc', statusDesc));
      statusHead.append(iconWrap, statusCopy);
      body.appendChild(statusHead);

      if (secure !== 'internal' && (certValid || secure === 'secure')) {
        const certRow = el('div', 'row');
        const left = el('div', 'row-left');
        const cIcon = el('div', 'row-icon');
        cIcon.appendChild(svgIcon(ICONS.cert, 16));
        left.append(
          cIcon,
          el('div', 'row-label', certValid ? 'Certificate is valid' : 'Certificate details')
        );
        const right = el('div', 'row-right');
        right.appendChild(svgIcon(ICONS.ext, 14));
        certRow.append(left, right);
        certRow.addEventListener('click', () => {
          send({ type: 'open_cert_viewer', window_id: win, dark });
        });
        body.appendChild(certRow);
      }

      const actions = el('div', 'sec-actions');
      const backBtn = el('button', 'btn', 'Back');
      backBtn.addEventListener('click', () => {
        viewMode = 'main';
        renderSiteInfo();
      });
      actions.appendChild(backBtn);
      body.appendChild(actions);

      shell.appendChild(body);
      fitHeight('resize_popover', 344);
      return;
    }

    // Main Site Info view
    const sec1 = el('div', 'section');

    const secRow = el('div', 'row');
    const secLeft = el('div', 'row-left');
    const secIcon = el(
      'div',
      'row-icon ' + (secure === 'secure' ? 'secure' : secure === 'internal' ? 'internal' : 'insecure')
    );
    secIcon.appendChild(svgIcon(secure === 'insecure' ? ICONS.warn : ICONS.lock, 16));
    const secText =
      secure === 'internal'
        ? 'Internal Kestrel Page'
        : secure === 'secure'
          ? 'Secure Connection'
          : 'Connection Not Secure';
    secLeft.append(secIcon, el('div', 'row-label', secText));
    const secRight = el('div', 'row-right');
    secRight.appendChild(svgIcon(ICONS.chevron, 14));
    secRow.append(secLeft, secRight);
    secRow.addEventListener('click', () => {
      viewMode = 'security';
      renderSiteInfo();
    });
    sec1.appendChild(secRow);

    const cookieRow = el('div', 'row');
    const cookieLeft = el('div', 'row-left');
    const cookieIcon = el('div', 'row-icon');
    cookieIcon.appendChild(svgIcon(ICONS.cookie, 16));
    cookieLeft.append(cookieIcon, el('div', 'row-label', 'Cookies and Site Data'));
    const cookieRight = el('div', 'row-right');
    cookieRight.appendChild(svgIcon(ICONS.chevron, 14));
    cookieRow.append(cookieLeft, cookieRight);
    cookieRow.addEventListener('click', () => {
      send({ type: 'open_internal', window_id: win, page: 'settings' });
      send({ type: 'close_popover', window_id: win });
    });
    sec1.appendChild(cookieRow);
    shell.appendChild(sec1);

    shell.appendChild(el('div', 'divider'));

    const sec2 = el('div', 'section');

    const settingsRow = el('div', 'row');
    const sLeft = el('div', 'row-left');
    const sIcon = el('div', 'row-icon');
    sIcon.appendChild(svgIcon(ICONS.sliders, 16));
    sLeft.append(sIcon, el('div', 'row-label', 'Site Settings...'));
    const sRight = el('div', 'row-right');
    sRight.appendChild(svgIcon(ICONS.ext, 14));
    settingsRow.append(sLeft, sRight);
    settingsRow.addEventListener('click', () => {
      send({ type: 'open_internal', window_id: win, page: 'settings' });
      send({ type: 'close_popover', window_id: win });
    });
    sec2.appendChild(settingsRow);

    const jsRow = el('div', 'row');
    const jsLeft = el('div', 'row-left');
    const jsIcon = el('div', 'row-icon');
    jsIcon.appendChild(svgIcon(ICONS.code, 16));
    jsLeft.append(jsIcon, el('div', 'row-label', 'JavaScript'));
    const jsSwitch = el('div', 'switch on');
    jsRow.append(jsLeft, jsSwitch);
    jsRow.addEventListener('click', () => {
      jsEnabled = !jsEnabled;
      jsSwitch.classList.toggle('on', jsEnabled);
      send({ type: 'toggle_js', window_id: win, enabled: jsEnabled });
    });
    sec2.appendChild(jsRow);
    shell.appendChild(sec2);

    if (secure !== 'internal') {
      shell.appendChild(el('div', 'divider'));
      const permSec = el('div', 'section');
      permSec.appendChild(el('div', 'perm-sec-header', 'Permissions'));
      const permScroll = el('div', 'perm-scroll');

      const permKeys = ['geolocation', 'camera', 'microphone', 'notifications', 'clipboard', 'midi'];
      for (const pKey of permKeys) {
        const meta = PERM_META[pKey];
        let curState = sitePerms[pKey] || 'ask';

        const pRow = el('div', 'row');
        const pLeft = el('div', 'row-left');
        const pIcon = el('div', 'row-icon');
        pIcon.appendChild(svgIcon(meta.icon, 15));
        pLeft.append(pIcon, el('div', 'row-label', meta.label));

        const pRight = el('div', 'row-right');
        const stateText = (s) => (s === 'allow' ? 'Allowed' : s === 'block' ? 'Blocked' : 'Ask');
        const stateEl = el(
          'span',
          'perm-state-label' + (curState === 'allow' ? ' allowed' : curState === 'block' ? ' blocked' : ''),
          stateText(curState)
        );
        const sw = el('div', 'switch' + (curState === 'allow' ? ' on' : ''));
        pRight.append(stateEl, sw);
        pRow.append(pLeft, pRight);

        pRow.addEventListener('click', () => {
          curState = curState === 'allow' ? 'block' : 'allow';
          sitePerms[pKey] = curState;
          sw.classList.toggle('on', curState === 'allow');
          stateEl.textContent = stateText(curState);
          stateEl.className =
            'perm-state-label' + (curState === 'allow' ? ' allowed' : ' blocked');
          send({
            type: 'set_site_permission',
            window_id: win,
            origin: originUrl,
            permission: pKey,
            decision: curState
          });
        });

        permScroll.appendChild(pRow);
      }
      permSec.appendChild(permScroll);
      shell.appendChild(permSec);
    }

    shell.appendChild(el('div', 'divider'));

    const blockerSec = el('div', 'blocker-section');
    blockerSec.appendChild(el('div', 'blocker-title', 'Ad and Tracker Blocker'));

    const seg = el('div', 'segmented');
    const levels = [
      ['off', 'Off'],
      ['light', 'Light'],
      ['strong', 'Strong'],
      ['aggressive', 'Aggressive']
    ];
    const segBtns = [];
    for (const [id, label] of levels) {
      const btn = el('button', 'seg-btn' + (activeLevel === id ? ' active' : ''));
      if (activeLevel === id) {
        btn.appendChild(el('span', 'seg-dot'));
      }
      btn.appendChild(el('span', null, label));
      btn.addEventListener('click', () => {
        activeLevel = id;
        for (const [b, bid, blabel] of segBtns) {
          b.classList.toggle('active', bid === id);
          b.replaceChildren();
          if (bid === id) b.appendChild(el('span', 'seg-dot'));
          b.appendChild(el('span', null, blabel));
        }
        send({ type: 'set_blocker_level', window_id: win, level: id });
      });
      segBtns.push([btn, id, label]);
      seg.appendChild(btn);
    }
    blockerSec.appendChild(seg);

    const statRow = el('div', 'stat-row');
    statRow.appendChild(el('div', 'stat-num', blockedCount));
    statRow.appendChild(el('div', 'stat-label', 'Requests blocked'));
    blockerSec.appendChild(statRow);

    const bar = el('div', 'stat-bar');
    bar.appendChild(el('div', 'stat-bar-fill'));
    blockerSec.appendChild(bar);

    const hint = el('div', 'hint-card');
    hint.appendChild(document.createTextNode('If the page appears broken, try turning off blocking and extensions. '));
    const reportLink = el('span', 'hint-link', 'Reload page');
    reportLink.addEventListener('click', () => {
      send({ type: 'reload', window_id: win });
      send({ type: 'close_popover', window_id: win });
    });
    hint.appendChild(reportLink);
    blockerSec.appendChild(hint);

    const footer = el('div', 'footer');
    const reportBtn = el('button', 'btn');
    reportBtn.appendChild(svgIcon(ICONS.chart, 14));
    reportBtn.appendChild(el('span', null, 'Privacy Report'));
    reportBtn.addEventListener('click', () => {
      send({ type: 'open_internal', window_id: win, page: 'settings' });
      send({ type: 'close_popover', window_id: win });
    });

    const gearBtn = el('button', 'btn btn-icon');
    gearBtn.appendChild(svgIcon(ICONS.gear, 14));
    gearBtn.addEventListener('click', () => {
      send({ type: 'open_internal', window_id: win, page: 'settings' });
      send({ type: 'close_popover', window_id: win });
    });

    footer.append(reportBtn, gearBtn);
    blockerSec.appendChild(footer);
    shell.appendChild(blockerSec);
    fitHeight('resize_popover', 344);
  };

  renderSiteInfo();
})();
</script>
</body>
</html>
"#
}

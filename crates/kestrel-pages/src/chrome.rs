//! Embedded HTML/CSS/JS for the `kestrel://chrome` top bar UI.

/// Returns the HTML document for `kestrel://chrome`.
pub fn render_chrome_html() -> &'static str {
    CHROME_HTML
}

const CHROME_HTML: &str = r#"<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8" />
<title>Kestrel Chrome</title>
<style>
  * { box-sizing: border-box; margin: 0; padding: 0; user-select: none; }
  html, body {
    width: 100%;
    height: 92px;
    overflow: hidden;
    font-family: -apple-system, BlinkMacSystemFont, "SF Pro Text", "Segoe UI", sans-serif;
    background: linear-gradient(90deg, #e7d7f4 0%, #f2e2f2 45%, #f5e6ea 75%, #eadbf2 100%);
    color: #18181b;
  }
  body.dark, body.incognito {
    background: linear-gradient(90deg, #1b1726 0%, #211a2e 50%, #1d1928 100%);
    color: #f4f4f5;
  }
  .incognito-badge {
    height: 26px;
    padding: 0 10px;
    border-radius: 999px;
    background: #2e1065;
    color: #e9d5ff;
    border: 1px solid rgba(192,132,252,0.35);
    font-size: 11.5px;
    font-weight: 600;
    display: none;
    align-items: center;
    gap: 5px;
    flex-shrink: 0;
  }
  body.incognito .incognito-badge {
    display: inline-flex;
  }
  .shell {
    display: flex;
    flex-direction: column;
    height: 92px;
    width: 100%;
  }

  /* Top Row: Tab Strip */
  .tabstrip {
    height: 42px;
    display: flex;
    align-items: center;
    padding: 6px 12px 4px 12px;
    gap: 6px;
    -webkit-app-region: drag;
  }
  body.os-macos .tabstrip {
    padding-left: 90px;
  }
  .tabstrip-spacer {
    flex: 1;
    height: 100%;
    min-width: 16px;
  }
  .window-controls {
    display: inline-flex;
    align-items: center;
    gap: 2px;
    margin-left: 4px;
    flex-shrink: 0;
    -webkit-app-region: no-drag;
  }
  body.os-macos .window-controls {
    display: none;
  }
  .win-btn {
    width: 34px;
    height: 28px;
    border-radius: 6px;
    border: none;
    background: transparent;
    color: inherit;
    padding: 0;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    cursor: pointer;
    opacity: 0.78;
    transition: background 0.12s, color 0.12s, opacity 0.12s;
    -webkit-app-region: no-drag;
  }
  .win-btn:hover { background: rgba(0,0,0,0.08); opacity: 1; }
  body.dark .win-btn:hover { background: rgba(255,255,255,0.12); }
  .win-btn.win-close:hover { background: #e81123; color: #ffffff; opacity: 1; }
  .win-btn svg {
    width: 11px;
    height: 11px;
    stroke: currentColor;
    stroke-width: 1.4;
    fill: none;
  }
  .icon-btn {
    width: 28px;
    height: 28px;
    border: none;
    border-radius: 999px;
    background: transparent;
    color: inherit;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    cursor: pointer;
    opacity: 0.78;
    transition: background 0.15s, opacity 0.15s;
    flex-shrink: 0;
    -webkit-app-region: no-drag;
  }
  .icon-btn:hover { background: rgba(255,255,255,0.55); opacity: 1; }
  body.dark .icon-btn:hover { background: rgba(255,255,255,0.1); }
  .icon-btn:disabled { opacity: 0.3; cursor: default; background: transparent; }
  @keyframes kestrel-spin { to { transform: rotate(360deg); } }
  .icon-btn.loading svg { animation: kestrel-spin 0.75s linear infinite; color: #9333ea; }
  body.dark .icon-btn.loading svg { color: #c084fc; }

  .tabs {
    display: flex;
    align-items: center;
    gap: 5px;
    flex: 0 1 auto;
    min-width: 0;
    overflow: hidden;
    -webkit-app-region: no-drag;
  }

  .tab {
    height: 30px;
    flex: 1 1 195px;
    min-width: 36px;
    max-width: 195px;
    padding: 0 8px 0 9px;
    border-radius: 999px;
    background: rgba(255,255,255,0.55);
    color: #3f3f46;
    display: inline-flex;
    align-items: center;
    gap: 6px;
    font-size: 12.5px;
    font-weight: 500;
    cursor: pointer;
    transition: background 0.15s, box-shadow 0.15s;
    overflow: hidden;
    -webkit-app-region: no-drag;
  }
  .tab:hover { background: rgba(255,255,255,0.82); }
  .tab.active {
    background: #ffffff;
    color: #18181b;
    font-weight: 600;
    box-shadow: 0 1px 4px rgba(0,0,0,0.08);
  }
  body.dark .tab {
    background: rgba(255,255,255,0.08);
    color: #d4d4d8;
  }
  body.dark .tab.active {
    background: #27272a;
    color: #ffffff;
  }
  .tab-dot {
    width: 14px;
    height: 14px;
    border-radius: 999px;
    background: #18181b;
    color: #fff;
    font-size: 9px;
    font-weight: 700;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    flex-shrink: 0;
  }
  body.dark .tab-dot { background: #a855f7; }
  .tab-title {
    flex: 1;
    min-width: 0;
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
  }
  .tab-close {
    width: 16px;
    height: 16px;
    border: none;
    border-radius: 999px;
    background: transparent;
    color: inherit;
    opacity: 0.55;
    font-size: 13px;
    line-height: 1;
    cursor: pointer;
    display: inline-flex;
    align-items: center;
    justify-content: center;
  }
  .tab-close:hover { background: rgba(0,0,0,0.08); opacity: 1; }
  body.dark .tab-close:hover { background: rgba(255,255,255,0.15); }

  .newtab-btn {
    width: 26px;
    height: 26px;
    border: none;
    border-radius: 999px;
    background: transparent;
    color: inherit;
    font-size: 17px;
    cursor: pointer;
    -webkit-app-region: no-drag;
    opacity: 0.7;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    flex-shrink: 0;
    -webkit-app-region: no-drag;
  }
  .newtab-btn:hover { background: rgba(255,255,255,0.55); opacity: 1; }

  /* Bottom Row: Rounded Toolbar */
  .toolbar {
    height: 50px;
    background: #ffffff;
    border-radius: 16px 16px 0 0;
    box-shadow: 0 -1px 6px rgba(0,0,0,0.05);
    display: flex;
    align-items: center;
    padding: 0 12px;
    gap: 6px;
  }
  body.dark .toolbar {
    background: #18181b;
    border-top: 1px solid #27272a;
  }

  .omnibox {
    flex: 1;
    min-width: 120px;
    height: 34px;
    border-radius: 999px;
    background: #f5f5f7;
    border: 1px solid #e4e4e7;
    display: flex;
    align-items: center;
    padding: 0 12px;
    gap: 8px;
    margin: 0 6px;
    transition: border-color 0.15s, background 0.15s;
  }
  .omnibox:focus-within {
    background: #ffffff;
    border-color: #c084fc;
    box-shadow: 0 0 0 3px rgba(168,85,247,0.12);
  }
  body.dark .omnibox {
    background: #27272a;
    border-color: #3f3f46;
  }
  body.dark .omnibox:focus-within {
    background: #18181b;
    border-color: #a855f7;
  }
  .omnibox input {
    flex: 1;
    min-width: 0;
    border: none;
    outline: none;
    background: transparent;
    color: inherit;
    font-size: 13px;
    user-select: text;
  }
  .ssl-btn {
    width: 24px;
    height: 24px;
    border: none;
    border-radius: 999px;
    background: transparent;
    color: inherit;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    cursor: pointer;
    opacity: 0.78;
    transition: background 0.12s, opacity 0.12s;
    flex-shrink: 0;
  }
  .ssl-btn:hover { background: rgba(0,0,0,0.08); opacity: 1; }
  body.dark .ssl-btn:hover { background: rgba(255,255,255,0.12); }
  .ssl-btn.secure { color: #16a34a; opacity: 1; }
  body.dark .ssl-btn.secure { color: #4ade80; }
  .ssl-btn.insecure { color: #dc2626; opacity: 1; }
  body.dark .ssl-btn.insecure { color: #f87171; }

  .theme-pill {
    height: 30px;
    padding: 3px;
    border-radius: 999px;
    background: #f1f2f5;
    display: inline-flex;
    align-items: center;
    gap: 2px;
    cursor: pointer;
    border: none;
  }
  body.dark .theme-pill { background: #27272a; }
  .theme-opt {
    width: 24px;
    height: 24px;
    border-radius: 999px;
    display: inline-flex;
    align-items: center;
    justify-content: center;
    color: #71717a;
  }
  .theme-opt.active {
    background: #18181b;
    color: #ffffff;
  }
  body.dark .theme-opt.active {
    background: #ffffff;
    color: #18181b;
  }
  .profile-wrap {
    position: relative;
    display: inline-flex;
    align-items: center;
  }
  .profile-btn {
    height: 30px;
    padding: 0 10px;
    border-radius: 999px;
    border: 1px solid #e4e4e7;
    background: #f5f5f7;
    color: inherit;
    font-size: 12px;
    font-weight: 600;
    cursor: pointer;
    display: inline-flex;
    align-items: center;
    gap: 6px;
  }
  body.dark .profile-btn {
    background: #27272a;
    border-color: #3f3f46;
  }
  .profile-menu {
    position: fixed;
    top: 86px;
    right: 12px;
    width: 220px;
    background: #ffffff;
    color: #18181b;
    border: 1px solid #e4e4e7;
    border-radius: 12px;
    box-shadow: 0 8px 24px rgba(0,0,0,0.14);
    padding: 6px;
    display: none;
    flex-direction: column;
    gap: 2px;
    z-index: 9999;
  }
  body.dark .profile-menu {
    background: #18181b;
    color: #f4f4f5;
    border-color: #3f3f46;
  }
  .profile-menu.open { display: flex; }
  .menu-item {
    border: none;
    background: transparent;
    color: inherit;
    text-align: left;
    padding: 7px 10px;
    border-radius: 8px;
    font-size: 12.5px;
    cursor: pointer;
    display: flex;
    align-items: center;
    justify-content: space-between;
  }
  .menu-item:hover { background: rgba(168,85,247,0.12); }
  .menu-sep { height: 1px; background: #e4e4e7; margin: 4px 0; }
  body.dark .menu-sep { background: #3f3f46; }
</style>
</head>
<body>
<div class="shell">
  <div class="tabstrip">
    <button class="icon-btn" id="home-btn" title="Home">
      <svg width="15" height="15" viewBox="0 0 24 24" fill="currentColor"><path d="M12 3l9 8h-3v9h-5v-6H11v6H6v-9H3l9-8z"/></svg>
    </button>
    <div class="tabs" id="tabs"></div>
    <button class="newtab-btn" id="newtab-btn" title="New Tab">+</button>
    <div class="tabstrip-spacer"></div>
    <span class="incognito-badge" id="incognito-badge" title="Incognito Mode">
      <svg width="13" height="13" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M3 11h18M5 11l2-6h10l2 6"/><circle cx="7.5" cy="16" r="2.5"/><circle cx="16.5" cy="16" r="2.5"/><path d="M10 16h4"/></svg>
      <span>Incognito</span>
    </span>
    <div class="window-controls" aria-label="Window controls">
      <button class="win-btn win-min" id="win-min-btn" title="Minimize" aria-label="Minimize window">
        <svg viewBox="0 0 12 12"><path d="M2 6h8"/></svg>
      </button>
      <button class="win-btn win-max" id="win-max-btn" title="Maximize" aria-label="Maximize window">
        <svg viewBox="0 0 12 12"><rect x="2.2" y="2.2" width="7.6" height="7.6"/></svg>
      </button>
      <button class="win-btn win-close" id="win-close-btn" title="Close" aria-label="Close window">
        <svg viewBox="0 0 12 12"><path d="M2.5 2.5l7 7M9.5 2.5l-7 7"/></svg>
      </button>
    </div>
  </div>
  <div class="toolbar">
    <button class="icon-btn" id="back-btn" title="Back">
      <svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2"><path d="M15 18l-6-6 6-6"/></svg>
    </button>
    <button class="icon-btn" id="fwd-btn" title="Forward">
      <svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2"><path d="M9 18l6-6-6-6"/></svg>
    </button>
    <button class="icon-btn" id="reload-btn" title="Reload">
      <svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M21 12a9 9 0 1 1-3-6.7L21 8"/><path d="M21 3v5h-5"/></svg>
    </button>
    <form class="omnibox" id="omnibox-form">
      <button type="button" class="ssl-btn" id="ssl-btn" title="View site information">
        <svg width="14" height="14" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><rect x="4" y="11" width="16" height="10" rx="2"/><path d="M8 11V7a4 4 0 0 1 8 0v4"/></svg>
      </button>
      <input id="omnibox-input" type="text" spellcheck="false" placeholder="Search or enter URL..." />
    </form>
    <button class="theme-pill" id="theme-btn" title="Toggle Theme">
      <span class="theme-opt active" id="sun-opt">
        <svg width="13" height="13" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><circle cx="12" cy="12" r="4"/><path d="M12 2v2M12 20v2M4.9 4.9l1.4 1.4M17.7 17.7l1.4 1.4M2 12h2M20 12h2M4.9 19.1l1.4-1.4M17.7 6.3l1.4-1.4"/></svg>
      </span>
      <span class="theme-opt" id="moon-opt">
        <svg width="13" height="13" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M21 12.8A9 9 0 1 1 11.2 3a7 7 0 0 0 9.8 9.8z"/></svg>
      </span>
    </button>
    <div class="profile-wrap">
      <button class="profile-btn" id="profile-btn" title="Profiles &amp; Menu">
        <span id="profile-label">Default</span>
        <svg width="11" height="11" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2"><path d="M6 9l6 6 6-6"/></svg>
      </button>
    </div>
  </div>
</div>
<div class="profile-menu" id="profile-menu"></div>
<script>
  const params = new URLSearchParams(location.search);
  const winId = Number(params.get('win') || '1');
  const osName = params.get('os') || 'macos';
  document.body.classList.add('os-' + osName);
  function send(action) {
    console.debug('__KESTREL_IPC__:' + JSON.stringify(action));
  }

  document.getElementById('win-close-btn').onclick = () => send({ type: 'close_window', window_id: winId });
  document.getElementById('win-min-btn').onclick = () => send({ type: 'minimize_window', window_id: winId });
  document.getElementById('win-max-btn').onclick = () => send({ type: 'maximize_window', window_id: winId });
  document.getElementById('back-btn').onclick = () => send({ type: 'back', window_id: winId });
  document.getElementById('fwd-btn').onclick = () => send({ type: 'forward', window_id: winId });
  document.getElementById('reload-btn').onclick = () => send({ type: 'reload', window_id: winId });
  document.getElementById('home-btn').onclick = () => send({ type: 'home', window_id: winId });
  document.getElementById('newtab-btn').onclick = () => send({ type: 'new_tab', window_id: winId });
  document.getElementById('theme-btn').onclick = () => send({ type: 'toggle_theme', window_id: winId });
  const tabstrip = document.querySelector('.tabstrip');
  let dragStart = null;
  tabstrip.addEventListener('mousedown', (e) => {
    if (e.button !== 0) return;
    if (e.target.closest('button, .tab, input, a')) return;
    dragStart = { x: e.screenX, y: e.screenY };
  });
  window.addEventListener('mousemove', (e) => {
    if (!dragStart) return;
    const dx = e.screenX - dragStart.x;
    const dy = e.screenY - dragStart.y;
    if (dx * dx + dy * dy >= 9) {
      dragStart = null;
      send({ type: 'start_drag', window_id: winId });
    }
  });
  window.addEventListener('mouseup', () => { dragStart = null; });
  tabstrip.addEventListener('dblclick', (e) => {
    dragStart = null;
    if (e.target.closest('button, .tab, input, a')) return;
    send({ type: 'maximize_window', window_id: winId });
  });
  tabstrip.addEventListener('contextmenu', (e) => {
    if (e.target.closest('button, .tab, input, a')) return;
    e.preventDefault();
    send({ type: 'tabstrip_context_menu', window_id: winId });
  });

  const profileBtn = document.getElementById('profile-btn');
  profileBtn.onclick = (e) => {
    e.stopPropagation();
    const rect = profileBtn.getBoundingClientRect();
    send({
      type: 'open_profile_menu',
      window_id: winId,
      x: Math.round(rect.right),
      y: Math.round(rect.bottom + 4)
    });
  };

  const sslBtn = document.getElementById('ssl-btn');
  sslBtn.onclick = (e) => {
    e.stopPropagation();
    const rect = sslBtn.getBoundingClientRect();
    send({
      type: 'open_site_info',
      window_id: winId,
      x: Math.round(rect.left),
      y: Math.round(rect.bottom + 8)
    });
  };

  const form = document.getElementById('omnibox-form');
  const input = document.getElementById('omnibox-input');
  let omniboxJustFocused = false;
  input.onfocus = () => {
    omniboxJustFocused = true;
    input.select();
  };
  input.onmouseup = (e) => {
    if (omniboxJustFocused) {
      e.preventDefault();
      omniboxJustFocused = false;
    }
  };
  input.onblur = () => {
    omniboxJustFocused = false;
  };
  form.onsubmit = (e) => {
    e.preventDefault();
    send({ type: 'omnibox_submit', window_id: winId, input: input.value });
    input.blur();
  };

  window.__kestrelFocusOmnibox = () => {
    input.focus();
    input.select();
  };

  window.addEventListener('keydown', (e) => {
    const mod = osName === 'macos' ? e.metaKey : e.ctrlKey;
    if (mod && !e.altKey) {
      const k = e.key.toLowerCase();
      if (k === 't' && !e.shiftKey) { e.preventDefault(); send({ type: 'new_tab', window_id: winId }); }
      else if (k === 'w' && !e.shiftKey) {
        e.preventDefault();
        if (window.__kestrelActiveTabId) send({ type: 'close_tab', tab_id: window.__kestrelActiveTabId });
      }
      else if (k === 'w' && e.shiftKey) { e.preventDefault(); send({ type: 'close_window', window_id: winId }); }
      else if (k === 'n' && !e.shiftKey) { e.preventDefault(); send({ type: 'new_window' }); }
      else if (k === 'n' && e.shiftKey) { e.preventDefault(); send({ type: 'new_incognito_window' }); }
      else if (k === 'l') { e.preventDefault(); window.__kestrelFocusOmnibox(); }
      else if (k === 'r' && !e.shiftKey) { e.preventDefault(); send({ type: 'reload', window_id: winId }); }
      else if (k === 'r' && e.shiftKey) { e.preventDefault(); send({ type: 'force_reload', window_id: winId }); }
      else if (k === '[') { e.preventDefault(); send({ type: 'back', window_id: winId }); }
      else if (k === ']') { e.preventDefault(); send({ type: 'forward', window_id: winId }); }
      else if (k === '=' || k === '+') { e.preventDefault(); send({ type: 'zoom_in', window_id: winId }); }
      else if (k === '-') { e.preventDefault(); send({ type: 'zoom_out', window_id: winId }); }
      else if (k === '0') { e.preventDefault(); send({ type: 'zoom_reset', window_id: winId }); }
      else if (k === 'y') { e.preventDefault(); send({ type: 'open_internal', window_id: winId, page: 'history' }); }
    } else if (mod && e.altKey && e.key.toLowerCase() === 'i') {
      e.preventDefault();
      send({ type: 'open_devtools', window_id: winId });
    } else if (e.key === 'F12') {
      e.preventDefault();
      send({ type: 'open_devtools', window_id: winId });
    } else if (e.key === 'F5') {
      e.preventDefault();
      send({ type: 'reload', window_id: winId });
    }
  });

  window.__kestrelUpdateState = (state) => {
    window.__kestrelActiveTabId = state.active_tab || null;
    const isDark = state.dark || state.incognito;
    document.body.classList.toggle('dark', isDark);
    document.body.classList.toggle('incognito', !!state.incognito);
    document.getElementById('sun-opt').classList.toggle('active', !isDark);
    document.getElementById('moon-opt').classList.toggle('active', isDark);
    document.getElementById('back-btn').disabled = !state.can_go_back;
    document.getElementById('fwd-btn').disabled = !state.can_go_forward;
    const reloadBtn = document.getElementById('reload-btn');
    const isLoading = !!state.loading;
    if (reloadBtn.dataset.loading !== String(isLoading)) {
      reloadBtn.dataset.loading = String(isLoading);
      reloadBtn.classList.toggle('loading', isLoading);
      reloadBtn.title = isLoading ? 'Loading...' : 'Reload';
      const ns = 'http://www.w3.org/2000/svg';
      const svg = document.createElementNS(ns, 'svg');
      svg.setAttribute('width', '15');
      svg.setAttribute('height', '15');
      svg.setAttribute('viewBox', '0 0 24 24');
      svg.setAttribute('fill', 'none');
      svg.setAttribute('stroke', 'currentColor');
      svg.setAttribute('stroke-width', '2.2');
      svg.setAttribute('stroke-linecap', 'round');
      if (isLoading) {
        const track = document.createElementNS(ns, 'circle');
        track.setAttribute('cx', '12');
        track.setAttribute('cy', '12');
        track.setAttribute('r', '8.5');
        track.setAttribute('stroke-opacity', '0.22');
        const arc = document.createElementNS(ns, 'path');
        arc.setAttribute('d', 'M12 3.5a8.5 8.5 0 0 1 8.5 8.5');
        svg.append(track, arc);
      } else {
        const p1 = document.createElementNS(ns, 'path');
        p1.setAttribute('d', 'M21 12a9 9 0 1 1-3-6.7L21 8');
        const p2 = document.createElementNS(ns, 'path');
        p2.setAttribute('d', 'M21 3v5h-5');
        svg.append(p1, p2);
      }
      reloadBtn.replaceChildren(svg);
    }
    if (document.activeElement !== input) {
      input.value = state.url || '';
    }
    function makeSvgIcon(kind) {
      const ns = 'http://www.w3.org/2000/svg';
      const svg = document.createElementNS(ns, 'svg');
      svg.setAttribute('width', '14');
      svg.setAttribute('height', '14');
      svg.setAttribute('viewBox', '0 0 24 24');
      svg.setAttribute('fill', 'none');
      svg.setAttribute('stroke', 'currentColor');
      svg.setAttribute('stroke-width', '2');
      const add = (tag, attrs) => {
        const node = document.createElementNS(ns, tag);
        for (const [k, v] of Object.entries(attrs)) node.setAttribute(k, v);
        svg.appendChild(node);
      };
      if (kind === 'secure') {
        add('rect', { x: '4', y: '11', width: '16', height: '10', rx: '2' });
        add('path', { d: 'M8 11V7a4 4 0 0 1 8 0v4' });
      } else if (kind === 'internal') {
        add('path', { d: 'M12 22s8-4 8-10V5l-8-3-8 3v7c0 6 8 10 8 10z' });
      } else {
        add('path', { d: 'M10.29 3.86L1.82 18a2 2 0 0 0 1.71 3h16.94a2 2 0 0 0 1.71-3L13.71 3.86a2 2 0 0 0-3.42 0z' });
        add('line', { x1: '12', y1: '9', x2: '12', y2: '13' });
        add('line', { x1: '12', y1: '17', x2: '12.01', y2: '17' });
      }
      return svg;
    }

    const curUrl = state.url || '';
    sslBtn.classList.remove('secure', 'insecure');
    if (curUrl.startsWith('https://')) {
      sslBtn.classList.add('secure');
      sslBtn.replaceChildren(makeSvgIcon('secure'));
    } else if (curUrl.startsWith('kestrel://')) {
      sslBtn.replaceChildren(makeSvgIcon('internal'));
    } else if (curUrl.startsWith('http://')) {
      sslBtn.classList.add('insecure');
      sslBtn.replaceChildren(makeSvgIcon('insecure'));
    }
    const activeProf = (state.profiles || []).find(p => p.id === state.active_profile);
    document.getElementById('profile-label').textContent = state.incognito ? 'Incognito' : (activeProf ? activeProf.name : 'Default');

    const tabsEl = document.getElementById('tabs');
    tabsEl.replaceChildren();
    for (const t of state.tabs || []) {
      const el = document.createElement('div');
      el.className = 'tab' + (t.id === state.active_tab ? ' active' : '');
      const initial = (t.title || 'K').trim().charAt(0).toUpperCase() || 'K';
      const dot = document.createElement('span');
      dot.className = 'tab-dot';
      dot.textContent = initial;
      const titleSpan = document.createElement('span');
      titleSpan.className = 'tab-title';
      titleSpan.textContent = t.title || 'New Tab';
      const closeBtn = document.createElement('button');
      closeBtn.className = 'tab-close';
      closeBtn.title = 'Close';
      closeBtn.textContent = '\u00d7';
      el.append(dot, titleSpan, closeBtn);
      el.onclick = () => send({ type: 'activate_tab', tab_id: t.id });
      closeBtn.onclick = (ev) => {
        ev.stopPropagation();
        send({ type: 'close_tab', tab_id: t.id });
      };
      tabsEl.appendChild(el);
    }
  };
</script>
</body>
</html>
"#;

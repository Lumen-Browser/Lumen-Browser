# Kestrel Browser — Task Board

Status values: `todo`, `in-progress`, `blocked`, `review`, `done`.

## M0 — Foundations & Spikes
| ID | Title | Feature | Status | Owner | Branch/PR | Notes/Handoff |
|---|---|---|---|---|---|---|
| T-001 | Workspace scaffolding | — | done | agent | main | All 17 crates + root configs + docs skeleton |
| T-002 | `xtask` basics (`setup`, `run`, `bundle`, `lint`, `test`) | — | done | agent | main | Pinned CEF 156.0.31 in `xtask/cef-version.toml` |
| T-003 | CI pipeline | — | done | agent | main | GitHub Actions 3-OS matrix (`.github/workflows/ci.yml`) |
| T-004 | Spike S-001 (cef crate capability) | — | done | agent | main | See `docs/spikes/S-001-cef-capability.md` |
| T-005 | Spike S-002 (runtime style) | — | done | agent | main | See `docs/spikes/S-002-runtime-style.md` & D-012 |
| T-006 | Spike S-004 (sandbox matrix) | F-SANDBOX | done | agent | main | See `docs/spikes/S-004-sandbox-matrix.md` |
| T-007 | Spikes S-003, S-005..S-009 | — | todo | — | — | Deferred to M3/M6/M8/M9 |

## M1 — Hello Chromium (Phase 1)
| ID | Title | Feature | Status | Owner | Branch/PR | Notes/Handoff |
|---|---|---|---|---|---|---|
| T-010 | CEF init/shutdown | F-NAV | done | agent | main | `cef-glue` lifecycle + macOS `NSApplication` + `api_hash` |
| T-011 | Subprocess dispatch & macOS helpers | F-SANDBOX | done | agent | main | `kestrel-helper` + `cef::build_util::mac::bundle` |
| T-012 | Single window loading URL | F-WINDOWS, F-NAV | done | agent | main | `cargo xtask run -- https://example.com` verified |
| T-013 | Tracing/logging | — | done | agent | main | `tracing` console+file + CEF log routing |
| T-014 | Platform matrix doc | — | done | agent | main | `docs/PLATFORM_MATRIX.md` updated |

## M2 — Core Model & Navigation (Phase 2)
| ID | Title | Feature | Status | Owner | Branch/PR | Notes/Handoff |
|---|---|---|---|---|---|---|
| T-020 | Domain model + state store | F-TABS, F-WINDOWS, F-NAV | done | agent | main | `kestrel-core` model, commands/events, `BrowserStore`, 6 unit tests |
| T-021 | `BrowserEngine` trait + CEF impl + mock | F-TABS, F-NAV | done | agent | main | `BrowserEngine` + `MockEngine` + `CefEngine` |
| T-022 | CEF handler adapters | F-NAV, F-FIND, F-CRASH | done | agent | main | LifeSpan, Load, Display, Request, Find, Focus, Keyboard, JSDialog |
| T-023 | Multi-tab in one window | F-TABS | done | agent | main | `BrowserStore` + Views `BrowserView` visibility switching |
| T-024 | Multi-window + tab move | F-WINDOWS, F-TABS | done | agent | main | `BrowserStore` multi-window & `MoveTab`; Views window lifecycle |
| T-025 | Navigation commands & loading state | F-NAV | done | agent | main | Back/forward/reload/hard-reload/stop + `beforeunload` hook |
| T-026 | Popups & `window.open` | F-POPUPS | done | agent | main | User-gesture popup policy (`evaluate_popup`) in `LifeSpanHandler` |
| T-027 | Renderer crash handling | F-CRASH | done | agent | main | `on_render_process_terminated` -> `Event::RendererCrashed` |
| T-028 | Find, zoom, print/PDF | F-FIND, F-ZOOM, F-PRINT | done | agent | main | `FindHandler`, `set_zoom_level`, `print_to_pdf` wired |
| T-029 | Fullscreen hooks | F-FULLSCREEN | done | agent | main | `on_fullscreen_mode_change` -> `Event::FullscreenChanged` |

## M3 — Shell UI (Phase 3)
| ID | Title | Feature | Status | Owner | Branch/PR | Notes/Handoff |
|---|---|---|---|---|---|---|
| T-030 | UI approach decision (S-003) | — | done | agent | main | CEF Views + `kestrel://` web UI (`D-014`) |
| T-031 | Tab strip UI | F-TABSTRIP | done | agent | main | Views tab strip with tab buttons & `+` new-tab button |
| T-032 | Toolbar | F-TOOLBAR | done | agent | main | Back, Forward, Reload, Home, Theme toggle |
| T-033 | Omnibox core (`kestrel-omnibox`) | F-OMNIBOX | done | agent | main | URL/search/keyword classifier + unit tests |
| T-034 | Omnibox UI + navigation | F-OMNIBOX | done | agent | main | Views `Textfield` wired to `kestrel-omnibox` |
| T-035 | Internal scheme + asset serving | F-INTERNALISO | done | agent | main | `kestrel://` `SchemeHandlerFactory` + strict CSP + 404 |
| T-036 | Privileged IPC framework | F-INTERNALISO | done | agent | main | `IpcDispatcher` + origin allowlist + negative tests + `docs/IPC.md` |
| T-037 | New Tab Page | F-NEWTAB | done | agent | main | `kestrel://newtab` |
| T-038 | Settings page skeleton | F-PREFS | done | agent | main | `kestrel://settings`, `kestrel://version` |
| T-039 | Error & interstitial pages | F-ERRORPAGES | done | agent | main | HTML-escaped error pages + XSS negative tests |
| T-040a | Themes (light/dark/system) | F-THEMES | done | agent | main | `ThemeMode` / `ThemePalette` + live toggle button |

## M4 — Storage, Profiles, Data (Phase 4)
| ID | Title | Feature | Status | Owner | Branch/PR | Notes/Handoff |
|---|---|---|---|---|---|---|
| T-041 | DB layer + migrations + History repo | F-HISTORY | done | agent | main | `kestrel-storage` SQLite WAL + `0001_core.sql` + frecency + integrity check |
| T-042 | Bookmarks repo + HTML import/export | F-BOOKMARKS | done | agent | main | `BookmarksRepo` + Netscape HTML roundtrip tests |
| T-044 | Prefs system | F-PREFS | done | agent | main | `PrefsRepo` JSON prefs |
| T-045 | Profiles via CEF `RequestContext` | F-PROFILES | done | agent | main | Per-profile `RequestContext` isolation in `CefEngine` |
| T-046 | Incognito mode (`--incognito`) | F-INCOGNITO | done | agent | main | In-memory `RequestContext` + zero SQLite/disk writes |
| T-048 | Clear browsing data | F-CLEARDATA | done | agent | main | `clear_browsing_data` by time range & data types |
| T-049 | Site settings store | F-SITESETTINGS | done | agent | main | `SiteSettingsRepo` per-origin key/value |

## M5 — Downloads & File Handling (Phase 5)
| ID | Title | Feature | Status | Owner | Branch/PR | Notes/Handoff |
|---|---|---|---|---|---|---|
| T-050 | Download manager core + `DownloadHandler` | F-DOWNLOADS | done | agent | main | `kestrel-downloads` + `KestrelDownloadHandler` |
| T-052 | Dangerous file policy + quarantine | F-DOWNLOADS | done | agent | main | `classify_danger`, `unique_download_path`, macOS `com.apple.quarantine` |
| T-054 | External protocol policy | F-PROTOCOLS | done | agent | main | `classify_external_scheme` |

## M6 — Permissions & Security (Phase 6)
| ID | Title | Feature | Status | Owner | Branch/PR | Notes/Handoff |
|---|---|---|---|---|---|---|
| T-060 | Permission prompts & policy | F-PERMS | done | agent | main | `PermissionType`, `evaluate_permission`, `KestrelPermissionHandler` |
| T-061 | Certificate error handling | F-CERTS | done | agent | main | `CertBypassStore` (never auto-bypass, HSTS non-bypassable) + `on_certificate_error` |
| T-062 | HTTP auth challenge handler | F-AUTHDIALOGS | done | agent | main | `RequestHandler::auth_credentials` with origin attribution |
| T-063 | JS dialog policy | F-JSDIALOGS | done | agent | main | `JsDialogPolicy` spam suppression + `KestrelJsdialogHandler` |
| T-066 | URL spoofing protections | F-URLSPOOF | done | agent | main | `check_url_spoofing` (`@` userinfo, IDN `xn--`, length) |
| T-067 | Safe Browsing client | F-SAFEBROWSING | done | agent | main | `SafeBrowsingClient` hash-prefix lookup, allowlist, kill switch |

## M7+ — Subsequent Phases & Chromium Embedder Migration
| ID | Title | Feature | Status | Owner | Branch/PR | Notes/Handoff |
|---|---|---|---|---|---|---|
| MIG-A | Chromium source & build pipeline (`xtask`, GN args, `libkestrel_chromium`) | — | done | agent | main | `chromium/BUILD.gn`, `chromium/args/*.gn`, `xtask chromium-sync` & `chromium-build` |
| MIG-B | `crates/chromium-glue` (`cxx::bridge`, `BrowserContext`, `URLDataSource`) | F-PROFILES, F-INCOGNITO, F-INTERNALISO | done | agent | main | `ChromiumEngine` implementing `BrowserEngine` + `KestrelBrowserContext` + `KestrelURLDataSource` |
| MIG-C | Native `views::Widget` shell & docked DevTools | F-WINDOWS, F-DEVTOOLS | done | agent | main | `KestrelWindowShell` (`92px` `views::WebView` + flex content + frameless controls + DevTools hook) |
| MIG-D | Security, privacy (`adblock`, HTTPS-only, GPC) & MV3 extensions | F-ADBLOCK, F-HTTPSONLY, F-EXT, F-PERMS, F-CERTS | done | agent | main | `kestrel-privacy`, `kestrel-ext`, `KestrelURLLoaderThrottle`, `AllowCertificateError`, `PermissionControllerDelegate` |
| MIG-E | Packaging, Ed25519 signed updates, security watch & full cutover | F-INSTALLER, F-UPDATER, F-SANDBOX | done | agent | main | `packaging/{macos,windows,linux}`, `kestrel-update`, `.github/workflows/chromium-security-watch.yml`, `cef-glue` removed |

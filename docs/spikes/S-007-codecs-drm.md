# S-007: Proprietary Codecs & Widevine DRM Build Plan

**Question:** How do we enable H.264/AAC/HEVC and Widevine DRM in a commercial Kestrel release?

**Findings:**
- Prebuilt CEF binaries (`cef-builds.spotifycdn.com`) exclude proprietary codecs and Widevine CDM for licensing reasons.
- **Proprietary Codecs (H.264 / AAC / HEVC):**
  1. Build CEF from source using `automate-git.py` with `GN_DEFINES="proprietary_codecs=true ffmpeg_branding=Chrome"` (and `is_official_build=true`).
  2. Obtain patent licensing (e.g., Via LA / MPEG LA) before distributing builds with H.264/AAC/HEVC enabled.
- **Widevine DRM:**
  1. Sign a Widevine CDM distribution agreement with Google.
  2. Build CEF with `enable_widevine=true`, bundle/download the signed Widevine CDM binary, and register it via `CefRegisterWidevineCdm` / component updater.
  3. On macOS/Windows, ensure Verified Media Path (VMP) signing is configured.

**Recommendation:** Keep **D-010** for v1 dev builds (VP8/VP9/AV1/Opus/Vorbis/FLAC), and execute **T-113** in Phase 13 / M11 once licensing is in place.

**Follow-up tasks:** T-113.

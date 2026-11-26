# S-002: CEF Runtime Style (Chrome vs Alloy)

**Question:** Should Kestrel use CEF Chrome runtime style or Alloy runtime style?

**Method:** Inspected `cef v156.7.0+156.0.31` bindings (`BrowserViewDelegate`, `WindowInfo`, `Settings`).

**Findings:**
- **Alloy style:** Minimal browser view without Chrome's built-in toolbar/omnibox/tabs. Ideal for building Kestrel's own shell UI (CEF Views or web-based chrome UI).
- **Chrome style:** Includes Chrome's built-in UI/extensions/PDF infrastructure, but harder to customize or hide Chrome-specific UX.

**Recommendation:** Use **Alloy style** with CEF Views for M1–M2, and re-evaluate Chrome style vs Alloy style when implementing extensions (S-005) and PDF viewing (T-055). Recorded as **D-012**.

**Follow-up tasks:** T-012, S-005, T-055.

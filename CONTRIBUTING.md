# Contributing to Lumen Browser

Thank you for your interest in contributing to **Lumen Browser**!

## Workflow

1. **Fork** the repository on GitHub.
2. **Clone** your fork locally:
   ```bash
   git clone https://github.com/<your-username>/Lumen-Browser.git
   cd Lumen-Browser
   ```
3. **Create a branch** from `main`:
   ```bash
   git checkout -b feat/your-feature-name
   ```
4. **Make your changes** in small, focused increments.
5. **Run checks and tests** before pushing (see below).
6. **Open a Pull Request** against `main` with a clear description of what changed and why.

---

## Commit Conventions

We follow [Conventional Commits](https://www.conventionalcommits.org/):

- `feat:` — A new feature
- `fix:` — A bug fix
- `docs:` — Documentation only changes
- `refactor:` — Code change that neither fixes a bug nor adds a feature
- `test:` — Adding or updating tests
- `chore:` — Build process, dependencies, or tooling

Example: `feat(omnibox): rank exact host matches higher`

---

## Code Style & Linting

- **Formatting:** All Rust code must pass `cargo fmt --check`.
- **Linting:** All Rust code must pass `cargo clippy --workspace --all-targets -- -D warnings`.
- **Safety:** `#![forbid(unsafe_code)]` is enforced workspace-wide. `unsafe` is only allowed in dedicated FFI crates (`crates/chromium-glue`, `crates/kestrel-privacy-ffi`, `chromium/adblock_ffi`) with a `// SAFETY:` comment.
- **Errors & Logging:** Use `thiserror` in library crates, `anyhow` in binaries (`kestrel-app`, `xtask`), and `tracing` for logging (never `println!` in library/app code).
- **Security:** Never disable the Chromium sandbox, web security, or site isolation.

Run the full lint suite:

```bash
cargo xtask lint
```

---

## Running Tests & Verifying Changes

### Fast Rust-only tests (recommended while iterating on Rust crates)

```bash
cargo test -p kestrel-core -p kestrel-omnibox -p kestrel-privacy -p kestrel-security
```

### Full workspace tests

```bash
cargo xtask test
```

### Verifying UI / Browser changes

If you modified `chromium/chrome_shell/` or `crates/kestrel-ui` / `crates/kestrel-pages`, build and launch the browser locally to verify visually:

```bash
cargo xtask run
```

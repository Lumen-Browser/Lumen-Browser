# Kestrel Browser

A cross-platform desktop web browser written in Rust using Chromium Embedded Framework (CEF).

## Quick Start

```bash
# 1. Download pinned CEF binary distribution for your host OS
cargo xtask setup

# 2. Build and launch Kestrel
cargo xtask run -- https://example.com

# 3. Run lints and tests
cargo xtask lint
cargo xtask test
```

See [AGENTS.md](AGENTS.md) for architecture, rules, and roadmap.

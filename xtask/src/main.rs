//! Kestrel Browser build and automation tasks.

use anyhow::{bail, Context, Result};
use clap::{Parser, Subcommand};
use serde::Deserialize;
use std::{
    env, fs,
    path::{Path, PathBuf},
    process::Command,
};

#[derive(Parser)]
#[command(name = "xtask", about = "Kestrel Browser build and automation tasks")]
struct Cli {
    #[command(subcommand)]
    command: Commands,
}

#[derive(Subcommand)]
enum Commands {
    /// Download and extract pinned CEF binaries for the host OS into ./third_party/cef
    Setup {
        /// Override target triple (defaults to host target)
        #[arg(long)]
        target: Option<String>,
    },
    /// Build, bundle/stage resources, and launch Kestrel
    Run {
        /// Build in release mode
        #[arg(long)]
        release: bool,
        /// Arguments passed to the browser executable
        #[arg(trailing_var_arg = true, allow_hyphen_values = true)]
        args: Vec<String>,
    },
    /// Produce a platform application bundle
    Bundle {
        /// Build in release mode
        #[arg(long)]
        release: bool,
    },
    /// Run formatting, clippy, security flag audit, and cargo-deny/audit if installed
    Lint,
    /// Run workspace tests
    Test {
        /// Extra arguments passed to cargo test / nextest
        #[arg(trailing_var_arg = true, allow_hyphen_values = true)]
        args: Vec<String>,
    },
}

#[derive(Deserialize)]
struct CefVersionConfig {
    cef_version: String,
    chromium_milestone: u32,
}

fn workspace_root() -> Result<PathBuf> {
    let manifest_dir = PathBuf::from(env!("CARGO_MANIFEST_DIR"));
    manifest_dir
        .parent()
        .map(Path::to_path_buf)
        .context("failed to locate workspace root")
}

fn host_target() -> &'static str {
    #[cfg(all(target_os = "macos", target_arch = "aarch64"))]
    {
        "aarch64-apple-darwin"
    }
    #[cfg(all(target_os = "macos", target_arch = "x86_64"))]
    {
        "x86_64-apple-darwin"
    }
    #[cfg(all(target_os = "windows", target_arch = "x86_64"))]
    {
        "x86_64-pc-windows-msvc"
    }
    #[cfg(all(target_os = "windows", target_arch = "aarch64"))]
    {
        "aarch64-pc-windows-msvc"
    }
    #[cfg(all(target_os = "linux", target_arch = "x86_64"))]
    {
        "x86_64-unknown-linux-gnu"
    }
    #[cfg(all(target_os = "linux", target_arch = "aarch64"))]
    {
        "aarch64-unknown-linux-gnu"
    }
}

fn cef_config_path(root: &Path) -> PathBuf {
    root.join("xtask").join("cef-version.toml")
}

fn read_cef_version(root: &Path) -> Result<CefVersionConfig> {
    let path = cef_config_path(root);
    let raw =
        fs::read_to_string(&path).with_context(|| format!("failed to read {}", path.display()))?;
    let mut cfg = CefVersionConfig {
        cef_version: String::new(),
        chromium_milestone: 0,
    };
    for line in raw.lines() {
        let line = line.trim();
        if line.is_empty() || line.starts_with('#') {
            continue;
        }
        if let Some((k, v)) = line.split_once('=') {
            let k = k.trim();
            let v = v.trim().trim_matches('"');
            match k {
                "cef_version" => cfg.cef_version = v.to_string(),
                "chromium_milestone" => {
                    cfg.chromium_milestone = v
                        .parse()
                        .context("invalid chromium_milestone in cef-version.toml")?;
                }
                _ => {}
            }
        }
    }
    if cfg.cef_version.is_empty() {
        bail!("cef_version is missing in {}", path.display());
    }
    Ok(cfg)
}

fn cef_marker_file(root: &Path) -> PathBuf {
    root.join("third_party").join("cef").join(".cef-path")
}

fn resolve_cef_path(root: &Path) -> Result<PathBuf> {
    if let Ok(env_path) = env::var("CEF_PATH") {
        let p = PathBuf::from(env_path);
        if p.exists() {
            return Ok(p);
        }
    }
    let marker = cef_marker_file(root);
    if marker.exists() {
        let raw = fs::read_to_string(&marker)?;
        let p = PathBuf::from(raw.trim());
        if p.exists() {
            return Ok(p);
        }
    }
    bail!("CEF not found. Run `cargo xtask setup` first or set CEF_PATH.");
}

fn cmd_setup(root: &Path, target: Option<String>) -> Result<()> {
    let cfg = read_cef_version(root)?;
    let target = target.unwrap_or_else(|| host_target().to_string());
    let cef_root = root.join("third_party").join("cef");
    fs::create_dir_all(&cef_root)?;

    println!(
        "Setting up CEF {} (Chromium {}) for {}...",
        cfg.cef_version, cfg.chromium_milestone, target
    );

    let archive = download_cef::download_target_archive(&target, &cfg.cef_version, &cef_root, true)
        .context("failed to download CEF archive")?;
    let extracted = download_cef::extract_target_archive(&target, &archive, &cef_root, true)
        .context("failed to extract CEF archive")?;

    fs::write(
        cef_marker_file(root),
        extracted.to_string_lossy().as_bytes(),
    )?;
    println!("CEF ready at: {}", extracted.display());
    Ok(())
}

fn build_app_binaries(root: &Path, cef_path: &Path, release: bool) -> Result<PathBuf> {
    let profile = if release { "release" } else { "debug" };
    let target_dir = root.join("target").join(profile);

    let mut cmd = Command::new("cargo");
    cmd.current_dir(root)
        .env("CEF_PATH", cef_path)
        .arg("build")
        .arg("-p")
        .arg("kestrel-app");
    if release {
        cmd.arg("--release");
    }
    let status = cmd.status().context("failed to invoke cargo build")?;
    if !status.success() {
        bail!("cargo build -p kestrel-app failed with {status}");
    }
    Ok(target_dir)
}

fn bundle_app(root: &Path, cef_path: &Path, release: bool) -> Result<PathBuf> {
    let target_dir = build_app_binaries(root, cef_path, release)?;
    let bundle_out = target_dir.join("bundle");
    fs::create_dir_all(&bundle_out)?;

    #[cfg(target_os = "macos")]
    {
        env::set_var("CEF_PATH", cef_path);
        let bundle_info = cef::build_util::mac::BundleInfo::new(
            "Kestrel",
            "org.kestrelbrowser.kestrel",
            "Kestrel",
            "English",
            semver::Version::new(0, 1, 0),
        );
        let app_path = cef::build_util::mac::bundle(
            &bundle_out,
            &target_dir,
            "kestrel",
            "kestrel-helper",
            None,
            bundle_info,
        )
        .context("failed to create macOS .app bundle")?;
        Ok(app_path)
    }

    #[cfg(target_os = "linux")]
    {
        env::set_var("CEF_PATH", cef_path);
        let app_dir = bundle_out.join("kestrel");
        fs::create_dir_all(&app_dir)?;
        let exe = cef::build_util::linux::bundle(&app_dir, &target_dir, "kestrel")
            .context("failed to create Linux bundle")?;
        Ok(exe)
    }

    #[cfg(target_os = "windows")]
    {
        let app_dir = bundle_out.join("kestrel");
        fs::create_dir_all(&app_dir)?;
        fs::copy(target_dir.join("kestrel.exe"), app_dir.join("kestrel.exe"))?;
        for entry in fs::read_dir(cef_path.join("Release"))? {
            let entry = entry?;
            if entry.file_type()?.is_file() {
                fs::copy(entry.path(), app_dir.join(entry.file_name()))?;
            }
        }
        Ok(app_dir.join("kestrel.exe"))
    }
}

fn cmd_run(root: &Path, release: bool, args: Vec<String>) -> Result<()> {
    let cef_path = resolve_cef_path(root)?;
    let bundled = bundle_app(root, &cef_path, release)?;

    #[cfg(target_os = "macos")]
    let exe = bundled.join("Contents").join("MacOS").join("kestrel");
    #[cfg(not(target_os = "macos"))]
    let exe = bundled;

    println!("Launching {}...", exe.display());
    let status = Command::new(&exe)
        .args(&args)
        .status()
        .with_context(|| format!("failed to launch {}", exe.display()))?;
    if !status.success() {
        bail!("browser exited with status {status}");
    }
    Ok(())
}

fn cmd_bundle(root: &Path, release: bool) -> Result<()> {
    let cef_path = resolve_cef_path(root)?;
    let bundled = bundle_app(root, &cef_path, release)?;
    println!("Bundle created at: {}", bundled.display());
    Ok(())
}

fn run_step(root: &Path, cef_path: Option<&Path>, program: &str, args: &[&str]) -> Result<()> {
    let mut cmd = Command::new(program);
    cmd.current_dir(root).args(args);
    if let Some(p) = cef_path {
        cmd.env("CEF_PATH", p);
    }
    let status = cmd
        .status()
        .with_context(|| format!("failed to execute {program}"))?;
    if !status.success() {
        bail!("{program} {:?} failed with {status}", args);
    }
    Ok(())
}

fn tool_exists(name: &str) -> bool {
    Command::new("which")
        .arg(name)
        .output()
        .map(|o| o.status.success())
        .unwrap_or(false)
}

fn check_forbidden_flags(root: &Path) -> Result<()> {
    let forbidden = [
        "--no-sandbox",
        "--disable-web-security",
        "--single-process",
        "--allow-running-insecure-content",
        "--ignore-certificate-errors",
    ];
    let crates_dir = root.join("crates");
    if !crates_dir.exists() {
        return Ok(());
    }
    let mut violations = Vec::new();
    visit_rs_files(&crates_dir, &mut |path| {
        let content = fs::read_to_string(path)?;
        for flag in forbidden {
            if content.contains(flag) {
                violations.push(format!(
                    "{}: contains forbidden flag `{flag}`",
                    path.display()
                ));
            }
        }
        Ok(())
    })?;
    if !violations.is_empty() {
        bail!(
            "Security invariant §9.1 violation:\n{}",
            violations.join("\n")
        );
    }
    Ok(())
}

fn visit_rs_files(dir: &Path, f: &mut dyn FnMut(&Path) -> Result<()>) -> Result<()> {
    for entry in fs::read_dir(dir)? {
        let entry = entry?;
        let path = entry.path();
        if path.is_dir() {
            visit_rs_files(&path, f)?;
        } else if path.extension().and_then(|e| e.to_str()) == Some("rs") {
            f(&path)?;
        }
    }
    Ok(())
}

fn cmd_lint(root: &Path) -> Result<()> {
    let cef_path = resolve_cef_path(root).ok();
    println!("Running cargo fmt --check...");
    run_step(
        root,
        cef_path.as_deref(),
        "cargo",
        &["fmt", "--all", "--", "--check"],
    )?;

    println!("Running cargo clippy...");
    run_step(
        root,
        cef_path.as_deref(),
        "cargo",
        &[
            "clippy",
            "--workspace",
            "--all-targets",
            "--",
            "-D",
            "warnings",
        ],
    )?;

    println!("Checking security invariants (§9.1)...");
    check_forbidden_flags(root)?;

    if tool_exists("cargo-deny") {
        println!("Running cargo deny check...");
        run_step(root, cef_path.as_deref(), "cargo", &["deny", "check"])?;
    } else {
        println!("Skipping cargo deny (cargo-deny not installed)");
    }

    if tool_exists("cargo-audit") {
        println!("Running cargo audit...");
        run_step(root, cef_path.as_deref(), "cargo", &["audit"])?;
    } else {
        println!("Skipping cargo audit (cargo-audit not installed)");
    }

    println!("All lint checks passed!");
    Ok(())
}

fn cmd_test(root: &Path, args: Vec<String>) -> Result<()> {
    let cef_path = resolve_cef_path(root).ok();
    let mut cmd = Command::new("cargo");
    cmd.current_dir(root);
    if let Some(p) = &cef_path {
        cmd.env("CEF_PATH", p);
    }
    if tool_exists("cargo-nextest") {
        cmd.args(["nextest", "run", "--workspace"]);
    } else {
        cmd.args(["test", "--workspace"]);
    }
    cmd.args(args);
    let status = cmd.status().context("failed to run tests")?;
    if !status.success() {
        bail!("tests failed with {status}");
    }
    Ok(())
}

fn main() -> Result<()> {
    let cli = Cli::parse();
    let root = workspace_root()?;
    match cli.command {
        Commands::Setup { target } => cmd_setup(&root, target),
        Commands::Run { release, args } => cmd_run(&root, release, args),
        Commands::Bundle { release } => cmd_bundle(&root, release),
        Commands::Lint => cmd_lint(&root),
        Commands::Test { args } => cmd_test(&root, args),
    }
}

//! Kestrel Browser build and automation tasks (Direct Chromium Embedder).

use anyhow::{bail, Context, Result};
use clap::{Parser, Subcommand, ValueEnum};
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

#[derive(Clone, Copy, Debug, PartialEq, Eq, ValueEnum)]
enum ChromiumProfile {
    Dev,
    Release,
    ReleaseCodecs,
}

impl ChromiumProfile {
    fn as_str(self) -> &'static str {
        match self {
            Self::Dev => "dev",
            Self::Release => "release",
            Self::ReleaseCodecs => "release-codecs",
        }
    }
}

#[derive(Subcommand)]
enum Commands {
    /// Sync Chromium source (or bind an existing checkout) and build `libkestrel_chromium`
    Setup {
        /// Existing Chromium `src/` directory to bind instead of cloning
        #[arg(long)]
        src: Option<PathBuf>,
        /// Build profile (`dev`, `release`, `release-codecs`)
        #[arg(long, value_enum, default_value = "dev")]
        profile: ChromiumProfile,
    },
    /// Install/locate depot_tools and sync or bind a Chromium source checkout
    ChromiumSync {
        /// Override pinned Chromium tag from xtask/chromium-version.toml
        #[arg(long)]
        tag: Option<String>,
        /// Existing Chromium `src/` directory to bind instead of cloning
        #[arg(long)]
        src: Option<PathBuf>,
        /// Existing `depot_tools` directory
        #[arg(long)]
        depot_tools: Option<PathBuf>,
    },
    /// Build `libkestrel_chromium` using GN/Ninja or Chromium's component build
    ChromiumBuild {
        /// Build profile (`dev`, `release`, `release-codecs`)
        #[arg(long, value_enum, default_value = "dev")]
        profile: ChromiumProfile,
        /// Path to Chromium `src/` directory
        #[arg(long)]
        src: Option<PathBuf>,
        /// Path to Chromium `out/<dir>` build directory (relative to `src/` or absolute)
        #[arg(long)]
        out: Option<PathBuf>,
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
    /// Run formatting, clippy, security flag audit (§9.1), and cargo-deny/audit
    Lint,
    /// Run workspace tests
    Test {
        /// Extra arguments passed to cargo test / nextest
        #[arg(trailing_var_arg = true, allow_hyphen_values = true)]
        args: Vec<String>,
    },
    /// Export Kestrel WebUI HTML assets (`chrome.html`, `popover.html`, `settings.html`) for `chrome/`
    ExportWebui,
}

#[derive(Debug)]
struct ChromiumVersionConfig {
    chromium_milestone: u32,
    chromium_tag: String,
    depot_tools_repo: String,
}

fn workspace_root() -> Result<PathBuf> {
    let manifest_dir = PathBuf::from(env!("CARGO_MANIFEST_DIR"));
    manifest_dir
        .parent()
        .map(Path::to_path_buf)
        .context("failed to locate workspace root")
}

fn read_chromium_version(root: &Path) -> Result<ChromiumVersionConfig> {
    let path = root.join("xtask").join("chromium-version.toml");
    let raw =
        fs::read_to_string(&path).with_context(|| format!("failed to read {}", path.display()))?;
    let mut cfg = ChromiumVersionConfig {
        chromium_milestone: 0,
        chromium_tag: String::new(),
        depot_tools_repo: String::new(),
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
                "chromium_milestone" => {
                    cfg.chromium_milestone = v
                        .parse()
                        .context("invalid chromium_milestone in chromium-version.toml")?;
                }
                "chromium_tag" => cfg.chromium_tag = v.to_string(),
                "depot_tools_repo" => cfg.depot_tools_repo = v.to_string(),
                _ => {}
            }
        }
    }
    if cfg.chromium_tag.is_empty() {
        bail!("chromium_tag is missing in {}", path.display());
    }
    Ok(cfg)
}

fn chromium_src_marker_file(root: &Path) -> PathBuf {
    root.join("third_party")
        .join("chromium")
        .join(".chromium-src")
}

fn chromium_lib_marker_file(root: &Path) -> PathBuf {
    root.join("third_party")
        .join("chromium")
        .join(".chromium-lib")
}

fn resolve_chromium_src(root: &Path, override_src: Option<&Path>) -> Result<PathBuf> {
    if let Some(p) = override_src {
        if p.exists() {
            return Ok(p.to_path_buf());
        }
        bail!("Provided Chromium src path does not exist: {}", p.display());
    }
    if let Ok(env_src) = env::var("CHROMIUM_SRC") {
        let p = PathBuf::from(env_src);
        if p.exists() {
            return Ok(p);
        }
    }
    let marker = chromium_src_marker_file(root);
    if marker.exists() {
        let raw = fs::read_to_string(&marker)?;
        let p = PathBuf::from(raw.trim());
        if p.exists() {
            return Ok(p);
        }
    }
    let default_local = root.join("third_party").join("chromium").join("src");
    if default_local.exists() {
        return Ok(default_local);
    }
    let sibling_lumen = root
        .parent()
        .map(|p| p.join("Lumen").join("src"))
        .filter(|p| p.exists());
    if let Some(p) = sibling_lumen {
        return Ok(p);
    }
    bail!("Chromium source not found. Run `cargo xtask chromium-sync` or set CHROMIUM_SRC.");
}

fn resolve_depot_tools(root: &Path, override_dt: Option<&Path>) -> Option<PathBuf> {
    if let Some(p) = override_dt {
        if p.exists() {
            return Some(p.to_path_buf());
        }
    }
    if let Ok(env_dt) = env::var("DEPOT_TOOLS_DIR") {
        let p = PathBuf::from(env_dt);
        if p.exists() {
            return Some(p);
        }
    }
    let local = root.join("third_party").join("depot_tools");
    if local.exists() {
        return Some(local);
    }
    let sibling = root
        .parent()
        .map(|p| p.join("Lumen").join("depot_tools"))
        .filter(|p| p.exists());
    if sibling.is_some() {
        return sibling;
    }
    None
}

fn cmd_chromium_sync(
    root: &Path,
    tag_override: Option<String>,
    src_override: Option<PathBuf>,
    depot_tools_override: Option<PathBuf>,
) -> Result<()> {
    let cfg = read_chromium_version(root)?;
    let tag = tag_override.unwrap_or(cfg.chromium_tag);
    let chromium_dir = root.join("third_party").join("chromium");
    fs::create_dir_all(&chromium_dir)?;

    let depot_tools = match resolve_depot_tools(root, depot_tools_override.as_deref()) {
        Some(dt) => dt,
        None => {
            let dest = root.join("third_party").join("depot_tools");
            println!(
                "Cloning depot_tools from {} into {}...",
                cfg.depot_tools_repo,
                dest.display()
            );
            let status = Command::new("git")
                .args(["clone", "--depth", "1", &cfg.depot_tools_repo])
                .arg(&dest)
                .status()
                .context("failed to clone depot_tools")?;
            if !status.success() {
                bail!("git clone depot_tools failed with {status}");
            }
            dest
        }
    };
    println!("Using depot_tools at: {}", depot_tools.display());

    if let Some(existing_src) = src_override {
        if !existing_src.exists() {
            bail!(
                "Chromium source path does not exist: {}",
                existing_src.display()
            );
        }
        fs::write(
            chromium_src_marker_file(root),
            existing_src.to_string_lossy().as_bytes(),
        )?;
        println!(
            "Bound existing Chromium checkout (milestone target {}) at: {}",
            cfg.chromium_milestone,
            existing_src.display()
        );
        return Ok(());
    }

    if let Ok(resolved) = resolve_chromium_src(root, None) {
        fs::write(
            chromium_src_marker_file(root),
            resolved.to_string_lossy().as_bytes(),
        )?;
        println!(
            "Chromium source ready at: {} (pinned tag {})",
            resolved.display(),
            tag
        );
        return Ok(());
    }

    let path_env = format!(
        "{}:{}",
        depot_tools.display(),
        env::var("PATH").unwrap_or_default()
    );
    println!(
        "Fetching Chromium source (tag {tag}) into {}...",
        chromium_dir.display()
    );
    let status = Command::new("fetch")
        .current_dir(&chromium_dir)
        .env("PATH", &path_env)
        .args(["--nohooks", "chromium"])
        .status()
        .context("failed to execute depot_tools `fetch`")?;
    if !status.success() {
        bail!("fetch chromium failed with {status}");
    }
    let src_dir = chromium_dir.join("src");
    let sync_status = Command::new("gclient")
        .current_dir(&chromium_dir)
        .env("PATH", &path_env)
        .args([
            "sync",
            "--revision",
            &format!("src@refs/tags/{tag}"),
            "--with_branch_heads",
            "--with_tags",
        ])
        .status()
        .context("failed to execute gclient sync")?;
    if !sync_status.success() {
        bail!("gclient sync failed with {sync_status}");
    }
    fs::write(
        chromium_src_marker_file(root),
        src_dir.to_string_lossy().as_bytes(),
    )?;
    println!("Chromium {tag} synced at: {}", src_dir.display());
    Ok(())
}

fn cmd_chromium_build(
    root: &Path,
    profile: ChromiumProfile,
    src_override: Option<PathBuf>,
    out_override: Option<PathBuf>,
) -> Result<()> {
    let src = resolve_chromium_src(root, src_override.as_deref())?;
    let profile_name = profile.as_str();
    let args_path = root
        .join("chromium")
        .join("args")
        .join(format!("{profile_name}.gn"));
    let args_content = fs::read_to_string(&args_path)
        .with_context(|| format!("failed to read {}", args_path.display()))?;

    let out_dir = match out_override {
        Some(p) if p.is_absolute() => p,
        Some(p) => src.join(p),
        None => src.join("out").join("Default"),
    };

    // Path 1: Full GN/Ninja build inside Chromium checkout when `//kestrel/BUILD.gn` is wired.
    let gn_target_dir = src.join("kestrel");
    if gn_target_dir.join("BUILD.gn").exists() {
        let dt = resolve_depot_tools(root, None);
        let path_env = dt
            .as_ref()
            .map(|d| format!("{}:{}", d.display(), env::var("PATH").unwrap_or_default()))
            .unwrap_or_else(|| env::var("PATH").unwrap_or_default());

        let gn_out = src.join("out").join(format!("kestrel-{profile_name}"));
        fs::create_dir_all(&gn_out)?;
        fs::write(gn_out.join("args.gn"), &args_content)?;

        run_step_env(
            &src,
            &path_env,
            "gn",
            &["gen", gn_out.to_str().context("invalid out path")?],
        )?;
        run_step_env(
            &src,
            &path_env,
            "autoninja",
            &[
                "-C",
                gn_out.to_str().context("invalid out path")?,
                "//kestrel:kestrel_chromium",
            ],
        )?;
        fs::create_dir_all(root.join("third_party").join("chromium"))?;
        fs::write(
            chromium_lib_marker_file(root),
            gn_out.to_string_lossy().as_bytes(),
        )?;
        println!("Built //kestrel:kestrel_chromium in {}", gn_out.display());
        return Ok(());
    }

    // Path 2: Build `libkestrel_chromium` directly against an existing Chromium component build
    // (`out/Default`) using Chromium's bundled clang++ without mutating the external checkout.
    if !out_dir.exists() {
        bail!(
            "Neither {}/kestrel/BUILD.gn nor component build output {} exists.",
            src.display(),
            out_dir.display()
        );
    }

    let lib_out = root.join("target").join("chromium").join(profile_name);
    fs::create_dir_all(&lib_out)?;
    println!(
        "Compiling libkestrel_chromium ({profile_name}) against Chromium component build at {}...",
        out_dir.display()
    );

    let py_script = r#"
import pathlib, re, shlex, subprocess, sys

root = pathlib.Path(sys.argv[1])
src = pathlib.Path(sys.argv[2])
out = pathlib.Path(sys.argv[3])
lib_out = pathlib.Path(sys.argv[4])

clangxx = str(src / "third_party/llvm-build/Release+Asserts/bin/clang++")
ninja_file = out / "obj/ui/views/controls/webview/webview.ninja"
ninja = ninja_file.read_text()

def grab(k):
    m = re.search(rf"^{k} = (.*)$", ninja, re.M)
    return m.group(1) if m else ""

defines = []
for tok in shlex.split(grab("defines")):
    if tok in ("-DCONTENT_IMPLEMENTATION", "-DWEBVIEW_IMPLEMENTATION"):
        continue
    if tok.startswith("-DSK_USER_CONFIG_HEADER="):
        tok = f'-DSK_USER_CONFIG_HEADER="{src}/skia/config/SkUserConfig.h"'
    defines.append(tok)

includes = []
for tok in shlex.split(grab("include_dirs")):
    if tok.startswith("-I"):
        p = tok[2:]
        if p.startswith("../.."):
            p = str(src) + p[5:]
        elif p == "gen":
            p = str(out / "gen")
        elif p.startswith("gen/"):
            p = str(out / p)
        elif p == ".":
            p = str(out)
        includes.append("-I" + p)

cflags_cc = []
toks = shlex.split(grab("cflags_cc"))
i = 0
while i < len(toks):
    tok = toks[i]
    if tok == "-Xclang":
        i += 2
        continue
    if tok.startswith("-isystem../../"):
        cflags_cc.append("-isystem" + str(src / tok[len("-isystem../../"):]))
    elif tok in ("-fmodules", "-fno-implicit-module-maps", "-fno-implicit-modules") or "module" in tok:
        pass
    else:
        cflags_cc.append(tok)
    i += 1

sdk = subprocess.check_output(["xcrun", "--sdk", "macosx", "--show-sdk-path"], text=True).strip()
cc_files = [
    "chromium/kestrel_embedder/browser_context.cc",
    "chromium/kestrel_embedder/url_data_source.cc",
    "chromium/kestrel_embedder/url_loader_throttle.cc",
    "chromium/kestrel_embedder/content_browser_client.cc",
    "chromium/kestrel_embedder/devtools.cc",
    "chromium/kestrel_embedder/window_shell.cc",
    "chromium/kestrel_embedder/window_shell_mac.mm",
    "chromium/kestrel_embedder/embedder.cc",
]
base_cmd = [
    clangxx, "-c", "-arch", "arm64", "-isysroot", sdk,
    "-DKESTREL_CHROMIUM_IMPLEMENTATION=1",
    f"-I{root}",
] + defines + includes + cflags_cc

objs = []
for f in cc_files:
    obj = str(lib_out / (pathlib.Path(f).stem + ".o"))
    objs.append(obj)
    cmd = base_cmd + (["-fobjc-arc"] if f.endswith(".mm") else []) + [str(root / f), "-o", obj]
    res = subprocess.run(cmd, capture_output=True, text=True)
    if res.returncode != 0:
        sys.stderr.write(res.stderr)
        sys.exit(res.returncode)

needed = [str(out / name) for name in [
    "libbase.dylib",
    "libc++_chrome.dylib",
    "libcontent.dylib",
    "libui_base.dylib",
    "libui_compositor.dylib",
    "libui_display.dylib",
    "libui_events.dylib",
    "libui_events_events_base.dylib",
    "libui_gfx.dylib",
    "libui_gfx_geometry.dylib",
    "libui_views.dylib",
    "libui_views_controls_webview.dylib",
    "liburl.dylib",
    "libnet.dylib",
    "libsandbox_mac_seatbelt.dylib",
    "libblink_common.dylib",
    "libblink_platform.dylib",
    "libkeyed_service_content.dylib",
    "libkeyed_service_core.dylib",
    "libcomponents_download_public_common_interfaces_cpp.dylib",
    "libservices_network_public_cpp.dylib",
    "libservices_network_public_mojom.dylib",
    "libui_base_mojom.dylib",
    "libmojo_public_cpp_bindings.dylib",
    "libbase_allocator_partition_allocator_src_partition_alloc_allocator_base.dylib",
    "libbase_allocator_partition_allocator_src_partition_alloc_allocator_core.dylib",
    "libbase_allocator_partition_allocator_src_partition_alloc_raw_ptr.dylib",
] if (out / name).exists()]

link_cmd = [
    clangxx, "-shared", "-arch", "arm64", "-isysroot", sdk,
    "-nostdlib++",
    "-Wl,-rpath," + str(out),
    "-install_name", "@rpath/libkestrel_chromium.dylib",
    "-o", str(lib_out / "libkestrel_chromium.dylib"),
] + objs + needed + [
    "-framework", "AppKit", "-framework", "Cocoa", "-framework", "Foundation",
]
res = subprocess.run(link_cmd, capture_output=True, text=True)
if res.returncode != 0:
    sys.stderr.write(res.stderr)
    sys.exit(res.returncode)
"#;

    let status = Command::new("python3")
        .args(["-c", py_script])
        .arg(root)
        .arg(&src)
        .arg(&out_dir)
        .arg(&lib_out)
        .status()
        .context("failed to run Chromium embedder build script")?;
    if !status.success() {
        bail!("libkestrel_chromium build failed with {status}");
    }

    fs::create_dir_all(root.join("third_party").join("chromium"))?;
    fs::write(
        chromium_lib_marker_file(root),
        lib_out.to_string_lossy().as_bytes(),
    )?;
    println!(
        "Built libkestrel_chromium at: {}",
        lib_out.join("libkestrel_chromium.dylib").display()
    );
    Ok(())
}

fn resolve_chromium_lib_dir(root: &Path) -> Option<PathBuf> {
    if let Ok(env_dir) = env::var("KESTREL_CHROMIUM_LIB_DIR") {
        let p = PathBuf::from(env_dir);
        if p.exists() {
            return Some(p);
        }
    }
    let marker = chromium_lib_marker_file(root);
    if marker.exists() {
        if let Ok(raw) = fs::read_to_string(&marker) {
            let p = PathBuf::from(raw.trim());
            if p.exists() {
                return Some(p);
            }
        }
    }
    None
}

fn cmd_setup(root: &Path, src: Option<PathBuf>, profile: ChromiumProfile) -> Result<()> {
    cmd_chromium_sync(root, None, src, None)?;
    cmd_chromium_build(root, profile, None, None)?;
    Ok(())
}

fn build_app_binaries(
    root: &Path,
    chromium_lib_dir: Option<&Path>,
    release: bool,
) -> Result<PathBuf> {
    let profile = if release { "release" } else { "debug" };
    let target_dir = root.join("target").join(profile);

    let mut cmd = Command::new("cargo");
    cmd.current_dir(root)
        .arg("build")
        .arg("-p")
        .arg("kestrel-app");
    if let Some(dir) = chromium_lib_dir {
        cmd.env("KESTREL_CHROMIUM_LIB_DIR", dir);
    }
    if release {
        cmd.arg("--release");
    }
    let status = cmd.status().context("failed to invoke cargo build")?;
    if !status.success() {
        bail!("cargo build -p kestrel-app failed with {status}");
    }
    Ok(target_dir)
}

fn bundle_app(root: &Path, release: bool) -> Result<PathBuf> {
    let chromium_lib_dir = resolve_chromium_lib_dir(root);
    let target_dir = build_app_binaries(root, chromium_lib_dir.as_deref(), release)?;
    let bundle_out = target_dir.join("bundle");
    fs::create_dir_all(&bundle_out)?;

    #[cfg(target_os = "macos")]
    {
        let app_path = bundle_out.join("Kestrel.app");
        let contents = app_path.join("Contents");
        let macos_dir = contents.join("MacOS");
        let frameworks_dir = contents.join("Frameworks");
        let resources_dir = contents.join("Resources");
        if resources_dir
            .symlink_metadata()
            .is_ok_and(|m| m.file_type().is_symlink())
        {
            fs::remove_file(&resources_dir)?;
        }
        fs::create_dir_all(&macos_dir)?;
        fs::create_dir_all(&frameworks_dir)?;
        fs::create_dir_all(&resources_dir)?;

        let dst_bin = macos_dir.join("kestrel");
        let _ = fs::remove_file(&dst_bin);
        fs::copy(target_dir.join("kestrel"), &dst_bin)?;
        let plist_tmpl = fs::read_to_string(root.join("packaging/macos/Info.plist.in"))
            .context("failed to read packaging/macos/Info.plist.in")?;
        fs::write(
            contents.join("Info.plist"),
            plist_tmpl.replace("@VERSION@", "0.1.0"),
        )?;

        if let Some(lib_dir) = chromium_lib_dir {
            let dylib = lib_dir.join("libkestrel_chromium.dylib");
            if dylib.exists() {
                fs::copy(&dylib, frameworks_dir.join("libkestrel_chromium.dylib"))?;
            }
        }
        if let Ok(chromium_src) = resolve_chromium_src(root, None) {
            let out_default = chromium_src.join("out").join("Default");
            let fw_res = out_default
                .join("Lumen Framework.framework")
                .join("Resources");
            let search_dirs = [fw_res.as_path(), out_default.as_path()];
            for file in [
                "icudtl.dat",
                "resources.pak",
                "chrome_100_percent.pak",
                "chrome_200_percent.pak",
                "v8_context_snapshot.arm64.bin",
                "v8_context_snapshot.bin",
            ] {
                for dir in search_dirs {
                    let candidate = dir.join(file);
                    if candidate.exists() {
                        let _ = fs::copy(&candidate, resources_dir.join(file));
                        let _ = fs::copy(&candidate, macos_dir.join(file));
                        break;
                    }
                }
            }
            let en_lproj = fw_res.join("en.lproj");
            if en_lproj.exists() {
                let dst_lproj = resources_dir.join("en.lproj");
                let _ = fs::create_dir_all(&dst_lproj);
                if let Ok(entries) = fs::read_dir(&en_lproj) {
                    for entry in entries.flatten() {
                        let p = entry.path();
                        if p.is_file() {
                            let _ = fs::copy(&p, dst_lproj.join(entry.file_name()));
                        }
                    }
                }
            }
        }

        // Create macOS subprocess helper `.app` bundles adjacent to Kestrel.app
        for helper_suffix in [" (Renderer)", " (GPU)", " (Alerts)", " (Plugin)"] {
            let helper_name = format!("kestrel{helper_suffix}");
            let helper_app = bundle_out.join(format!("{helper_name}.app"));
            let h_contents = helper_app.join("Contents");
            let h_macos = h_contents.join("MacOS");
            fs::create_dir_all(&h_macos)?;
            let h_bin = h_macos.join(&helper_name);
            let _ = fs::remove_file(&h_bin);
            fs::copy(target_dir.join("kestrel"), &h_bin)?;
            let h_res = h_contents.join("Resources");
            if let Ok(meta) = h_res.symlink_metadata() {
                if meta.file_type().is_symlink() || meta.is_file() {
                    fs::remove_file(&h_res)?;
                } else {
                    fs::remove_dir_all(&h_res)?;
                }
            }
            #[cfg(unix)]
            std::os::unix::fs::symlink("../../Kestrel.app/Contents/Resources", &h_res)?;
            let h_plist = format!(
                r#"<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleExecutable</key><string>{helper_name}</string>
  <key>CFBundleIdentifier</key><string>org.kestrelbrowser.kestrel.helper</string>
  <key>CFBundleName</key><string>{helper_name}</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>LSUIElement</key><true/>
</dict>
</plist>
"#
            );
            fs::write(h_contents.join("Info.plist"), h_plist)?;
            let _ = Command::new("codesign")
                .args(["--force", "--sign", "-"])
                .arg(&helper_app)
                .status();
        }
        let _ = Command::new("codesign")
            .args(["--force", "--deep", "--sign", "-"])
            .arg(&app_path)
            .status();
        Ok(app_path)
    }

    #[cfg(not(target_os = "macos"))]
    {
        let app_dir = bundle_out.join("kestrel");
        fs::create_dir_all(&app_dir)?;
        let exe_name = if cfg!(target_os = "windows") {
            "kestrel.exe"
        } else {
            "kestrel"
        };
        fs::copy(target_dir.join(exe_name), app_dir.join(exe_name))?;
        Ok(app_dir.join(exe_name))
    }
}

fn cmd_run(root: &Path, release: bool, args: Vec<String>) -> Result<()> {
    let bundled = bundle_app(root, release)?;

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
    let bundled = bundle_app(root, release)?;
    println!("Bundle created at: {}", bundled.display());
    Ok(())
}

fn run_step(root: &Path, program: &str, args: &[&str]) -> Result<()> {
    let status = Command::new(program)
        .current_dir(root)
        .args(args)
        .status()
        .with_context(|| format!("failed to execute {program}"))?;
    if !status.success() {
        bail!("{program} {:?} failed with {status}", args);
    }
    Ok(())
}

fn run_step_env(cwd: &Path, path_env: &str, program: &str, args: &[&str]) -> Result<()> {
    let status = Command::new(program)
        .current_dir(cwd)
        .env("PATH", path_env)
        .args(args)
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
    let mut violations = Vec::new();
    for rel in ["crates", "chromium"] {
        let dir = root.join(rel);
        if !dir.exists() {
            continue;
        }
        visit_source_files(&dir, &mut |path| {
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
    }
    if !violations.is_empty() {
        bail!(
            "Security invariant §9.1 violation:\n{}",
            violations.join("\n")
        );
    }
    Ok(())
}

fn visit_source_files(dir: &Path, f: &mut dyn FnMut(&Path) -> Result<()>) -> Result<()> {
    for entry in fs::read_dir(dir)? {
        let entry = entry?;
        let path = entry.path();
        if path.is_dir() {
            visit_source_files(&path, f)?;
        } else if matches!(
            path.extension().and_then(|e| e.to_str()),
            Some("rs" | "cc" | "h" | "mm" | "gn")
        ) {
            f(&path)?;
        }
    }
    Ok(())
}

fn cmd_lint(root: &Path) -> Result<()> {
    println!("Running cargo fmt --check...");
    run_step(root, "cargo", &["fmt", "--all", "--", "--check"])?;

    println!("Running cargo clippy...");
    run_step(
        root,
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
        run_step(root, "cargo", &["deny", "check"])?;
    } else {
        println!("Skipping cargo deny (cargo-deny not installed)");
    }

    if tool_exists("cargo-audit") {
        println!("Running cargo audit...");
        run_step(root, "cargo", &["audit"])?;
    } else {
        println!("Skipping cargo audit (cargo-audit not installed)");
    }

    println!("All lint checks passed!");
    Ok(())
}

fn cmd_test(root: &Path, args: Vec<String>) -> Result<()> {
    let mut cmd = Command::new("cargo");
    cmd.current_dir(root);
    if tool_exists("cargo-nextest") {
        cmd.args(["nextest", "run", "--workspace"]);
    } else {
        cmd.args(["test", "--workspace"]);
    }
    cmd.args(&args);
    let status = cmd.status().context("failed to run workspace tests")?;
    if !status.success() {
        bail!("workspace tests failed with {status}");
    }
    Ok(())
}

fn cmd_export_webui(root: &Path) -> Result<()> {
    let out_dir = root.join("chromium").join("chrome_shell").join("resources");
    fs::create_dir_all(&out_dir)?;
    fs::write(
        out_dir.join("chrome.html"),
        kestrel_pages::chrome::render_chrome_html(),
    )?;
    fs::write(
        out_dir.join("popover.html"),
        kestrel_pages::popover::render_popover_html(),
    )?;
    fs::write(
        out_dir.join("settings.html"),
        kestrel_pages::settings::render_settings_html(),
    )?;
    println!("Exported Kestrel WebUI assets to {}", out_dir.display());
    Ok(())
}

fn main() -> Result<()> {
    let cli = Cli::parse();
    let root = workspace_root()?;
    match cli.command {
        Commands::Setup { src, profile } => cmd_setup(&root, src, profile),
        Commands::ChromiumSync {
            tag,
            src,
            depot_tools,
        } => cmd_chromium_sync(&root, tag, src, depot_tools),
        Commands::ChromiumBuild { profile, src, out } => {
            cmd_chromium_build(&root, profile, src, out)
        }
        Commands::Run { release, args } => cmd_run(&root, release, args),
        Commands::Bundle { release } => cmd_bundle(&root, release),
        Commands::Lint => cmd_lint(&root),
        Commands::Test { args } => cmd_test(&root, args),
        Commands::ExportWebui => cmd_export_webui(&root),
    }
}

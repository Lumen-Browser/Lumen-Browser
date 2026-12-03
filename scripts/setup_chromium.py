#!/usr/bin/env python3
"""Cross-platform setup helper for Lumen's Chromium overlay (macOS, Windows, Linux)."""

import os
import platform
import subprocess
import sys
from pathlib import Path


def run(cmd, cwd=None, check=True):
    print(f"+ {' '.join(str(c) for c in cmd)}")
    return subprocess.run(cmd, cwd=cwd, check=check)


def main():
    repo_root = Path(__file__).resolve().parent.parent
    adblock_dir = repo_root / "chromium" / "adblock_ffi"
    chromium_src = repo_root / "third_party" / "chromium" / "src"
    chrome_shell_src = repo_root / "chromium" / "chrome_shell"
    kestrel_link = chromium_src / "chrome" / "browser" / "ui" / "kestrel_shell"
    patch_file = repo_root / "chromium" / "lumen-chromium.patch"

    print("1. Building lumen_adblock_ffi (Rust) in release mode...")
    run(["cargo", "build", "--release"], cwd=adblock_dir)

    release_dir = adblock_dir / "target" / "release"
    sys_name = platform.system()
    if sys_name == "Darwin":
        prebuilt_dir = chrome_shell_src / "prebuilt" / "mac"
        artifacts = ["liblumen_adblock_ffi.dylib"]
    elif sys_name == "Windows":
        prebuilt_dir = chrome_shell_src / "prebuilt" / "win"
        artifacts = ["lumen_adblock_ffi.dll", "lumen_adblock_ffi.dll.lib"]
    else:
        prebuilt_dir = chrome_shell_src / "prebuilt" / "linux"
        artifacts = ["liblumen_adblock_ffi.so"]

    prebuilt_dir.mkdir(parents=True, exist_ok=True)
    import shutil
    for name in artifacts:
        src = release_dir / name
        if not src.exists():
            raise FileNotFoundError(f"Expected built artifact missing: {src}")
        shutil.copy2(src, prebuilt_dir / name)

    if not chromium_src.exists():
        print(
            f"\nChromium checkout not found at: {chromium_src}\n"
            "Fetch Chromium into third_party/chromium/src using depot_tools, then re-run this script."
        )
        return 1

    print("2. Linking chrome/browser/ui/kestrel_shell -> chromium/chrome_shell...")
    if kestrel_link.exists() or kestrel_link.is_symlink():
        print(f"   Already exists: {kestrel_link}")
    else:
        if platform.system() == "Windows":
            run(["cmd", "/c", "mklink", "/J", str(kestrel_link), str(chrome_shell_src)])
        else:
            os.symlink(chrome_shell_src, kestrel_link)

    print("3. Checking lumen-chromium.patch...")
    if patch_file.exists():
        res = subprocess.run(
            ["git", "apply", "--check", str(patch_file)],
            cwd=chromium_src,
            capture_output=True,
            text=True,
        )
        if res.returncode == 0:
            run(["git", "apply", str(patch_file)], cwd=chromium_src)
        else:
            print("   Patch already applied (or has local modifications); skipping git apply.")

    print("\nSetup complete! Next, build Chromium from third_party/chromium/src:")
    if platform.system() == "Windows":
        print("  gn gen out\\Default --args=\"is_debug=false dcheck_always_on=true\"")
        print("  autoninja -C out\\Default chrome")
    else:
        print("  gn gen out/Default --args='is_debug=false dcheck_always_on=true'")
        print("  autoninja -C out/Default chrome")
    return 0


if __name__ == "__main__":
    sys.exit(main())

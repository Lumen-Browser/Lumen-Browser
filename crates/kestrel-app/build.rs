//! Ensure `kestrel` binary (and macOS helper `.app` bundles) resolve `@rpath/libkestrel_chromium.dylib`.

fn main() {
    #[cfg(target_os = "macos")]
    {
        println!("cargo:rustc-link-arg=-Wl,-rpath,@executable_path/../Frameworks");
        println!(
            "cargo:rustc-link-arg=-Wl,-rpath,@executable_path/../../../Kestrel.app/Contents/Frameworks"
        );
    }
}

//! Build script compiling `cxx::bridge` and optionally linking `libkestrel_chromium`.
use std::env;
use std::path::PathBuf;

fn main() {
    println!("cargo:rerun-if-changed=src/bridge.rs");
    println!("cargo:rerun-if-changed=cpp/kestrel_cxx_bridge.h");
    println!("cargo:rerun-if-changed=cpp/kestrel_cxx_bridge.cc");
    println!("cargo:rerun-if-env-changed=KESTREL_CHROMIUM_LIB_DIR");

    let mut build = cxx_build::bridge("src/bridge.rs");
    build
        .file("cpp/kestrel_cxx_bridge.cc")
        .std("c++17")
        .include(
            PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap())
                .parent()
                .unwrap()
                .parent()
                .unwrap(),
        );

    if let Ok(lib_dir) = env::var("KESTREL_CHROMIUM_LIB_DIR") {
        let dir = PathBuf::from(&lib_dir);
        if dir.join("libkestrel_chromium.dylib").exists()
            || dir.join("libkestrel_chromium.so").exists()
            || dir.join("kestrel_chromium.lib").exists()
        {
            build.define("KESTREL_LINK_CHROMIUM_EMBEDDER", Some("1"));
            println!("cargo:rustc-link-search=native={}", dir.display());
            println!("cargo:rustc-link-lib=dylib=kestrel_chromium");
            #[cfg(target_os = "macos")]
            println!("cargo:rustc-link-arg=-Wl,-rpath,@executable_path/../Frameworks");
            #[cfg(any(target_os = "macos", target_os = "linux"))]
            println!("cargo:rustc-link-arg=-Wl,-rpath,{}", dir.display());
        }
    }

    build.compile("kestrel-chromium-cxx");
}

//! Generates the FFI from `src/mge/c/mge_c.h` and links the shared `mge_c` library.
//!
//! * `MGE_C_LIB_DIR=<dir>`: use an existing `libmge_c` (built with `-DMGE_BUILD_C_SHARED=ON -DMGE_PIC=ON`).
//! * Otherwise the engine is configured and built from this repository with CMake (needs a C++17 compiler,
//!   CMake and the engine's build dependencies, e.g. SDL3 development packages or a network connection).
use std::env;
use std::path::PathBuf;

fn main() {
    let manifest = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());
    let root = manifest
        .join("../../..")
        .canonicalize()
        .expect("repository root");
    let header = root.join("src/mge/c/mge_c.h");
    println!("cargo:rerun-if-changed={}", header.display());
    println!("cargo:rerun-if-env-changed=MGE_C_LIB_DIR");

    let lib_dir = match env::var("MGE_C_LIB_DIR") {
        Ok(dir) => PathBuf::from(dir),
        Err(_) => {
            let out = cmake::Config::new(&root)
                .profile("Release")
                .define("MGE_BUILD_C_SHARED", "ON")
                .define("MGE_PIC", "ON")
                .define("MGE_BUILD_TESTS", "OFF")
                .define("MGE_BUILD_EXAMPLES", "OFF")
                .define("MGE_BUILD_SANDBOX", "OFF")
                .define("MGE_BUILD_BENCHMARKS", "OFF")
                .define("MGE_BUILD_CLI", "OFF")
                .build_target("mge_c_shared")
                .build();
            out.join("build/src/mge/c")
        }
    };
    println!("cargo:rustc-link-search=native={}", lib_dir.display());
    println!("cargo:rustc-link-lib=dylib=mge_c");
    // For dependents (DEP_MGE_C_LIB_DIR): the safe crate adds an rpath so tests and examples run as is
    println!("cargo:lib_dir={}", lib_dir.display());

    let bindings = bindgen::Builder::default()
        .header(header.to_string_lossy())
        .clang_arg(format!("-I{}", root.join("src").display()))
        .allowlist_function("mge_.*")
        .allowlist_type("mge_.*")
        .allowlist_var("MGE_.*")
        .prepend_enum_name(false)
        .derive_default(true)
        .layout_tests(false)
        .generate()
        .expect("bindgen could not process mge_c.h (is libclang installed? set LIBCLANG_PATH)");
    let out = PathBuf::from(env::var("OUT_DIR").unwrap());
    bindings
        .write_to_file(out.join("bindings.rs"))
        .expect("write bindings");
}

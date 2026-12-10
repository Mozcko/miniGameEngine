//! Lets this crate's tests and examples find the shared `mge_c` library without LD_LIBRARY_PATH.
fn main() {
    if let Ok(dir) = std::env::var("DEP_MGE_C_LIB_DIR") {
        if !cfg!(target_os = "windows") {
            println!("cargo:rustc-link-arg=-Wl,-rpath,{dir}");
        }
    }
}

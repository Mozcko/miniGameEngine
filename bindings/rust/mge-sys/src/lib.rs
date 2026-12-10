//! Raw, unsafe FFI to miniGameEngine's C API (`mge_c.h`, ADR 0006). Use the `mge` crate for a safe API.
#![allow(
    non_camel_case_types,
    non_snake_case,
    non_upper_case_globals,
    dead_code,
    clippy::all
)]

include!(concat!(env!("OUT_DIR"), "/bindings.rs"));

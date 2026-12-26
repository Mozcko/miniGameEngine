//! Crash reports (#539): when the program dies, a text file with the reason, the stack, the last log messages and the
//! notes of the game. `mge crash <file>` shows the functions and lines of the stack.

use crate::{check, cstring, sys, Result};
use std::ffi::CStr;
use std::path::PathBuf;
use std::sync::Once;

fn path(raw: *const std::ffi::c_char) -> Option<PathBuf> {
    // SAFETY: a NUL-terminated string the C API keeps alive until the next call
    (!raw.is_null()).then(|| {
        unsafe { CStr::from_ptr(raw) }
            .to_string_lossy()
            .into_owned()
            .into()
    })
}

/// The folder of the player for saves and settings, created if missing.
pub fn user_data_path(organization: &str, application: &str) -> Option<PathBuf> {
    let (organization, application) = (cstring(organization), cstring(application));
    path(unsafe { sys::mge_user_data_path(organization.as_ptr(), application.as_ptr()) })
}

/// As early as possible, on the main thread. Panics get a report too. `directory` is created when there is something
/// to write; of the reports in it only the newest `max_reports` are kept (0: all).
pub fn install(directory: &std::path::Path, application: &str, max_reports: i32) -> Result<()> {
    let directory = cstring(&directory.to_string_lossy());
    let application = cstring(application);
    check(unsafe {
        sys::mge_crash_reports_install(directory.as_ptr(), application.as_ptr(), max_reports, true)
    })?;
    static HOOK: Once = Once::new();
    HOOK.call_once(|| {
        let previous = std::panic::take_hook();
        std::panic::set_hook(Box::new(move |info| {
            write(&info.to_string());
            previous(info);
        }));
    });
    Ok(())
}

pub fn remove() {
    unsafe { sys::mge_crash_reports_remove() }
}

/// A line of the report: the level, the seed... Up to 32 keys; an empty value removes one.
pub fn set_note(key: &str, value: &str) {
    let (key, value) = (cstring(key), cstring(value));
    unsafe { sys::mge_crash_reports_note(key.as_ptr(), value.as_ptr()) }
}

/// Writes one now, for errors that the game catches. `None`: they aren't installed.
pub fn write(reason: &str) -> Option<PathBuf> {
    let reason = cstring(reason);
    path(unsafe { sys::mge_crash_reports_write(reason.as_ptr()) })
}

/// The newest one in a directory, to tell the player about it.
pub fn newest(directory: &std::path::Path) -> Option<PathBuf> {
    let directory = cstring(&directory.to_string_lossy());
    path(unsafe { sys::mge_crash_reports_newest(directory.as_ptr()) })
}

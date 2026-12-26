//! Replays (#537): the input and the time of each frame in a file; played back, the game does the same again. Without
//! code: `MGE_RECORD=<file>` and then `mge replay <file>`.

use crate::{check, cstring, sys, App, Result};
use std::path::Path;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ReplayMode {
    Off,
    Recording,
    Playing,
}

/// In [`crate::Game::init`]. The file has what was recorded up to a crash.
pub fn record(app: &mut App, path: &Path) -> Result<()> {
    let path = cstring(&path.to_string_lossy());
    check(unsafe { sys::mge_replay_record(app.raw, path.as_ptr()) })
}

/// In [`crate::Game::init`]. The application stops at its end, and [`crate::run`] returns 1 if the state was another in
/// some frame. `real_time`: as fast as it was, to watch it; if not, as fast as it can.
pub fn play(app: &mut App, path: &Path, real_time: bool) -> Result<()> {
    let path = cstring(&path.to_string_lossy());
    check(unsafe { sys::mge_replay_play(app.raw, path.as_ptr(), real_time) })
}

pub fn mode(app: &App) -> ReplayMode {
    match unsafe { sys::mge_replay_get_mode(app.raw) } {
        sys::mge_replay_mode_MGE_REPLAY_RECORDING => ReplayMode::Recording,
        sys::mge_replay_mode_MGE_REPLAY_PLAYING => ReplayMode::Playing,
        _ => ReplayMode::Off,
    }
}

/// Something that is different each time: a seed, the date. Recording or without a replay this returns `now`; playing,
/// what it was then. Ask in the same order for the same name.
pub fn value(app: &mut App, name: &str, now: u64) -> u64 {
    let name = cstring(name);
    unsafe { sys::mge_replay_value(app.raw, name.as_ptr(), now) }
}

/// In `update`: this is part of the state that is compared after each frame, for a game that keeps it outside of
/// entities. As many times as needed. Without any call, what is compared is the Transform of every entity.
pub fn add_state(app: &mut App, bytes: &[u8]) {
    unsafe { sys::mge_replay_add_state(app.raw, bytes.as_ptr().cast(), bytes.len()) }
}

/// Recorded or played so far.
pub fn frame(app: &App) -> u64 {
    unsafe { sys::mge_replay_frame(app.raw) }
}

/// Of the file that is played.
pub fn frame_count(app: &App) -> u64 {
    unsafe { sys::mge_replay_frame_count(app.raw) }
}

/// The first frame that had another state (from 1).
pub fn diverged_at(app: &App) -> Option<u64> {
    let frame = unsafe { sys::mge_replay_diverged_at(app.raw) };
    (frame > 0).then_some(frame)
}

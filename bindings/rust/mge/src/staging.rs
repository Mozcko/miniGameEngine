//! Characters that go to their marks (#546): they walk there, turn, and sit down exactly where the seat is.
//!
//! ```no_run
//! # fn f(app: &mut mge::App, ana: mge::Entity) -> mge::Result<()> {
//! use mge::staging::{StagePose, StageSet, Walk};
//! let mut stage = StageSet::new();
//! stage.set_mark("bench", [4.0, 0.0, 2.0], 90.0, Some("sit"))?;
//! let mut ana = app.actor(ana); // The root of a model instance
//! ana.set_staging(Some("Idle"), None)?;
//! ana.set_gait("walk", Some("Walk"), 0.0)?;
//! ana.set_staging_pose("sit", &StagePose { enter: Some("SitDown"), ..Default::default() })?;
//! ana.walk_to_mark(&stage, "bench", &Walk::default())?;
//! # Ok(()) }
//! ```

use crate::acting::Actor;
use crate::{check, cstring, sys, NavMesh, Result};
use std::ffi::{CStr, CString};
use std::ptr::null;

/// The marks of a scene, and its floor. The characters keep nothing of it.
#[derive(Debug)]
pub struct StageSet {
    raw: *mut sys::mge_stage,
}

impl Default for StageSet {
    fn default() -> Self {
        Self::new()
    }
}

impl Drop for StageSet {
    fn drop(&mut self) {
        unsafe { sys::mge_stage_destroy(self.raw) }
    }
}

impl StageSet {
    pub fn new() -> Self {
        StageSet {
            raw: unsafe { sys::mge_stage_create() },
        }
    }
    /// Adds it, or changes the one with that name. `yaw`: to where one looks from there, in degrees: 0 along +Z, 90
    /// along +X. `pose`: what one does there, of `Actor::set_staging_pose`; `None`: stand.
    pub fn set_mark(
        &mut self,
        name: &str,
        position: [f32; 3],
        yaw: f32,
        pose: Option<&str>,
    ) -> Result<()> {
        let name = cstring(name);
        let pose = pose.map(cstring);
        check(unsafe {
            sys::mge_stage_set_mark(
                self.raw,
                name.as_ptr(),
                position.as_ptr(),
                yaw,
                pointer(&pose),
            )
        })
    }
    /// Where one can walk, which it copies. `None`: everywhere, in straight lines.
    pub fn set_floor(&mut self, floor: Option<&NavMesh>) -> Result<()> {
        check(unsafe { sys::mge_stage_set_floor(self.raw, floor.map_or(null(), |f| f.raw)) })
    }
}

/// Something that a character does at a mark. Clips: to get there, meanwhile, and to leave; without `enter` or `exit`,
/// the other one backwards.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct StagePose<'a> {
    pub enter: Option<&'a str>,
    pub looping: Option<&'a str>,
    pub exit: Option<&'a str>,
    /// Metres in front of the mark, from where it enters; < 0: as far as the clip goes, or 0.45
    pub approach: f32,
}

impl Default for StagePose<'_> {
    fn default() -> Self {
        StagePose {
            enter: None,
            looping: None,
            exit: None,
            approach: -1.0,
        }
    }
}

/// How to go to a place.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Walk<'a> {
    pub gait: &'a str,
    /// To be there after them; 0: as long as it takes
    pub seconds: f32,
    /// Metres before the point, to go to somebody and not into them. Not for marks
    pub short_of: f32,
}

impl Default for Walk<'_> {
    fn default() -> Self {
        Walk {
            gait: "walk",
            seconds: 0.0,
            short_of: 0.0,
        }
    }
}

fn pointer(text: &Option<CString>) -> *const std::ffi::c_char {
    text.as_ref().map_or(null(), |t| t.as_ptr())
}

impl Actor<'_> {
    /// It can go to marks. `idle`: a clip for when it stands; `None`: its animation goes on. `root`: the joint that takes
    /// the body with it in the clips; `None`: the first one.
    pub fn set_staging(&mut self, idle: Option<&str>, root: Option<&str>) -> Result<()> {
        let (idle, root) = (idle.map(cstring), root.map(cstring));
        check(unsafe {
            sys::mge_staging_setup(self.raw, self.entity.0, pointer(&idle), pointer(&root))
        })
    }
    /// A way to walk; "walk" is the usual one. `clip`: of both steps. `speed`: metres per second; 0: that of the clip, if
    /// its root moves, or 1.4.
    pub fn set_gait(&mut self, name: &str, clip: Option<&str>, speed: f32) -> Result<()> {
        let name = cstring(name);
        let clip = clip.map(cstring);
        check(unsafe {
            sys::mge_staging_set_gait(
                self.raw,
                self.entity.0,
                name.as_ptr(),
                pointer(&clip),
                speed,
            )
        })
    }
    /// Something it does at a mark, such as "sit".
    pub fn set_staging_pose(&mut self, name: &str, pose: &StagePose) -> Result<()> {
        let name = cstring(name);
        let enter = pose.enter.map(cstring);
        let looping = pose.looping.map(cstring);
        let exit = pose.exit.map(cstring);
        check(unsafe {
            sys::mge_staging_set_pose(
                self.raw,
                self.entity.0,
                name.as_ptr(),
                pointer(&enter),
                pointer(&looping),
                pointer(&exit),
                pose.approach,
            )
        })
    }
    /// Goes there, instead of what it was doing: it leaves its pose, turns, walks, and takes the pose of the mark.
    pub fn walk_to_mark(&mut self, stage: &StageSet, mark: &str, how: &Walk) -> Result<()> {
        let mark = cstring(mark);
        let gait = cstring(how.gait);
        check(unsafe {
            sys::mge_staging_walk(
                self.raw,
                self.entity.0,
                stage.raw,
                mark.as_ptr(),
                gait.as_ptr(),
                how.seconds,
            )
        })
    }
    /// The same to a point. `yaw`: how it stands there; `None`: as it arrives.
    pub fn walk_to(
        &mut self,
        stage: Option<&StageSet>,
        point: [f32; 3],
        yaw: Option<f32>,
        how: &Walk,
    ) -> Result<()> {
        let gait = cstring(how.gait);
        check(unsafe {
            sys::mge_staging_walk_to(
                self.raw,
                self.entity.0,
                stage.map_or(null(), |s| s.raw),
                point.as_ptr(),
                yaw.as_ref().map_or(null(), |y| y as *const f32),
                how.short_of,
                gait.as_ptr(),
                how.seconds,
            )
        })
    }
    /// Turns to a point, on the spot. `seconds` 0: as long as it takes.
    pub fn turn_to(&mut self, point: [f32; 3], seconds: f32) -> Result<()> {
        check(unsafe { sys::mge_staging_turn(self.raw, self.entity.0, point.as_ptr(), seconds) })
    }
    /// Leaves its pose.
    pub fn stand(&mut self) -> Result<()> {
        check(unsafe { sys::mge_staging_stand(self.raw, self.entity.0) })
    }
    /// It is there at once.
    pub fn place_at_mark(&mut self, stage: &StageSet, mark: &str) -> Result<()> {
        let mark = cstring(mark);
        check(unsafe { sys::mge_staging_place(self.raw, self.entity.0, stage.raw, mark.as_ptr()) })
    }
    /// As if the time had passed.
    pub fn finish_staging(&mut self) {
        unsafe { sys::mge_staging_finish(self.raw, self.entity.0) }
    }
    /// Where it is; it leaves its pose, too.
    pub fn stop_staging(&mut self) {
        unsafe { sys::mge_staging_stop(self.raw, self.entity.0) }
    }
    /// Until it is there and has turned or sat down. 0: it isn't going anywhere.
    pub fn staging_seconds_left(&self) -> f32 {
        unsafe { sys::mge_staging_seconds_left(self.raw, self.entity.0) }
    }
    /// The pose that it has or is taking.
    pub fn staging_pose(&self) -> Option<String> {
        // SAFETY: NULL or a NUL-terminated string that is copied at once
        let name = unsafe { sys::mge_staging_pose(self.raw, self.entity.0) };
        (!name.is_null()).then(|| {
            unsafe { CStr::from_ptr(name) }
                .to_string_lossy()
                .into_owned()
        })
    }
}

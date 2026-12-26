//! 2D characters on skeletons, made in DragonBones (#534). Pixels with y down, angles in radians, clockwise.
//!
//! ```no_run
//! # fn f(app: &mut mge::App) -> mge::Result<()> {
//! use mge::rigs::{Rig, RigPlace, RigPlay, RigPlayer};
//! let rig = Rig::load("rigs/fox_ske.json", None)?;
//! let mut fox = RigPlayer::new(&rig);
//! fox.play("run", &RigPlay::default())?;
//! fox.update(1.0 / 60.0); // In update; then App::rig in render
//! # Ok(()) }
//! ```

use crate::{check, cstring, last_error, sys, App, Result, Texture};
use std::ffi::{c_char, CStr};

fn owned(raw: *const c_char) -> Option<String> {
    // SAFETY: NULL or a valid NUL-terminated string of the rig
    (!raw.is_null()).then(|| {
        unsafe { CStr::from_ptr(raw) }
            .to_string_lossy()
            .into_owned()
    })
}

/// The file: bones, pictures, meshes, skins and clips. One for all who look like it.
#[derive(Debug)]
pub struct Rig {
    raw: *mut sys::mge_rig,
}

impl Rig {
    fn wrap(raw: *mut sys::mge_rig, code: i32) -> Result<Rig> {
        if raw.is_null() {
            return Err(last_error(code));
        }
        Ok(Rig { raw })
    }
    /// `hero_ske.json`, with `hero_tex.json` next to it. Relative to the asset root, also in packs. `armature`: which
    /// one of the file, `None` = the first.
    pub fn load(path: &str, armature: Option<&str>) -> Result<Rig> {
        let path = cstring(path);
        let armature = cstring(armature.unwrap_or(""));
        let raw = unsafe { sys::mge_rig_load(path.as_ptr(), armature.as_ptr()) };
        Self::wrap(raw, sys::MGE_ERROR_NOT_FOUND)
    }
    /// The two files as text; `atlas` can be empty if it is inside the first one.
    pub fn parse(skeleton: &str, atlas: &str, armature: Option<&str>) -> Result<Rig> {
        let skeleton = cstring(skeleton);
        let atlas = cstring(atlas);
        let armature = cstring(armature.unwrap_or(""));
        let raw =
            unsafe { sys::mge_rig_parse(skeleton.as_ptr(), atlas.as_ptr(), armature.as_ptr()) };
        Self::wrap(raw, sys::MGE_ERROR_INVALID_ARGUMENT)
    }
    /// The path of its picture; empty without one.
    pub fn texture(&self) -> String {
        owned(unsafe { sys::mge_rig_texture(self.raw) }).unwrap_or_default()
    }
    /// Names and seconds.
    pub fn clips(&self) -> Vec<(String, f32)> {
        (0..unsafe { sys::mge_rig_clip_count(self.raw) })
            .filter_map(|i| {
                let name = owned(unsafe { sys::mge_rig_clip_name(self.raw, i) })?;
                Some((name, unsafe { sys::mge_rig_clip_duration(self.raw, i) }))
            })
            .collect()
    }
    pub fn skins(&self) -> Vec<String> {
        (0..unsafe { sys::mge_rig_skin_count(self.raw) })
            .filter_map(|i| owned(unsafe { sys::mge_rig_skin_name(self.raw, i) }))
            .collect()
    }
}

impl Drop for Rig {
    fn drop(&mut self) {
        unsafe { sys::mge_rig_destroy(self.raw) }
    }
}

/// How a clip is played.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct RigPlay<'a> {
    /// Above 0: over what the lower ones do, only what the clip moves, until it ends
    pub layer: i32,
    /// Seconds to blend in; `None`: what the clip says, or 0.15
    pub fade: Option<f32>,
    pub speed: f32,
    /// `None`: what the clip says
    pub looping: Option<bool>,
    /// Only this joint and those after it
    pub joint: Option<&'a str>,
    /// Even if it is already playing
    pub restart: bool,
}

impl Default for RigPlay<'_> {
    fn default() -> Self {
        let mut raw: sys::mge_rig_play_params = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_rig_play_params_default(&mut raw) };
        RigPlay {
            layer: raw.layer,
            fade: (raw.fade >= 0.0).then_some(raw.fade),
            speed: raw.speed,
            looping: (raw.loop_ >= 0).then_some(raw.loop_ != 0),
            joint: None,
            restart: raw.restart,
        }
    }
}

/// A joint turns to a point in every update, after the clips: a head that looks, an arm that reaches.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct RigGoal {
    /// In the rig's space: [`RigPlace::to_local`]
    pub target: [f32; 2],
    /// The parent turns too, so that the tip gets there: an arm, a leg
    pub two_bones: bool,
    /// Which way that elbow or knee goes
    pub bend_positive: bool,
    /// 0..1
    pub weight: f32,
    /// Without `two_bones`: what looks there, as an angle from the bone
    pub facing: f32,
    /// ...and how far it may turn from where the clips have it
    pub max_turn: f32,
}

impl Default for RigGoal {
    fn default() -> Self {
        let mut raw: sys::mge_rig_goal = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_rig_goal_default(&mut raw) };
        RigGoal {
            target: raw.target,
            two_bones: raw.two_bones,
            bend_positive: raw.bend_positive,
            weight: raw.weight,
            facing: raw.facing,
            max_turn: raw.max_turn,
        }
    }
}

/// Where a rig is drawn, and how.
#[derive(Debug, Clone, Copy)]
pub struct RigPlace<'a> {
    /// Of the rig's origin, in logical pixels
    pub position: [f32; 2],
    pub rotation: f32,
    /// -1, 1 looks the other way
    pub scale: [f32; 2],
    pub tint: [f32; 4],
    /// Pixel art
    pub nearest: bool,
    /// As in [`Sprite`](crate::lighting2d::Sprite)
    pub normal_map: Option<&'a Texture>,
}

impl Default for RigPlace<'_> {
    fn default() -> Self {
        let mut raw: sys::mge_rig_place = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_rig_place_default(&mut raw) };
        RigPlace {
            position: raw.position,
            rotation: raw.rotation,
            scale: raw.scale,
            tint: raw.tint,
            nearest: raw.nearest,
            normal_map: None,
        }
    }
}

impl RigPlace<'_> {
    fn raw(&self) -> sys::mge_rig_place {
        sys::mge_rig_place {
            struct_size: std::mem::size_of::<sys::mge_rig_place>(),
            position: self.position,
            rotation: self.rotation,
            scale: self.scale,
            tint: self.tint,
            nearest: self.nearest,
            normal_map: self.normal_map.map_or(std::ptr::null_mut(), |t| t.raw),
        }
    }
    /// From logical pixels to the rig's space.
    pub fn to_local(&self, point: [f32; 2]) -> [f32; 2] {
        let mut out = [0.0; 2];
        let [x, y] = &mut out;
        unsafe { sys::mge_rig_to_local(&self.raw(), point[0], point[1], x, y) };
        out
    }
}

/// One character: its clips play in layers, each blending into the next.
#[derive(Debug)]
pub struct RigPlayer {
    raw: *mut sys::mge_rig_player,
}

impl RigPlayer {
    /// Playing the default clip of the file, if any. It keeps what it needs of the rig.
    pub fn new(rig: &Rig) -> RigPlayer {
        RigPlayer {
            raw: unsafe { sys::mge_rig_player_create(rig.raw) },
        }
    }
    /// Each frame, with the time since the last one.
    pub fn update(&mut self, dt: f32) {
        unsafe { sys::mge_rig_player_update(self.raw, dt) }
    }
    /// One that is already playing goes on, with this speed.
    pub fn play(&mut self, clip: &str, options: &RigPlay) -> Result<()> {
        let clip = cstring(clip);
        let joint = options.joint.map(cstring);
        let params = sys::mge_rig_play_params {
            struct_size: std::mem::size_of::<sys::mge_rig_play_params>(),
            layer: options.layer,
            fade: options.fade.unwrap_or(-1.0),
            speed: options.speed,
            loop_: options.looping.map_or(-1, i32::from),
            joint: joint.as_ref().map_or(std::ptr::null(), |j| j.as_ptr()),
            restart: options.restart,
        };
        check(unsafe { sys::mge_rig_player_play(self.raw, clip.as_ptr(), &params) })
    }
    pub fn stop(&mut self, layer: i32, fade: f32) {
        unsafe { sys::mge_rig_player_stop(self.raw, layer, fade) }
    }
    pub fn set_speed(&mut self, speed: f32, layer: i32) {
        unsafe { sys::mge_rig_player_set_speed(self.raw, speed, layer) }
    }
    pub fn set_time(&mut self, seconds: f32, layer: i32) {
        unsafe { sys::mge_rig_player_set_time(self.raw, seconds, layer) }
    }
    /// The one that is playing.
    pub fn clip(&self, layer: i32) -> Option<String> {
        owned(unsafe { sys::mge_rig_player_clip(self.raw, layer) })
    }
    pub fn time(&self, layer: i32) -> f32 {
        unsafe { sys::mge_rig_player_time(self.raw, layer) }
    }
    /// A one-shot clip at its end, or no clip.
    pub fn finished(&self, layer: i32) -> bool {
        unsafe { sys::mge_rig_player_finished(self.raw, layer) }
    }
    /// Seen from the next update on.
    pub fn set_skin(&mut self, skin: &str) -> Result<()> {
        let skin = cstring(skin);
        check(unsafe { sys::mge_rig_player_set_skin(self.raw, skin.as_ptr()) })
    }
    /// Any piece of the rig instead of what the clips show there; `""`: nothing, `None`: what the clips show again.
    pub fn set_piece(&mut self, slot: &str, piece: Option<&str>) -> Result<()> {
        let slot = cstring(slot);
        let piece = piece.map(cstring);
        let raw = piece.as_ref().map_or(std::ptr::null(), |p| p.as_ptr());
        check(unsafe { sys::mge_rig_player_set_piece(self.raw, slot.as_ptr(), raw) })
    }
    /// On top of the clips' colour (multiplied).
    pub fn set_color(&mut self, slot: &str, color: [f32; 4]) -> Result<()> {
        let slot = cstring(slot);
        check(unsafe { sys::mge_rig_player_set_color(self.raw, slot.as_ptr(), color.as_ptr()) })
    }
    /// `None`: no more.
    pub fn set_goal(&mut self, joint: &str, goal: Option<&RigGoal>) -> Result<()> {
        let joint = cstring(joint);
        let goal = goal.map(|g| sys::mge_rig_goal {
            struct_size: std::mem::size_of::<sys::mge_rig_goal>(),
            target: g.target,
            two_bones: g.two_bones,
            bend_positive: g.bend_positive,
            weight: g.weight,
            facing: g.facing,
            max_turn: g.max_turn,
        });
        let raw = goal.as_ref().map_or(std::ptr::null(), std::ptr::from_ref);
        check(unsafe { sys::mge_rig_player_set_goal(self.raw, joint.as_ptr(), raw) })
    }
    /// Markers that the clips passed in the last update.
    pub fn events(&self) -> Vec<String> {
        (0..unsafe { sys::mge_rig_player_event_count(self.raw) })
            .filter_map(|i| owned(unsafe { sys::mge_rig_player_event(self.raw, i) }))
            .collect()
    }
    pub fn fired(&self, event: &str) -> bool {
        let event = cstring(event);
        unsafe { sys::mge_rig_player_fired(self.raw, event.as_ptr()) }
    }
    /// Where a joint and the far end of its bone are, for what it holds; without `place`, in the rig's space. `None`:
    /// there is no such joint.
    pub fn joint(&self, joint: &str, place: Option<&RigPlace>) -> Option<([f32; 2], [f32; 2])> {
        let joint = cstring(joint);
        let place = place.map(RigPlace::raw);
        let raw = place.as_ref().map_or(std::ptr::null(), std::ptr::from_ref);
        let (mut at, mut tip) = ([0.0; 2], [0.0; 2]);
        let found = unsafe {
            sys::mge_rig_player_joint(
                self.raw,
                joint.as_ptr(),
                raw,
                at.as_mut_ptr(),
                tip.as_mut_ptr(),
            )
        };
        found.then_some((at, tip))
    }
}

impl Drop for RigPlayer {
    fn drop(&mut self) {
        unsafe { sys::mge_rig_player_destroy(self.raw) }
    }
}

impl App {
    /// In `render`, in the same batches as [`App::sprite`]. `texture`: the one of [`Rig::texture`].
    pub fn rig(&mut self, texture: &Texture, player: &RigPlayer, place: &RigPlace) {
        unsafe { sys::mge_ui_rig(self.raw, texture.raw, player.raw, &place.raw()) };
    }
}

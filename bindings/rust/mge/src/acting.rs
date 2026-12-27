//! Characters that act (#541-#545): overlays, gestures, faces and mouths, over the animation of a glTF model.
//!
//! ```no_run
//! # fn f(app: &mut mge::App, ana: mge::Entity) -> mge::Result<()> {
//! use mge::acting::VisemeTrack;
//! let mut ana = app.actor(ana); // The root of a model instance
//! ana.face_from_model()?;
//! ana.basic_gestures("head", None, None)?;
//! ana.feel("angry", 0.6, 0.35)?;
//! ana.gesture("nod", 1.0, 0.0)?;
//! ana.speak(&VisemeTrack::from_text("Who told you that?", 0.0, "en")?, 0.0)?;
//! # Ok(()) }
//! ```

use crate::{check, cstring, last_error, sys, App, Entity, Result};
use std::ffi::CStr;
use std::ptr::null;

/// How a clip goes over what is below.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum LayerBlend {
    /// Instead of it, as much as the weight says
    #[default]
    Replace,
    /// On top: what it changes from its first frame
    Additive,
    /// On top: what it changes from the rest pose of the skeleton
    AdditiveFromRest,
}

/// Where the head and the eyes of a character want to be, in degrees to its left and up.
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct AttentionGaze {
    pub head: [f32; 2],
    pub eyes: [f32; 2],
    /// How much of the head's; 0: it does what the animation says
    pub weight: f32,
}

/// How a character looks at things. Angles in degrees: to the sides, and up or down.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct AttentionSettings {
    /// From the origin of the character; where others look at, too
    pub eyes: [f32; 3],
    /// Beyond, it doesn't look
    pub reach: [f32; 2],
    pub eyes_limit: [f32; 2],
    /// To get there, more or less
    pub head_seconds: f32,
    pub eyes_seconds: f32,
    /// Of all of it: 0 to 1
    pub strength: f32,
}

/// What a mouth does during a voice; released on drop, and the mouths that say it go on.
#[derive(Debug)]
pub struct VisemeTrack {
    raw: *mut sys::mge_viseme_track,
}

/// One of its moments.
#[derive(Debug, Clone, PartialEq)]
pub struct VisemeKey {
    pub time: f32,
    /// "sil", "PP", "aa"...
    pub viseme: String,
    pub weight: f32,
}

impl VisemeTrack {
    fn wrap(raw: *mut sys::mge_viseme_track, code: i32) -> Result<VisemeTrack> {
        if raw.is_null() {
            return Err(last_error(code));
        }
        Ok(VisemeTrack { raw })
    }
    /// Made with `mge lipsync voice.ogg`, Rhubarb or Amazon Polly. Relative to the asset root, also in packs.
    pub fn load(path: &str) -> Result<VisemeTrack> {
        let path = cstring(path);
        let raw = unsafe { sys::mge_viseme_track_load(path.as_ptr()) };
        Self::wrap(raw, sys::MGE_ERROR_NOT_FOUND)
    }
    /// The same from its text.
    pub fn parse(text: &str) -> Result<VisemeTrack> {
        let text = cstring(text);
        let raw = unsafe { sys::mge_viseme_track_parse(text.as_ptr()) };
        Self::wrap(raw, sys::MGE_ERROR_INVALID_ARGUMENT)
    }
    /// Guessed from what is said, in English ("en") or Spanish ("es"). `seconds` 0: as long as it takes to say it.
    pub fn from_text(text: &str, seconds: f32, language: &str) -> Result<VisemeTrack> {
        let text = cstring(text);
        let language = cstring(language);
        let raw =
            unsafe { sys::mge_viseme_track_from_text(text.as_ptr(), seconds, language.as_ptr()) };
        Self::wrap(raw, sys::MGE_ERROR_INVALID_ARGUMENT)
    }
    pub fn duration(&self) -> f32 {
        unsafe { sys::mge_viseme_track_duration(self.raw) }
    }
    pub fn keys(&self) -> Vec<VisemeKey> {
        (0..unsafe { sys::mge_viseme_track_key_count(self.raw) })
            .filter_map(|i| {
                let (mut time, mut weight) = (0.0, 0.0);
                // SAFETY: NULL or a static NUL-terminated name
                let name =
                    unsafe { sys::mge_viseme_track_key(self.raw, i, &mut time, &mut weight) };
                (!name.is_null()).then(|| VisemeKey {
                    time,
                    viseme: unsafe { CStr::from_ptr(name) }
                        .to_string_lossy()
                        .into_owned(),
                    weight,
                })
            })
            .collect()
    }
}

impl Drop for VisemeTrack {
    fn drop(&mut self) {
        unsafe { sys::mge_viseme_track_destroy(self.raw) }
    }
}

/// A character, see [`App::actor`]. It holds nothing: make it again whenever it is needed.
#[derive(Debug)]
pub struct Actor<'a> {
    pub(crate) raw: *mut sys::mge_app,
    pub(crate) entity: Entity,
    _app: std::marker::PhantomData<&'a mut App>,
}

impl App {
    /// `entity`: the root of a model instance, or any entity above its skinned and morphed nodes.
    pub fn actor(&mut self, entity: Entity) -> Actor<'_> {
        Actor {
            raw: self.raw,
            entity,
            _app: std::marker::PhantomData,
        }
    }
}

impl Actor<'_> {
    pub fn entity(&self) -> Entity {
        self.entity
    }

    /// The `overlay_*` calls stay until this one: each frame, clear and say again where each clip is.
    pub fn clear_overlay(&mut self) {
        unsafe { sys::mge_overlay_clear(self.raw, self.entity.0) }
    }
    /// A clip over the animation, now at `time` seconds. `joint`: only this one and those below; `None`: all.
    pub fn overlay_clip(
        &mut self,
        clip: &str,
        time: f32,
        looping: bool,
        weight: f32,
        joint: Option<&str>,
        blend: LayerBlend,
    ) -> Result<()> {
        let clip = cstring(clip);
        let joint = cstring(joint.unwrap_or(""));
        let blend = match blend {
            LayerBlend::Replace => sys::MGE_BLEND_REPLACE,
            LayerBlend::Additive => sys::MGE_BLEND_ADDITIVE,
            LayerBlend::AdditiveFromRest => sys::MGE_BLEND_ADDITIVE_FROM_REST,
        };
        check(unsafe {
            sys::mge_overlay_play(
                self.raw,
                self.entity.0,
                clip.as_ptr(),
                time,
                looping,
                weight,
                joint.as_ptr(),
                blend,
            )
        })
    }
    pub fn overlay_morph(&mut self, target: &str, value: f32, weight: f32) -> Result<()> {
        let target = cstring(target);
        check(unsafe {
            sys::mge_overlay_set_morph(self.raw, self.entity.0, target.as_ptr(), value, weight)
        })
    }
    /// Turns a joint a little more, in degrees around the axes of the character: x nods, y turns, z tilts.
    pub fn overlay_turn(&mut self, joint: &str, degrees: [f32; 3]) -> Result<()> {
        let joint = cstring(joint);
        check(unsafe {
            sys::mge_overlay_turn_joint(self.raw, self.entity.0, joint.as_ptr(), degrees.as_ptr())
        })
    }

    /// Adds the gestures of a `.gestures.json`, relative to the asset root, also in packs.
    pub fn load_gestures(&mut self, path: &str) -> Result<()> {
        let path = cstring(path);
        check(unsafe { sys::mge_gestures_load(self.raw, self.entity.0, path.as_ptr()) })
    }
    /// The same from its text.
    pub fn parse_gestures(&mut self, json: &str) -> Result<()> {
        let json = cstring(json);
        check(unsafe { sys::mge_gestures_parse(self.raw, self.entity.0, json.as_ptr()) })
    }
    /// For any skeleton: "nod", "shake" and "tilt" with the head, "shrug" with the shoulders.
    pub fn basic_gestures(
        &mut self,
        head: &str,
        shoulder_left: Option<&str>,
        shoulder_right: Option<&str>,
    ) -> Result<()> {
        let head = cstring(head);
        let left = cstring(shoulder_left.unwrap_or(""));
        let right = cstring(shoulder_right.unwrap_or(""));
        check(unsafe {
            sys::mge_gestures_basic(
                self.raw,
                self.entity.0,
                head.as_ptr(),
                left.as_ptr(),
                right.as_ptr(),
            )
        })
    }
    /// A short movement over whatever it is doing. `from`: seconds of it that have passed.
    pub fn gesture(&mut self, name: &str, weight: f32, from: f32) -> Result<()> {
        let name = cstring(name);
        check(unsafe {
            sys::mge_gesture_play(self.raw, self.entity.0, name.as_ptr(), weight, from)
        })
    }
    /// `None`: all of them.
    pub fn stop_gesture(&mut self, name: Option<&str>) {
        let name = name.map(cstring);
        let raw = name.as_ref().map_or(null(), |n| n.as_ptr());
        unsafe { sys::mge_gesture_stop(self.raw, self.entity.0, raw) }
    }
    /// `None`: any of them.
    pub fn is_gesturing(&self, name: Option<&str>) -> bool {
        let name = name.map(cstring);
        let raw = name.as_ref().map_or(null(), |n| n.as_ptr());
        unsafe { sys::mge_gesture_playing(self.raw, self.entity.0, raw) }
    }

    /// What its face has, and the shapes of its mouth: a `.face.json`, relative to the asset root, also in packs.
    pub fn load_face(&mut self, path: &str) -> Result<()> {
        let path = cstring(path);
        check(unsafe { sys::mge_face_load(self.raw, self.entity.0, path.as_ptr()) })
    }
    /// The same from its text.
    pub fn parse_face(&mut self, json: &str) -> Result<()> {
        let json = cstring(json);
        check(unsafe { sys::mge_face_parse(self.raw, self.entity.0, json.as_ptr()) })
    }
    /// From its morph targets, with the names of ARKit or Oculus.
    pub fn face_from_model(&mut self) -> Result<()> {
        check(unsafe { sys::mge_face_from_model(self.raw, self.entity.0) })
    }
    /// Goes there from what it feels now, in `seconds`. "" or "none": no emotion.
    pub fn feel(&mut self, emotion: &str, intensity: f32, seconds: f32) -> Result<()> {
        let emotion = cstring(emotion);
        check(unsafe {
            sys::mge_face_feel(
                self.raw,
                self.entity.0,
                emotion.as_ptr(),
                intensity,
                seconds,
            )
        })
    }
    /// How much of it, now.
    pub fn emotion(&self, name: &str) -> f32 {
        let name = cstring(name);
        unsafe { sys::mge_face_emotion(self.raw, self.entity.0, name.as_ptr()) }
    }
    pub fn blink(&mut self) {
        unsafe { sys::mge_face_blink(self.raw, self.entity.0) }
    }
    /// 1: closed.
    pub fn lids(&self) -> f32 {
        unsafe { sys::mge_face_lids(self.raw, self.entity.0) }
    }
    /// The eyes, in degrees.
    pub fn look(&mut self, left: f32, up: f32) {
        unsafe { sys::mge_face_look(self.raw, self.entity.0, left, up) }
    }
    /// Blinks and small jumps of the eyes: seconds between them, more or less; 0: none. `seed`: 0 = another one for
    /// each character. After giving it a face.
    pub fn set_idle_face(
        &mut self,
        blink_every: f32,
        glance_every: f32,
        glance_degrees: f32,
        seed: u32,
    ) {
        unsafe {
            sys::mge_face_set_idle(
                self.raw,
                self.entity.0,
                blink_every,
                glance_every,
                glance_degrees,
                seed,
            )
        }
    }

    /// It can look at things: the eyes first, then the head, and the back a little. `head`: the joint; `None`: the one
    /// whose name ends in "head", and if there is none only the eyes look.
    pub fn set_attention(&mut self, head: Option<&str>) -> Result<()> {
        let head = head.map(cstring);
        let raw = head.as_ref().map_or(null(), |n| n.as_ptr());
        check(unsafe { sys::mge_attention_setup(self.raw, self.entity.0, raw) })
    }
    /// It looks at the target with the highest priority that it can see without turning around. `name`: who wants it;
    /// each one has one target, so call it again to change it. In the eyes of `target`, if it has an attention, too, or at
    /// `point` from it, in its axes. `weight` 0.5: only halfway there.
    pub fn look_at(
        &mut self,
        name: &str,
        target: Entity,
        point: Option<[f32; 3]>,
        priority: f32,
        weight: f32,
    ) -> Result<()> {
        let name = cstring(name);
        let point = point.as_ref().map_or(null(), |p| p.as_ptr());
        check(unsafe {
            sys::mge_attention_look(
                self.raw,
                self.entity.0,
                name.as_ptr(),
                target.0,
                point,
                priority,
                weight,
            )
        })
    }
    /// The same, at a point in the world.
    pub fn look_at_point(
        &mut self,
        name: &str,
        point: [f32; 3],
        priority: f32,
        weight: f32,
    ) -> Result<()> {
        self.look_at(name, Entity::NULL, Some(point), priority, weight)
    }
    /// Forgets that target; `None`: all of them.
    pub fn look_away(&mut self, name: Option<&str>) {
        let name = name.map(cstring);
        let raw = name.as_ref().map_or(null(), |n| n.as_ptr());
        unsafe { sys::mge_attention_forget(self.raw, self.entity.0, raw) }
    }
    /// The name of the one that it looks at now.
    pub fn attention_target(&self) -> Option<String> {
        // SAFETY: NULL or a NUL-terminated string that is copied at once
        let name = unsafe { sys::mge_attention_target(self.raw, self.entity.0) };
        (!name.is_null()).then(|| {
            unsafe { CStr::from_ptr(name) }
                .to_string_lossy()
                .into_owned()
        })
    }
    /// Where the head and the eyes want to be now.
    pub fn attention_gaze(&self) -> AttentionGaze {
        let mut gaze = AttentionGaze::default();
        gaze.weight = unsafe {
            sys::mge_attention_gaze(
                self.raw,
                self.entity.0,
                gaze.head.as_mut_ptr(),
                gaze.eyes.as_mut_ptr(),
            )
        };
        gaze
    }
    /// How much a joint turns: its share of what is left to turn, against those after it, and its limit in degrees to the
    /// sides, and up or down. `share` 0: it doesn't.
    pub fn set_attention_joint(
        &mut self,
        joint: &str,
        share: f32,
        sides: f32,
        up: f32,
    ) -> Result<()> {
        let joint = cstring(joint);
        check(unsafe {
            sys::mge_attention_set_joint(self.raw, self.entity.0, joint.as_ptr(), share, sides, up)
        })
    }
    /// An error before [`Actor::set_attention`] or [`Actor::look_at`].
    pub fn attention_settings(&self) -> Result<AttentionSettings> {
        let mut s = unsafe { std::mem::zeroed::<sys::mge_attention_settings>() };
        s.struct_size = std::mem::size_of::<sys::mge_attention_settings>();
        check(unsafe { sys::mge_attention_get_settings(self.raw, self.entity.0, &mut s) })?;
        Ok(AttentionSettings {
            eyes: s.eyes,
            reach: s.reach,
            eyes_limit: s.eyes_limit,
            head_seconds: s.head_seconds,
            eyes_seconds: s.eyes_seconds,
            strength: s.strength,
        })
    }
    pub fn set_attention_settings(&mut self, settings: &AttentionSettings) -> Result<()> {
        let raw = sys::mge_attention_settings {
            struct_size: std::mem::size_of::<sys::mge_attention_settings>(),
            eyes: settings.eyes,
            reach: settings.reach,
            eyes_limit: settings.eyes_limit,
            head_seconds: settings.head_seconds,
            eyes_seconds: settings.eyes_seconds,
            strength: settings.strength,
        };
        check(unsafe { sys::mge_attention_set_settings(self.raw, self.entity.0, &raw) })
    }

    /// Moves the mouth. `offset`: seconds of it that have passed.
    pub fn speak(&mut self, track: &VisemeTrack, offset: f32) -> Result<()> {
        check(unsafe { sys::mge_lip_sync_speak(self.raw, self.entity.0, track.raw, offset) })
    }
    /// Each frame, with the time of the audio, so that they don't drift apart.
    pub fn follow_voice(&mut self, seconds: f32) {
        unsafe { sys::mge_lip_sync_follow(self.raw, self.entity.0, seconds) }
    }
    /// Without a track: the mouth opens with the loudness of the voice, 0 to 1. Each frame.
    pub fn voice_level(&mut self, level: f32) {
        unsafe { sys::mge_lip_sync_set_level(self.raw, self.entity.0, level) }
    }
    pub fn stop_speaking(&mut self) {
        unsafe { sys::mge_lip_sync_stop(self.raw, self.entity.0) }
    }
    pub fn is_speaking(&self) -> bool {
        unsafe { sys::mge_lip_sync_speaking(self.raw, self.entity.0) }
    }
    /// How much of a viseme ("PP", "aa"...), now.
    pub fn viseme(&self, name: &str) -> f32 {
        let name = cstring(name);
        unsafe { sys::mge_lip_sync_viseme(self.raw, self.entity.0, name.as_ptr()) }
    }
}

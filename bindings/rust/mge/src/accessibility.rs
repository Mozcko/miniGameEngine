//! Colour vision, contrast, high contrast and subtitles (#535).

use crate::{check, cstring, last_error, opt_string, sys, App, Result};

/// Which cones are missing or weak.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ColorDeficiency {
    /// Red
    Protan,
    /// Green: the most common one
    Deutan,
    /// Blue
    Tritan,
    /// No colours at all: only to simulate
    Achromat,
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct ColorVision {
    pub deficiency: ColorDeficiency,
    /// true: the game as somebody with it sees it, to check it. false: what they can't tell apart is moved to colours
    /// that they can, as an option for the player
    pub simulate: bool,
    /// 0-1: most people have a part of it
    pub strength: f32,
}

impl ColorVision {
    fn raw(&self) -> sys::mge_color_vision {
        sys::mge_color_vision {
            deficiency: match self.deficiency {
                ColorDeficiency::Protan => sys::MGE_COLOR_DEFICIENCY_PROTAN,
                ColorDeficiency::Deutan => sys::MGE_COLOR_DEFICIENCY_DEUTAN,
                ColorDeficiency::Tritan => sys::MGE_COLOR_DEFICIENCY_TRITAN,
                ColorDeficiency::Achromat => sys::MGE_COLOR_DEFICIENCY_ACHROMAT,
            },
            simulate: self.simulate,
            strength: self.strength,
        }
    }
}

/// A filter over the whole image, also the UI; `None` turns it off. `MGE_COLOR_VISION=deutan` starts any game with it.
pub fn set_color_vision(app: &mut App, vision: Option<ColorVision>) -> Result<()> {
    let raw = vision.map(|v| v.raw());
    let ptr = raw.as_ref().map_or(std::ptr::null(), |r| r as *const _);
    check(unsafe { sys::mge_set_color_vision(app.raw, ptr) })
}

/// The same for one colour, to choose or test a palette.
pub fn apply_color_vision(vision: ColorVision, rgb: [f32; 3]) -> [f32; 3] {
    let mut out = rgb;
    unsafe { sys::mge_color_vision_apply(&vision.raw(), rgb.as_ptr(), out.as_mut_ptr()) };
    out
}

/// Of two colours, 1 to 21 (WCAG 2): text needs 4.5, or 3 if it is large, and 7 with high contrast.
pub fn contrast_ratio(a: [f32; 3], b: [f32; 3]) -> f32 {
    unsafe { sys::mge_contrast_ratio(a.as_ptr(), b.as_ptr()) }
}

/// Of the texts of the UI alone, on top of its scale; widgets grow with them.
pub fn set_text_scale(app: &mut App, scale: f32) {
    unsafe { sys::mge_ui_set_text_scale(app.raw, scale) }
}

/// The UI in white, black and yellow with outlines, or in the normal colours again.
pub fn set_high_contrast(app: &mut App, on: bool) {
    unsafe { sys::mge_ui_set_high_contrast(app.raw, on) }
}

/// Options for the player.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct SubtitleSettings {
    pub enabled: bool,
    /// Also sounds, \[Door creaks\]
    pub captions: bool,
    pub speaker_names: bool,
    pub speaker_colors: bool,
    /// On top of the scales of the UI
    pub text_scale: f32,
    /// 0-1, how opaque the box behind the text is
    pub background: f32,
    /// To read; only for lines without a length
    pub characters_per_second: f32,
    pub min_seconds: f32,
    pub max_seconds: f32,
    pub characters_per_line: i32,
    /// Longer texts are shown in parts
    pub lines: i32,
}

impl Default for SubtitleSettings {
    fn default() -> Self {
        let mut s = unsafe { std::mem::zeroed::<sys::mge_subtitle_settings>() };
        unsafe { sys::mge_subtitle_settings_default(&mut s) };
        Self {
            enabled: s.enabled,
            captions: s.captions,
            speaker_names: s.speaker_names,
            speaker_colors: s.speaker_colors,
            text_scale: s.text_scale,
            background: s.background,
            characters_per_second: s.characters_per_second,
            min_seconds: s.min_seconds,
            max_seconds: s.max_seconds,
            characters_per_line: s.characters_per_line,
            lines: s.lines,
        }
    }
}

pub fn set_subtitle_settings(app: &mut App, settings: &SubtitleSettings) -> Result<()> {
    let raw = sys::mge_subtitle_settings {
        struct_size: std::mem::size_of::<sys::mge_subtitle_settings>(),
        enabled: settings.enabled,
        captions: settings.captions,
        speaker_names: settings.speaker_names,
        speaker_colors: settings.speaker_colors,
        text_scale: settings.text_scale,
        background: settings.background,
        characters_per_second: settings.characters_per_second,
        min_seconds: settings.min_seconds,
        max_seconds: settings.max_seconds,
        characters_per_line: settings.characters_per_line,
        lines: settings.lines,
    };
    check(unsafe { sys::mge_subtitle_set_settings(app.raw, &raw) })
}

/// `seconds`: how long the voice speaks, 0 = as long as it takes to read. `delay`: seconds from now. Another line of the
/// same speaker ends the one before; those of others are shown together. Texts may have `{#ffcc00}colour{/}` and
/// `{b}bold{/b}`.
pub fn say(app: &mut App, speaker: &str, text: &str, seconds: f32, delay: f32) {
    let (speaker, text) = (cstring(speaker), cstring(text));
    unsafe { sys::mge_subtitle_say(app.raw, speaker.as_ptr(), text.as_ptr(), seconds, delay) };
}

/// A sound that matters, for who can't hear it.
pub fn caption(app: &mut App, sound: &str, seconds: f32, delay: f32) {
    let sound = cstring(sound);
    unsafe { sys::mge_subtitle_caption(app.raw, sound.as_ptr(), seconds, delay) };
}

/// Skipped: also what is still to come.
pub fn clear_subtitles(app: &mut App) {
    unsafe { sys::mge_subtitle_clear(app.raw) }
}

/// Without one of their own, speakers get one of a few that differ also for the colour-blind.
pub fn set_speaker_color(app: &mut App, speaker: &str, rgb: [f32; 3]) {
    let speaker = cstring(speaker);
    unsafe {
        sys::mge_subtitle_set_speaker_color(app.raw, speaker.as_ptr(), rgb[0], rgb[1], rgb[2])
    }
}

/// One that is shown.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Subtitle {
    pub speaker: String,
    pub text: String,
    /// A sound, not a voice
    pub caption: bool,
}

/// What is shown now, oldest first.
pub fn subtitles(app: &App) -> Vec<Subtitle> {
    (0..unsafe { sys::mge_subtitle_count(app.raw) })
        .map(|i| {
            let mut s = unsafe { std::mem::zeroed::<sys::mge_subtitle>() };
            unsafe { sys::mge_subtitle_get(app.raw, i, &mut s) };
            Subtitle {
                speaker: opt_string(s.speaker).unwrap_or_default(),
                text: opt_string(s.text).unwrap_or_default(),
                caption: s.caption,
            }
        })
        .collect()
}

/// Between `ui_begin` and `ui_end`. `bottom`: left free below, x the scale of the UI; 0 = 40.
pub fn draw_subtitles(app: &mut App, bottom: f32) {
    unsafe { sys::mge_subtitle_draw(app.raw, bottom) }
}

/// An .srt or .vtt file, for a video or a cutscene.
#[derive(Debug)]
pub struct SubtitleTrack {
    raw: *mut sys::mge_subtitle_track,
}

impl SubtitleTrack {
    /// Relative to the asset root, also in packs.
    pub fn load(path: &str) -> Result<Self> {
        let path = cstring(path);
        Self::from_raw(unsafe { sys::mge_subtitle_track_load(path.as_ptr()) })
    }
    pub fn parse(text: &str) -> Result<Self> {
        let text = cstring(text);
        Self::from_raw(unsafe { sys::mge_subtitle_track_parse(text.as_ptr()) })
    }
    fn from_raw(raw: *mut sys::mge_subtitle_track) -> Result<Self> {
        if raw.is_null() {
            Err(last_error(-1))
        } else {
            Ok(Self { raw })
        }
    }
    pub fn len(&self) -> usize {
        unsafe { sys::mge_subtitle_track_count(self.raw) as usize }
    }
    pub fn is_empty(&self) -> bool {
        self.len() == 0
    }
}

impl Drop for SubtitleTrack {
    fn drop(&mut self) {
        unsafe { sys::mge_subtitle_track_destroy(self.raw) }
    }
}

/// What the track has at this second, instead of the last call: each frame, with the time of the video or cutscene.
/// `None` takes it away. The track may be dropped any time.
pub fn follow(app: &mut App, track: Option<&SubtitleTrack>, seconds: f32) {
    let raw = track.map_or(std::ptr::null(), |t| t.raw as *const _);
    unsafe { sys::mge_subtitle_follow(app.raw, raw, seconds) }
}

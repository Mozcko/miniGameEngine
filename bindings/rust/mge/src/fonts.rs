//! Fonts, and the outline and shadow of texts (#533).

use crate::{check, cstring, last_error, sys, App, Result};

/// A font. `fonts/title.json` is made by `mge font Title.ttf` and is sharp at any size; released on drop, which
/// should not happen while texts of the frame that use it are waiting to be drawn.
#[derive(Debug)]
pub struct Font {
    raw: *mut sys::mge_font,
}

impl Font {
    /// Relative to the asset root (or absolute). A .ttf or .otf works, too, for texts of about `pixels`.
    pub fn load(app: &mut App, path: &str, pixels: f32) -> Result<Font> {
        let p = cstring(path);
        let raw = unsafe { sys::mge_font_load(app.raw, p.as_ptr(), pixels) };
        if raw.is_null() {
            return Err(last_error(-1));
        }
        Ok(Font { raw })
    }

    /// Width and height of a text of `pixels`.
    pub fn measure(&self, text: &str, pixels: f32) -> (f32, f32) {
        measure(self.raw, text, pixels)
    }
}

impl Drop for Font {
    fn drop(&mut self) {
        unsafe { sys::mge_font_destroy(self.raw) }
    }
}

fn measure(font: *const sys::mge_font, text: &str, pixels: f32) -> (f32, f32) {
    let t = cstring(text);
    let (mut width, mut height) = (0.0, 0.0);
    unsafe { sys::mge_font_measure(font, t.as_ptr(), pixels, &mut width, &mut height) };
    (width, height)
}

/// The same for the built-in font, which is even with multiples of 8.
pub fn measure_builtin(text: &str, pixels: f32) -> (f32, f32) {
    measure(std::ptr::null(), text, pixels)
}

/// Behind the letters, in pixels: an outline, and a shadow or, without offset, a glow. Fonts of `mge font` have round
/// outlines and soft shadows.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct TextEffects {
    /// Width; 0: none
    pub outline: f32,
    pub outline_color: [f32; 4],
    /// Where it falls
    pub shadow: [f32; 2],
    pub shadow_softness: f32,
    pub shadow_color: [f32; 4],
}

impl Default for TextEffects {
    fn default() -> Self {
        let mut raw: sys::mge_text_effects = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_text_effects_default(&mut raw) };
        TextEffects {
            outline: raw.outline,
            outline_color: raw.outline_color,
            shadow: raw.shadow,
            shadow_softness: raw.shadow_softness,
            shadow_color: raw.shadow_color,
        }
    }
}

impl TextEffects {
    fn raw(&self) -> sys::mge_text_effects {
        sys::mge_text_effects {
            struct_size: std::mem::size_of::<sys::mge_text_effects>(),
            outline: self.outline,
            outline_color: self.outline_color,
            shadow: self.shadow,
            shadow_softness: self.shadow_softness,
            shadow_color: self.shadow_color,
        }
    }
}

/// [`App::text`] with a font (`None`: the built-in one) of `pixels`.
pub fn draw_text(
    app: &mut App,
    font: Option<&Font>,
    at: [f32; 2],
    text: &str,
    pixels: f32,
    color: [f32; 4],
    effects: &TextEffects,
) {
    let t = cstring(text);
    let raw = effects.raw();
    let font = font.map_or(std::ptr::null(), |f| f.raw as *const _);
    unsafe {
        sys::mge_ui_text_font(
            app.raw,
            font,
            at[0],
            at[1],
            t.as_ptr(),
            pixels,
            color.as_ptr(),
            &raw,
        )
    }
}

/// The font of all widgets and subtitles; `None`: the built-in one. Not inside of the UI. Dropping the font brings
/// the built-in one back.
pub fn set_ui_font(app: &mut App, font: Option<&Font>, pixels: f32) -> Result<()> {
    let raw = font.map_or(std::ptr::null_mut(), |f| f.raw);
    check(unsafe { sys::mge_ui_set_font(app.raw, raw, pixels) })
}

/// Of all its texts, times the scale.
pub fn set_ui_text_effects(app: &mut App, effects: &TextEffects) -> Result<()> {
    check(unsafe { sys::mge_ui_set_text_effects(app.raw, &effects.raw()) })
}

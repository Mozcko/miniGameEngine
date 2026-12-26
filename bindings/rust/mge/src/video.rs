//! Video files on textures, with sound (#532).

use crate::{cstring, last_error, sys, App, Result, Texture};
use std::mem::ManuallyDrop;

/// How a video is opened.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct VideoOptions {
    pub volume: f32,
    pub looping: bool,
    /// Stays at the first picture until [`Video::play`]
    pub paused: bool,
    pub silent: bool,
    /// Decoded in advance, for scenes that are slow to decode
    pub frames_ahead: i32,
}

impl Default for VideoOptions {
    fn default() -> Self {
        let mut raw: sys::mge_video_params = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_video_params_default(&mut raw) };
        VideoOptions {
            volume: raw.volume,
            looping: raw.loop_,
            paused: raw.paused,
            silent: raw.silent,
            frames_ahead: raw.frames_ahead,
        }
    }
}

/// What is in the file.
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct VideoInfo {
    pub width: i32,
    pub height: i32,
    /// How wide its pixels are for their height; 1 in almost every file
    pub pixel_aspect: f32,
    pub frame_rate: f64,
    pub seconds: f64,
    pub has_audio: bool,
}

/// A video whose pictures follow its sound; released on drop. MPEG-1 with MP2 sound:
/// `ffmpeg -i in.mp4 -c:v mpeg1video -q:v 4 -c:a mp2 -b:a 128k -f mpeg out.mpg`.
#[derive(Debug)]
pub struct Video {
    raw: *mut sys::mge_video,
    texture: Option<ManuallyDrop<Texture>>, // Of the video
}

impl Video {
    /// Relative to the asset root, also in packs.
    pub fn open(app: &mut App, path: &str, options: &VideoOptions) -> Result<Video> {
        let p = cstring(path);
        let params = sys::mge_video_params {
            struct_size: std::mem::size_of::<sys::mge_video_params>(),
            volume: options.volume,
            loop_: options.looping,
            paused: options.paused,
            silent: options.silent,
            frames_ahead: options.frames_ahead,
        };
        let raw = unsafe { sys::mge_video_open(app.raw, p.as_ptr(), &params) };
        if raw.is_null() {
            return Err(last_error(sys::MGE_ERROR_NOT_FOUND));
        }
        Ok(Video { raw, texture: None })
    }
    /// Each frame, in [`Game::update`](crate::Game::update), with the time since the last one. `true`: there is a new
    /// picture.
    pub fn update(&mut self, dt: f32) -> bool {
        let new = unsafe { sys::mge_video_update(self.raw, dt) };
        let raw = unsafe { sys::mge_video_texture(self.raw) };
        self.texture = (!raw.is_null()).then(|| ManuallyDrop::new(Texture { raw }));
        new
    }
    /// The picture of the last [`Video::update`]. `None` until the first one is decoded, a few milliseconds after
    /// opening it, and in headless apps.
    pub fn texture(&self) -> Option<&Texture> {
        self.texture.as_deref()
    }
    /// The same as RGBA8, the first row at the top; empty without one.
    pub fn pixels(&self) -> &[u8] {
        let pixels = unsafe { sys::mge_video_pixels(self.raw) };
        if pixels.is_null() {
            return &[];
        }
        let info = self.info();
        unsafe {
            std::slice::from_raw_parts(pixels, info.width as usize * info.height as usize * 4)
        }
    }
    /// From the start if it had ended.
    pub fn play(&mut self) {
        unsafe { sys::mge_video_play(self.raw) }
    }
    pub fn pause(&mut self) {
        unsafe { sys::mge_video_pause(self.raw) }
    }
    pub fn seek(&mut self, seconds: f64) {
        unsafe { sys::mge_video_seek(self.raw, seconds) }
    }
    pub fn set_looping(&mut self, looping: bool) {
        unsafe { sys::mge_video_set_loop(self.raw, looping) }
    }
    pub fn set_volume(&mut self, volume: f32) {
        unsafe { sys::mge_video_set_volume(self.raw, volume) }
    }
    pub fn playing(&self) -> bool {
        unsafe { sys::mge_video_is_playing(self.raw) }
    }
    pub fn ended(&self) -> bool {
        unsafe { sys::mge_video_ended(self.raw) }
    }
    /// Seconds, for [`SubtitleTrack`](crate::accessibility::SubtitleTrack).
    pub fn time(&self) -> f64 {
        unsafe { sys::mge_video_time(self.raw) }
    }
    /// All zero after the app has ended.
    pub fn info(&self) -> VideoInfo {
        let mut raw: sys::mge_video_info = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_video_get_info(self.raw, &mut raw) };
        VideoInfo {
            width: raw.width,
            height: raw.height,
            pixel_aspect: raw.pixel_aspect,
            frame_rate: raw.frame_rate,
            seconds: raw.seconds,
            has_audio: raw.has_audio,
        }
    }
}

impl Drop for Video {
    fn drop(&mut self) {
        unsafe { sys::mge_video_destroy(self.raw) }
    }
}

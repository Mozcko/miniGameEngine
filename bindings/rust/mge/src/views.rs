//! Views (#528): split screen, minimaps and mirrors. What [`Game::render`](crate::Game::render) draws is drawn once
//! for every view added in it. Without any for the window, the camera of [`App::set_camera`] fills the window as
//! always, so a minimap only needs the view of its texture.

use crate::{check, sys, App, Entity, Result, Texture};

/// A camera of the frame, for [`App::add_view`].
#[derive(Clone, Copy)]
pub struct View<'a> {
    /// From [`Texture::render`]; None = the window
    pub target: Option<&'a Texture>,
    /// Its part: x, y, width, height, as fractions from the top left
    pub rect: [f32; 4],
    /// As in [`App::set_camera`]
    pub view: [f32; 16],
    pub proj: [f32; 16],
    /// Shows the draws that have one of these bits ([`App::set_draw_layers`])
    pub layers: u32,
    /// The image with left and right swapped: [`set_mirror`](Self::set_mirror) sets it
    pub mirrored: bool,
    pub sky: bool,
    /// If [`App::set_shadows`] turned them on
    pub shadows: bool,
}

impl Default for View<'_> {
    fn default() -> Self {
        // SAFETY: plain data, filled in by the call
        let mut raw: sys::mge_view = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_view_default(&mut raw) };
        let mut view = Self {
            target: None,
            rect: [0.0; 4],
            view: [0.0; 16],
            proj: [0.0; 16],
            layers: 0,
            mirrored: false,
            sky: true,
            shadows: true,
        };
        view.read(&raw);
        view
    }
}

impl<'a> View<'a> {
    /// All of a texture.
    pub fn into_texture(target: &'a Texture) -> Self {
        Self {
            target: Some(target),
            ..Default::default()
        }
    }
    /// The part of the window of player `index` (from 0) of `count`: columns or, with `rows`, one above the other;
    /// from three on a grid.
    pub fn split(count: i32, index: i32, rows: bool) -> Self {
        let mut view = Self::default();
        let mut raw = view.to_raw();
        unsafe { sys::mge_view_set_split(&mut raw, count, index, rows) };
        view.read(&raw);
        view
    }
    /// In pixels, for the aspect of the projection.
    pub fn size(&self, app: &App) -> (i32, i32) {
        let (mut width, mut height) = (0, 0);
        unsafe { sys::mge_view_size(app.raw, &self.to_raw(), &mut width, &mut height) };
        (width, height)
    }
    /// The camera component of an entity, with the aspect of the view: set target and rect before.
    pub fn set_entity(&mut self, app: &mut App, camera: Entity) -> Result<()> {
        let mut raw = self.to_raw();
        check(unsafe { sys::mge_view_set_entity(app.raw, &mut raw, camera.0) })?;
        self.read(&raw);
        Ok(())
    }
    /// What the eye sees in a flat mirror, given by its center and by half its width and half its height as vectors
    /// (right × up points to the front). Draw the texture on a flat box of that size: the faces of
    /// [`Mesh::cube`](crate::Mesh::cube) show a texture upright. False, and nothing changed, if the eye is behind it.
    pub fn set_mirror(
        &mut self,
        eye: [f32; 3],
        center: [f32; 3],
        right: [f32; 3],
        up: [f32; 3],
        far: f32,
    ) -> bool {
        let mut raw = self.to_raw();
        let ok = unsafe {
            sys::mge_view_set_mirror(
                &mut raw,
                eye.as_ptr(),
                center.as_ptr(),
                right.as_ptr(),
                up.as_ptr(),
                far,
            )
        };
        self.read(&raw);
        ok
    }

    fn to_raw(self) -> sys::mge_view {
        sys::mge_view {
            struct_size: std::mem::size_of::<sys::mge_view>(),
            target: self.target.map_or(std::ptr::null_mut(), |t| t.raw),
            rect: self.rect,
            view: self.view,
            proj: self.proj,
            layers: self.layers,
            mirrored: self.mirrored,
            sky: self.sky,
            shadows: self.shadows,
        }
    }
    fn read(&mut self, raw: &sys::mge_view) {
        self.rect = raw.rect;
        self.view = raw.view;
        self.proj = raw.proj;
        self.layers = raw.layers;
        self.mirrored = raw.mirrored;
        self.sky = raw.sky;
        self.shadows = raw.shadows;
    }
}

impl App {
    /// In [`Game::render`](crate::Game::render), for this frame. Views with a target are drawn first, in their order.
    pub fn add_view(&mut self, view: &View) -> Result<()> {
        check(unsafe { sys::mge_renderer_add_view(self.raw, &view.to_raw()) })
    }
    /// Bits of the 3D draws after it in this frame, for [`View::layers`] (1 without it, like models and particles,
    /// which are always in 1).
    pub fn set_draw_layers(&mut self, layers: u32) {
        unsafe { sys::mge_renderer_set_draw_layers(self.raw, layers) }
    }
}

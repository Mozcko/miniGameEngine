//! Strategy toolkit (#517): fog of war, choosing units on the screen, orders for groups. On the ground plane, x and
//! z, over a grid of cells. None of it needs a window.

use crate::{check, cstring, last_error, sys, App, Entity, Error, Result};
use std::ffi::CStr;

/// Which cell a place is in: cell (x, y) covers `origin` + [x, x + 1) by [y, y + 1), times `cell_size`.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct GridMapping {
    /// x and z
    pub origin: [f32; 2],
    pub cell_size: f32,
}

impl Default for GridMapping {
    fn default() -> Self {
        Self {
            origin: [0.0; 2],
            cell_size: 1.0,
        }
    }
}

impl GridMapping {
    fn to_raw(self) -> sys::mge_grid_mapping {
        sys::mge_grid_mapping {
            origin_x: self.origin[0],
            origin_z: self.origin[1],
            cell_size: self.cell_size,
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum FogState {
    Hidden,
    /// Seen before, not now
    Explored,
    Visible,
}

/// Something that sees the cells around it.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct FogViewer {
    /// In cells
    pub radius: f32,
    /// 0 to 7
    pub team: i32,
    /// Sees over what is up to this much higher than its ground. Infinite: over everything
    pub eye_height: f32,
}

impl Default for FogViewer {
    fn default() -> Self {
        Self {
            radius: 8.0,
            team: 0,
            eye_height: 0.0,
        }
    }
}

impl FogViewer {
    fn to_raw(self) -> sys::mge_fog_viewer {
        sys::mge_fog_viewer {
            radius: self.radius,
            team: self.team,
            eye_height: self.eye_height,
        }
    }
}

/// Entities (with a transform) that see. None = no longer.
pub fn set_fog_viewer(app: &mut App, entity: Entity, viewer: Option<FogViewer>) -> Result<()> {
    let raw = viewer.map(FogViewer::to_raw);
    let ptr = raw.as_ref().map_or(std::ptr::null(), |r| r as *const _);
    check(unsafe { sys::mge_fog_viewer_set(app.raw, entity.0, ptr) })
}

/// What each team sees of a map, and what it has seen.
pub struct FogOfWar {
    raw: *mut sys::mge_fog,
    size: usize,
}

impl FogOfWar {
    /// All hidden and flat.
    pub fn new(width: i32, height: i32) -> Result<Self> {
        let raw = unsafe { sys::mge_fog_create(width, height) };
        if raw.is_null() {
            return Err(last_error(sys::MGE_ERROR_INVALID_ARGUMENT));
        }
        Ok(Self {
            raw,
            size: width as usize * height as usize,
        })
    }
    /// A cell that is higher than a viewer's eyes can be seen, but not what is behind it. Infinite: nobody sees over
    /// it.
    pub fn set_height(&mut self, cell: (i32, i32), height: f32) {
        unsafe { sys::mge_fog_set_height(self.raw, cell.0, cell.1, height) }
    }
    /// What `team` sees also counts for `for_team`, but not the other way round.
    pub fn share_sight(&mut self, team: i32, for_team: i32, on: bool) {
        unsafe { sys::mge_fog_share_sight(self.raw, team, for_team, on) }
    }
    pub fn state(&self, cell: (i32, i32), team: i32) -> FogState {
        match unsafe { sys::mge_fog_get_state(self.raw, cell.0, cell.1, team) } as u32 {
            0 => FogState::Hidden,
            1 => FogState::Explored,
            _ => FogState::Visible,
        }
    }
    /// A viewer of the game's own, by a number that it chooses; call it again whenever it moves. False if there is no
    /// such team.
    pub fn look(&mut self, viewer: u32, cell: (i32, i32), how: FogViewer) -> bool {
        unsafe { sys::mge_fog_look(self.raw, viewer, cell.0, cell.1, &how.to_raw()) }
    }
    pub fn forget(&mut self, viewer: u32) {
        unsafe { sys::mge_fog_forget(self.raw, viewer) }
    }
    /// In `fixed_update`: looks where all the entities with a viewer are now.
    pub fn update(&mut self, app: &mut App, mapping: GridMapping) {
        unsafe { sys::mge_fog_update(self.raw, app.raw, &mapping.to_raw()) }
    }
    /// As if it had been seen.
    pub fn explore(&mut self, cell: (i32, i32), team: i32) {
        unsafe { sys::mge_fog_explore(self.raw, cell.0, cell.1, team) }
    }
    pub fn explore_all(&mut self, team: i32) {
        unsafe { sys::mge_fog_explore_all(self.raw, team) }
    }
    /// What was explored, as JSON.
    pub fn save(&mut self) -> String {
        // SAFETY: a string that is good until the next call
        unsafe { CStr::from_ptr(sys::mge_fog_save(self.raw)) }
            .to_string_lossy()
            .into_owned()
    }
    /// False, and nothing changes, if it isn't what [`FogOfWar::save`] returned, or of another size.
    pub fn load(&mut self, saved: &str) -> bool {
        let saved = cstring(saved);
        unsafe { sys::mge_fog_load(self.raw, saved.as_ptr()) }
    }
    /// The fog of a team as a picture to draw over the map, with an alpha that fades. Returns whether it changed.
    pub fn update_picture(&mut self, team: i32, dt: f32) -> bool {
        unsafe { sys::mge_fog_update_picture(self.raw, team, dt) }
    }
    /// width * height RGBA pixels, first the row y = 0. Empty before the first [`FogOfWar::update_picture`].
    pub fn pixels(&self, team: i32) -> &[u8] {
        let pixels = unsafe { sys::mge_fog_pixels(self.raw, team) };
        if pixels.is_null() {
            return &[];
        }
        // SAFETY: the picture has 4 bytes for each cell, and only changes with &mut self
        unsafe { std::slice::from_raw_parts(pixels, self.size * 4) }
    }
}

impl Drop for FogOfWar {
    fn drop(&mut self) {
        unsafe { sys::mge_fog_destroy(self.raw) }
    }
}

/// What the player can choose.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Selectable {
    /// Around the transform's position
    pub radius: f32,
    pub team: i32,
    /// Those that [`Selection::kind_at`] takes together
    pub kind: i32,
    /// A box takes only the ones with the highest: units before buildings
    pub priority: i32,
    /// Written by the selection; [`set_selectable`] ignores it
    pub selected: bool,
}

impl Default for Selectable {
    fn default() -> Self {
        Self {
            radius: 0.5,
            team: 0,
            kind: 0,
            priority: 0,
            selected: false,
        }
    }
}

/// None = no longer.
pub fn set_selectable(app: &mut App, entity: Entity, selectable: Option<Selectable>) -> Result<()> {
    let raw = selectable.map(|s| sys::mge_selectable {
        radius: s.radius,
        team: s.team,
        kind: s.kind,
        priority: s.priority,
        selected: s.selected,
    });
    let ptr = raw.as_ref().map_or(std::ptr::null(), |r| r as *const _);
    check(unsafe { sys::mge_selectable_set(app.raw, entity.0, ptr) })
}

pub fn selectable(app: &App, entity: Entity) -> Option<Selectable> {
    // SAFETY: plain data, filled in by the call
    let mut raw: sys::mge_selectable = unsafe { std::mem::zeroed() };
    unsafe { sys::mge_selectable_get(app.raw, entity.0, &mut raw) }.then_some(Selectable {
        radius: raw.radius,
        team: raw.team,
        kind: raw.kind,
        priority: raw.priority,
        selected: raw.selected,
    })
}

/// A camera and the size of what it is drawn to. Points are pixels, origin top left, y down.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct ScreenView {
    pub view_projection: [f32; 16],
    pub width: f32,
    pub height: f32,
}

impl ScreenView {
    /// The camera of [`App::set_camera`], and the window.
    pub fn of(app: &App) -> Self {
        // SAFETY: plain data, filled in by the call
        let mut raw: sys::mge_screen_view = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_screen_view_get(app.raw, &mut raw) };
        Self {
            view_projection: raw.view_projection,
            width: raw.width,
            height: raw.height,
        }
    }
    fn to_raw(self) -> sys::mge_screen_view {
        sys::mge_screen_view {
            view_projection: self.view_projection,
            width: self.width,
            height: self.height,
        }
    }
    /// Where a sphere is on the screen, and its radius there; None behind the camera.
    pub fn project(&self, position: [f32; 3], radius: f32) -> Option<([f32; 2], f32)> {
        let (mut point, mut size) = ([0.0; 2], 0.0);
        let ok = unsafe {
            sys::mge_screen_view_project(
                &self.to_raw(),
                position.as_ptr(),
                radius,
                point.as_mut_ptr(),
                &mut size,
            )
        };
        ok.then_some((point, size))
    }
    /// Where the line of sight through a point meets the height `y`, if it does.
    pub fn ground(&self, point: [f32; 2], y: f32) -> Option<[f32; 3]> {
        let mut there = [0.0; 3];
        let ok = unsafe {
            sys::mge_screen_view_ground(&self.to_raw(), point.as_ptr(), y, there.as_mut_ptr())
        };
        ok.then_some(there)
    }
    /// The selectable under a point, of any team, or at most `slop` pixels from it.
    pub fn entity_at(&self, app: &App, point: [f32; 2], slop: f32) -> Option<Entity> {
        let entity = Entity(unsafe {
            sys::mge_screen_view_entity_at(&self.to_raw(), app.raw, point.as_ptr(), slop)
        });
        (entity != Entity::NULL).then_some(entity)
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum SelectMode {
    #[default]
    Replace = 0,
    Add = 1,
    /// Those that are in it leave
    Toggle = 2,
}

/// What one player has chosen. The functions return how many that are. Entities that are gone leave by themselves.
pub struct Selection {
    raw: *mut sys::mge_selection,
}

impl Selection {
    /// Of one team; -1 = of any.
    pub fn new(team: i32) -> Self {
        Self {
            raw: unsafe { sys::mge_selection_create(team) },
        }
    }
    pub fn click(
        &mut self,
        app: &mut App,
        view: &ScreenView,
        point: [f32; 2],
        mode: SelectMode,
    ) -> i32 {
        unsafe {
            sys::mge_selection_click(self.raw, app.raw, &view.to_raw(), point.as_ptr(), mode as _)
        }
    }
    /// All that the box between two opposite corners touches.
    pub fn select_box(
        &mut self,
        app: &mut App,
        view: &ScreenView,
        from: [f32; 2],
        to: [f32; 2],
        mode: SelectMode,
    ) -> i32 {
        unsafe {
            sys::mge_selection_box(
                self.raw,
                app.raw,
                &view.to_raw(),
                from.as_ptr(),
                to.as_ptr(),
                mode as _,
            )
        }
    }
    /// All on the screen of the same kind as the one there (a double click).
    pub fn kind_at(
        &mut self,
        app: &mut App,
        view: &ScreenView,
        point: [f32; 2],
        mode: SelectMode,
    ) -> i32 {
        unsafe {
            sys::mge_selection_kind_at(self.raw, app.raw, &view.to_raw(), point.as_ptr(), mode as _)
        }
    }
    /// `&[]` clears it.
    pub fn select(&mut self, app: &mut App, entities: &[Entity], mode: SelectMode) -> i32 {
        let ids: Vec<u64> = entities.iter().map(|e| e.0).collect();
        unsafe {
            sys::mge_selection_set(self.raw, app.raw, ids.as_ptr(), ids.len() as _, mode as _)
        }
    }
    pub fn entities(&mut self, app: &mut App) -> Vec<Entity> {
        let count =
            unsafe { sys::mge_selection_entities(self.raw, app.raw, std::ptr::null_mut(), 0) };
        let mut ids = vec![0u64; count as usize];
        unsafe { sys::mge_selection_entities(self.raw, app.raw, ids.as_mut_ptr(), ids.len() as _) };
        ids.into_iter().map(Entity).collect()
    }
    /// Keeps what is chosen as a group, 0 to 9.
    pub fn store(&mut self, app: &mut App, group: i32) {
        unsafe { sys::mge_selection_store(self.raw, app.raw, group) }
    }
    /// Chooses it again; 0, and nothing changes, if nobody is left.
    pub fn recall(&mut self, app: &mut App, group: i32, mode: SelectMode) -> i32 {
        unsafe { sys::mge_selection_recall(self.raw, app.raw, group, mode as _) }
    }
}

impl Drop for Selection {
    fn drop(&mut self) {
        unsafe { sys::mge_selection_destroy(self.raw) }
    }
}

/// How a unit moves; `Default` = the engine's defaults.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct NavAgent {
    pub max_speed: f32,
    pub max_accel: f32,
    /// They keep twice this between them
    pub radius: f32,
    /// How hard they push each other away
    pub separation: f32,
    /// x, z. Written by the group orders; [`set_nav_agent`] ignores it
    pub velocity: [f32; 2],
}

impl NavAgent {
    fn from_raw(r: &sys::mge_nav_agent) -> Self {
        Self {
            max_speed: r.max_speed,
            max_accel: r.max_accel,
            radius: r.radius,
            separation: r.separation,
            velocity: r.velocity,
        }
    }
}

impl Default for NavAgent {
    fn default() -> Self {
        // SAFETY: plain data, filled in by the call
        let mut raw: sys::mge_nav_agent = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_nav_agent_default(&mut raw) };
        Self::from_raw(&raw)
    }
}

/// None = no longer.
pub fn set_nav_agent(app: &mut App, entity: Entity, agent: Option<NavAgent>) -> Result<()> {
    let raw = agent.map(|a| sys::mge_nav_agent {
        max_speed: a.max_speed,
        max_accel: a.max_accel,
        radius: a.radius,
        separation: a.separation,
        velocity: a.velocity,
    });
    let ptr = raw.as_ref().map_or(std::ptr::null(), |r| r as *const _);
    check(unsafe { sys::mge_nav_agent_set(app.raw, entity.0, ptr) })
}

pub fn nav_agent(app: &App, entity: Entity) -> Option<NavAgent> {
    // SAFETY: plain data, filled in by the call
    let mut raw: sys::mge_nav_agent = unsafe { std::mem::zeroed() };
    unsafe { sys::mge_nav_agent_get(app.raw, entity.0, &mut raw) }.then(|| NavAgent::from_raw(&raw))
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum Formation {
    #[default]
    Box = 0,
    /// About four times as wide as deep
    Line = 1,
    /// About four times as deep as wide
    Column = 2,
    Wedge = 3,
    Circle = 4,
}

/// The places of `count` units around (0, 0), the front ones first: x (right), y (forward).
pub fn formation_offsets(formation: Formation, count: usize, spacing: f32) -> Vec<[f32; 2]> {
    let mut places = vec![[0.0; 2]; count];
    unsafe {
        sys::mge_formation_offsets(
            formation as _,
            count as _,
            spacing,
            places.as_mut_ptr().cast(),
        )
    };
    places
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct MoveOptions {
    pub formation: Formation,
    /// Between units; 0 = 2.5 times the largest radius
    pub spacing: f32,
    /// x and z; None = the way they are going
    pub facing: Option<[f32; 2]>,
    /// After what they are doing, instead of now
    pub queue: bool,
    /// All as fast as the slowest one
    pub keep_together: bool,
}

impl Default for MoveOptions {
    fn default() -> Self {
        // SAFETY: plain data, filled in by the call
        let mut raw: sys::mge_move_options = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_move_options_default(&mut raw) };
        Self {
            formation: Formation::default(),
            spacing: raw.spacing,
            facing: None,
            queue: raw.queue,
            keep_together: raw.keep_together,
        }
    }
}

/// Walks groups of units (entities with a transform and a [`NavAgent`]) around the obstacles of a grid, each one to its
/// own place in a formation.
pub struct GroupOrders {
    raw: *mut sys::mge_group_orders,
}

impl GroupOrders {
    /// `costs`: as for [`crate::grid_find_path`].
    pub fn new(width: i32, height: i32, costs: &[f32], mapping: GridMapping) -> Result<Self> {
        if width <= 0 || height <= 0 || costs.len() != width as usize * height as usize {
            return Err(Error {
                code: sys::MGE_ERROR_INVALID_ARGUMENT,
                message: "costs must hold width * height values".into(),
            });
        }
        let raw = unsafe {
            sys::mge_group_orders_create(width, height, costs.as_ptr(), &mapping.to_raw())
        };
        if raw.is_null() {
            return Err(last_error(sys::MGE_ERROR_INVALID_ARGUMENT));
        }
        Ok(Self { raw })
    }
    /// Something was built or torn down: units on their way go around it.
    pub fn set_cost(&mut self, cell: (i32, i32), cost: f32) {
        unsafe { sys::mge_group_orders_set_cost(self.raw, cell.0, cell.1, cost) }
    }
    /// Those that can't get there go as close as they can. Returns how many obey.
    pub fn move_to(
        &mut self,
        app: &mut App,
        units: &[Entity],
        target: [f32; 3],
        options: &MoveOptions,
    ) -> usize {
        let ids: Vec<u64> = units.iter().map(|e| e.0).collect();
        let raw = sys::mge_move_options {
            struct_size: std::mem::size_of::<sys::mge_move_options>(),
            formation: options.formation as _,
            spacing: options.spacing,
            facing: options.facing.unwrap_or_default(),
            queue: options.queue,
            keep_together: options.keep_together,
        };
        let obey = unsafe {
            sys::mge_group_orders_move(
                self.raw,
                app.raw,
                ids.as_ptr(),
                ids.len() as _,
                target.as_ptr(),
                &raw,
            )
        };
        obey.max(0) as usize
    }
    /// They stay where they are. Also for units that the game puts elsewhere.
    pub fn stop(&mut self, app: &mut App, units: &[Entity]) {
        let ids: Vec<u64> = units.iter().map(|e| e.0).collect();
        unsafe { sys::mge_group_orders_stop(self.raw, app.raw, ids.as_ptr(), ids.len() as _) }
    }
    /// Moves all the units. In `fixed_update`.
    pub fn step(&mut self, app: &mut App, dt: f32) {
        unsafe { sys::mge_group_orders_step(self.raw, app.raw, dt) }
    }
}

impl Drop for GroupOrders {
    fn drop(&mut self) {
        unsafe { sys::mge_group_orders_destroy(self.raw) }
    }
}

/// How many places a unit still has to go to (more than one with `queue`).
pub fn unit_moves(app: &App, entity: Entity) -> i32 {
    unsafe { sys::mge_unit_moves(app.raw, entity.0, std::ptr::null_mut()) }
}

/// The next of them: x and z.
pub fn unit_place(app: &App, entity: Entity) -> Option<[f32; 2]> {
    let mut place = [0.0; 2];
    let left = unsafe { sys::mge_unit_moves(app.raw, entity.0, place.as_mut_ptr()) };
    (left > 0).then_some(place)
}

/// Stands still for now, because it shoots or so, and goes on later. False if it never got an order.
pub fn hold_unit(app: &mut App, entity: Entity, hold: bool) -> bool {
    unsafe { sys::mge_unit_set_hold(app.raw, entity.0, hold) }
}

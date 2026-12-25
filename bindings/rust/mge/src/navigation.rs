//! Navigation on large maps and in the air (#518). Headless. Both keep what they found out about the map, so that
//! searches are quick, and look again only at what changed. (Small grids, navmeshes and flow fields:
//! [`crate::grid_find_path`], [`crate::NavMesh`], [`crate::FlowField`].)

use crate::{check_grid, last_error, sys, NavQueryOptions, NavRaycastHit, Result};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct GridHierarchyOptions {
    /// Cells along each side of a chunk, 8 to 64
    pub chunk_size: i32,
    pub allow_diagonal: bool,
    pub cut_corners: bool,
}

impl Default for GridHierarchyOptions {
    fn default() -> Self {
        // SAFETY: plain data, filled in by the call
        let mut raw: sys::mge_grid_hierarchy_options = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_grid_hierarchy_options_default(&mut raw) };
        Self {
            chunk_size: raw.chunk_size,
            allow_diagonal: raw.allow_diagonal,
            cut_corners: raw.cut_corners,
        }
    }
}

/// A large grid that many paths are searched on: 1024 × 1024 cells in a fraction of the time of
/// [`crate::grid_find_path`]. The paths are at most a few percent longer.
pub struct GridHierarchy {
    raw: *mut sys::mge_grid_hierarchy,
}

// SAFETY: plain memory without ties to a thread; only `&mut self` changes it
unsafe impl Send for GridHierarchy {}
unsafe impl Sync for GridHierarchy {}

impl GridHierarchy {
    /// `costs`: as for [`crate::grid_find_path`], but the free cells should cost 1 or more.
    pub fn new(
        width: i32,
        height: i32,
        costs: &[f32],
        options: &GridHierarchyOptions,
    ) -> Result<Self> {
        check_grid(width, height, costs)?;
        let raw_options = sys::mge_grid_hierarchy_options {
            struct_size: std::mem::size_of::<sys::mge_grid_hierarchy_options>(),
            chunk_size: options.chunk_size,
            allow_diagonal: options.allow_diagonal,
            cut_corners: options.cut_corners,
        };
        let raw =
            unsafe { sys::mge_grid_hierarchy_create(width, height, costs.as_ptr(), &raw_options) };
        if raw.is_null() {
            return Err(last_error(sys::MGE_ERROR_INVALID_ARGUMENT));
        }
        Ok(Self { raw })
    }
    /// Something was built or torn down. Takes effect with the next [`update`](Self::update).
    pub fn set_cost(&mut self, cell: (i32, i32), cost: f32) {
        unsafe { sys::mge_grid_hierarchy_set_cost(self.raw, cell.0, cell.1, cost) }
    }
    /// Looks again at the chunks around the changes.
    pub fn update(&mut self) {
        unsafe { sys::mge_grid_hierarchy_update(self.raw) }
    }
    /// The cells from start to goal, both included (empty when there is no way).
    pub fn find_path(&self, start: (i32, i32), goal: (i32, i32)) -> Vec<(i32, i32)> {
        let mut capacity = 512usize;
        loop {
            let mut cells = vec![0i32; capacity * 2];
            let count = unsafe {
                sys::mge_grid_hierarchy_find_path(
                    self.raw,
                    start.0,
                    start.1,
                    goal.0,
                    goal.1,
                    cells.as_mut_ptr(),
                    capacity,
                )
            };
            let count = count.max(0) as usize;
            if count <= capacity {
                return cells[..count * 2].chunks(2).map(|c| (c[0], c[1])).collect();
            }
            capacity = count;
        }
    }
    /// Whether there is a way between two cells. Costs next to nothing.
    pub fn connected(&self, a: (i32, i32), b: (i32, i32)) -> bool {
        unsafe { sys::mge_grid_hierarchy_connected(self.raw, a.0, a.1, b.0, b.1) }
    }
}

impl Drop for GridHierarchy {
    fn drop(&mut self) {
        unsafe { sys::mge_grid_hierarchy_destroy(self.raw) }
    }
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct NavVolumeSettings {
    /// The corner of the first cell
    pub origin: [f32; 3],
    pub cell_size: f32,
    /// Agents keep at least this far away from everything solid
    pub agent_radius: f32,
}

impl Default for NavVolumeSettings {
    fn default() -> Self {
        // SAFETY: plain data, filled in by the call
        let mut raw: sys::mge_nav_volume_settings = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_nav_volume_settings_default(&mut raw) };
        Self {
            origin: raw.origin,
            cell_size: raw.cell_size,
            agent_radius: raw.agent_radius,
        }
    }
}

impl NavVolumeSettings {
    fn to_raw(self) -> sys::mge_nav_volume_settings {
        sys::mge_nav_volume_settings {
            struct_size: std::mem::size_of::<sys::mge_nav_volume_settings>(),
            origin: self.origin,
            cell_size: self.cell_size,
            agent_radius: self.agent_radius,
        }
    }
}

/// The free space of a box of cells, for what flies or swims. Outside of the box all is solid.
pub struct NavVolume {
    raw: *mut sys::mge_nav_volume,
}

// SAFETY: plain memory without ties to a thread; only `&mut self` changes it
unsafe impl Send for NavVolume {}
unsafe impl Sync for NavVolume {}

impl NavVolume {
    /// 1 to 1024 cells along each side; `is_solid` is asked once for each.
    pub fn new(
        size: [i32; 3],
        mut is_solid: impl FnMut([i32; 3]) -> bool,
        settings: &NavVolumeSettings,
    ) -> Result<Self> {
        let mut solid = Vec::new();
        if size.iter().all(|side| (1..=1024).contains(side)) {
            solid.reserve(size.iter().map(|&side| side as usize).product());
            for z in 0..size[2] {
                for y in 0..size[1] {
                    solid.extend((0..size[0]).map(|x| u8::from(is_solid([x, y, z]))));
                }
            }
        }
        // SAFETY: a value for each cell; other sizes are refused before anything is read
        Self::from_raw(unsafe {
            sys::mge_nav_volume_create(
                size[0],
                size[1],
                size[2],
                solid.as_ptr(),
                &settings.to_raw(),
            )
        })
    }
    /// The cells that the triangles touch are solid.
    pub fn from_triangles(
        size: [i32; 3],
        positions: &[[f32; 3]],
        indices: &[u32],
        settings: &NavVolumeSettings,
    ) -> Result<Self> {
        Self::from_raw(unsafe {
            sys::mge_nav_volume_create_from_triangles(
                size[0],
                size[1],
                size[2],
                positions.as_ptr().cast(),
                positions.len(),
                indices.as_ptr(),
                indices.len(),
                &settings.to_raw(),
            )
        })
    }
    fn from_raw(raw: *mut sys::mge_nav_volume) -> Result<Self> {
        if raw.is_null() {
            return Err(last_error(sys::MGE_ERROR_INVALID_ARGUMENT));
        }
        Ok(Self { raw })
    }
    /// Takes effect with the next [`update`](Self::update).
    pub fn set_solid(&mut self, cell: [i32; 3], solid: bool) {
        unsafe { sys::mge_nav_volume_set_solid(self.raw, cell[0], cell[1], cell[2], solid) }
    }
    /// Looks again at the parts around the changes.
    pub fn update(&mut self) {
        unsafe { sys::mge_nav_volume_update(self.raw) }
    }
    /// Whether an agent can be there.
    pub fn is_free(&self, point: [f32; 3]) -> bool {
        unsafe { sys::mge_nav_volume_is_free(self.raw, point.as_ptr()) }
    }
    /// The points from start to end (empty when there is no way).
    pub fn find_path(
        &self,
        start: [f32; 3],
        end: [f32; 3],
        options: &NavQueryOptions,
    ) -> Vec<[f32; 3]> {
        let raw_options = options.to_raw();
        let mut capacity = 64usize;
        loop {
            let mut points = vec![[0.0f32; 3]; capacity];
            let count = unsafe {
                sys::mge_nav_volume_find_path(
                    self.raw,
                    start.as_ptr(),
                    end.as_ptr(),
                    &raw_options,
                    points.as_mut_ptr().cast(),
                    capacity,
                )
            };
            let count = count.max(0) as usize;
            if count <= capacity {
                points.truncate(count);
                return points;
            }
            capacity = count;
        }
    }
    /// A straight flight: where something is in the way, or None when nothing is.
    pub fn raycast(&self, start: [f32; 3], end: [f32; 3]) -> Option<NavRaycastHit> {
        let mut fraction = 0.0;
        let mut position = [0.0f32; 3];
        let blocked = unsafe {
            sys::mge_nav_volume_raycast(
                self.raw,
                start.as_ptr(),
                end.as_ptr(),
                &mut fraction,
                position.as_mut_ptr(),
            )
        };
        blocked.then_some(NavRaycastHit { fraction, position })
    }
}

impl Drop for NavVolume {
    fn drop(&mut self) {
        unsafe { sys::mge_nav_volume_destroy(self.raw) }
    }
}

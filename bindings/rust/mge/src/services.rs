//! What a store gives a game (#538): achievements, statistics, leaderboards, files in the cloud, presence and overlay.
//! Behind them is Steam, if the engine was built with its SDK and it is running, or a folder of this machine. They don't
//! need an [`App`](crate::App); main thread only.

use crate::{check, cstring, last_error, sys, Result};
use std::ffi::{c_char, CStr};

fn owned(raw: *const c_char) -> String {
    if raw.is_null() {
        return String::new();
    }
    // SAFETY: a valid NUL-terminated string of the services
    unsafe { CStr::from_ptr(raw) }
        .to_string_lossy()
        .into_owned()
}

#[derive(Debug, Clone, PartialEq, Default)]
pub struct Achievement {
    /// As in the store
    pub id: String,
    pub title: String,
    pub description: String,
    /// It unlocks by itself when this statistic reaches the goal; empty: only when asked to
    pub stat: String,
    pub goal: f64,
}

#[derive(Debug, Clone, PartialEq)]
pub struct ServicesConfig {
    /// For the local ones, usually in [`user_data_path`](crate::crash::user_data_path); empty: nothing is kept
    pub directory: String,
    /// Those of the game; none: every id is taken as good
    pub achievements: Vec<Achievement>,
    /// For the local ones
    pub player_name: String,
    pub language: String,
    /// 0: Steam isn't tried
    pub steam_app_id: u32,
}

impl Default for ServicesConfig {
    fn default() -> Self {
        let mut raw: sys::mge_services_params = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_services_params_default(&mut raw) };
        ServicesConfig {
            directory: String::new(),
            achievements: Vec::new(),
            player_name: owned(raw.player_name),
            language: owned(raw.language),
            steam_app_id: raw.steam_app_id,
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum ScoreOrder {
    #[default]
    HigherIsBetter,
    LowerIsBetter,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum ScoreView {
    #[default]
    Top,
    AroundPlayer,
    Friends,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum OverlayPage {
    Friends,
    Achievements,
    Community,
    Settings,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ScoreEntry {
    /// From 1
    pub rank: i32,
    pub score: i32,
    pub player: String,
    pub is_self: bool,
}

/// `ok`: false if the request failed: no connection, no such board... `request`: what [`Services::submit_score`] or
/// [`Services::request_scores`] returned.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum ServiceEvent {
    AchievementUnlocked(String),
    /// `rank`: that of the player now; 0 = unknown
    ScoreSubmitted {
        request: u32,
        board: String,
        ok: bool,
        rank: i32,
    },
    ScoresReceived {
        request: u32,
        board: String,
        ok: bool,
        scores: Vec<ScoreEntry>,
    },
    /// A good moment for a pause
    OverlayShown,
    OverlayHidden,
}

/// Saves what is missing on drop.
#[derive(Debug)]
pub struct Services {
    raw: *mut sys::mge_services,
}

impl Services {
    pub fn new(config: &ServicesConfig) -> Result<Services> {
        let texts: Vec<_> = config
            .achievements
            .iter()
            .map(|a| [&a.id, &a.title, &a.description, &a.stat].map(|t| cstring(t)))
            .collect();
        let achievements: Vec<_> = texts
            .iter()
            .zip(&config.achievements)
            .map(|(t, a)| sys::mge_achievement {
                id: t[0].as_ptr(),
                title: t[1].as_ptr(),
                description: t[2].as_ptr(),
                stat: t[3].as_ptr(),
                goal: a.goal,
            })
            .collect();
        let directory = cstring(&config.directory);
        let player_name = cstring(&config.player_name);
        let language = cstring(&config.language);
        let params = sys::mge_services_params {
            struct_size: std::mem::size_of::<sys::mge_services_params>(),
            directory: directory.as_ptr(),
            achievements: achievements.as_ptr(),
            achievement_count: achievements.len() as i32,
            player_name: player_name.as_ptr(),
            language: language.as_ptr(),
            steam_app_id: config.steam_app_id,
        };
        let raw = unsafe { sys::mge_services_create(&params) };
        if raw.is_null() {
            return Err(last_error(sys::MGE_ERROR_INVALID_ARGUMENT));
        }
        Ok(Services { raw })
    }
    /// `"local"` or `"steam"`.
    pub fn backend(&self) -> String {
        owned(unsafe { sys::mge_services_backend(self.raw) })
    }
    /// It shows its own messages, such as those of achievements; otherwise that is for the game.
    pub fn has_overlay(&self) -> bool {
        unsafe { sys::mge_services_has_overlay(self.raw) }
    }
    /// Each frame: what has happened since the last one. Also saves what has changed.
    pub fn update(&mut self, dt: f32) -> Vec<ServiceEvent> {
        unsafe { sys::mge_services_update(self.raw, dt) };
        (0..unsafe { sys::mge_services_event_count(self.raw) })
            .filter_map(|i| self.event(i))
            .collect()
    }
    fn event(&self, index: i32) -> Option<ServiceEvent> {
        let mut raw: sys::mge_service_event = unsafe { std::mem::zeroed() };
        if !unsafe { sys::mge_services_get_event(self.raw, index, &mut raw) } {
            return None;
        }
        let name = owned(raw.name);
        let (request, ok, rank) = (raw.request, raw.ok, raw.rank);
        Some(match raw.kind {
            sys::MGE_SERVICE_ACHIEVEMENT_UNLOCKED => ServiceEvent::AchievementUnlocked(name),
            sys::MGE_SERVICE_SCORE_SUBMITTED => ServiceEvent::ScoreSubmitted {
                request,
                board: name,
                ok,
                rank,
            },
            sys::MGE_SERVICE_SCORES_RECEIVED => ServiceEvent::ScoresReceived {
                request,
                board: name,
                ok,
                scores: (0..raw.score_count)
                    .filter_map(|i| self.score(index, i))
                    .collect(),
            },
            sys::MGE_SERVICE_OVERLAY_SHOWN => ServiceEvent::OverlayShown,
            sys::MGE_SERVICE_OVERLAY_HIDDEN => ServiceEvent::OverlayHidden,
            _ => return None,
        })
    }
    fn score(&self, event: i32, index: i32) -> Option<ScoreEntry> {
        let mut raw: sys::mge_score_entry = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_services_get_score(self.raw, event, index, &mut raw) }.then(|| {
            ScoreEntry {
                rank: raw.rank,
                score: raw.score,
                player: owned(raw.player),
                is_self: raw.self_,
            }
        })
    }

    pub fn player_id(&self) -> String {
        owned(unsafe { sys::mge_services_player_id(self.raw) })
    }
    pub fn player_name(&self) -> String {
        owned(unsafe { sys::mge_services_player_name(self.raw) })
    }
    /// Only the local ones: who plays now.
    pub fn set_player_name(&mut self, name: &str) {
        let name = cstring(name);
        unsafe { sys::mge_services_set_player_name(self.raw, name.as_ptr()) }
    }
    /// `"en"`, `"es"`, `"pt-BR"`...
    pub fn language(&self) -> String {
        owned(unsafe { sys::mge_services_language(self.raw) })
    }

    pub fn unlock(&mut self, achievement: &str) -> Result<()> {
        let id = cstring(achievement);
        check(unsafe { sys::mge_services_unlock(self.raw, id.as_ptr()) })
    }
    pub fn unlocked(&self, achievement: &str) -> bool {
        let id = cstring(achievement);
        unsafe { sys::mge_services_unlocked(self.raw, id.as_ptr()) }
    }
    /// Locks the achievements again and puts the statistics at 0.
    pub fn reset_progress(&mut self) {
        unsafe { sys::mge_services_reset_progress(self.raw) }
    }
    /// 0 if it was never set.
    pub fn stat(&self, name: &str) -> f64 {
        let name = cstring(name);
        unsafe { sys::mge_services_stat(self.raw, name.as_ptr()) }
    }
    pub fn set_stat(&mut self, name: &str, value: f64) -> Result<()> {
        let name = cstring(name);
        check(unsafe { sys::mge_services_set_stat(self.raw, name.as_ptr(), value) })
    }
    pub fn add_to_stat(&mut self, name: &str, by: f64) -> Result<()> {
        let name = cstring(name);
        check(unsafe { sys::mge_services_add_to_stat(self.raw, name.as_ptr(), by) })
    }

    /// Each player has one entry, the best. The number of an event that comes later; 0 without a board.
    pub fn submit_score(&mut self, board: &str, score: i32, order: ScoreOrder) -> u32 {
        let board = cstring(board);
        let order = match order {
            ScoreOrder::HigherIsBetter => sys::MGE_SCORE_HIGHER_IS_BETTER,
            ScoreOrder::LowerIsBetter => sys::MGE_SCORE_LOWER_IS_BETTER,
        };
        unsafe { sys::mge_services_submit_score(self.raw, board.as_ptr(), score, order) }
    }
    /// The number of an event that comes later; 0 without a board.
    pub fn request_scores(&mut self, board: &str, view: ScoreView, count: i32) -> u32 {
        let board = cstring(board);
        let view = match view {
            ScoreView::Top => sys::MGE_SCORES_TOP,
            ScoreView::AroundPlayer => sys::MGE_SCORES_AROUND_PLAYER,
            ScoreView::Friends => sys::MGE_SCORES_FRIENDS,
        };
        unsafe { sys::mge_services_request_scores(self.raw, board.as_ptr(), view, count) }
    }

    /// Small files that follow the player to other machines: `"saves/slot1.sav"`.
    pub fn write_file(&mut self, name: &str, data: &[u8]) -> Result<()> {
        let name = cstring(name);
        let result = unsafe {
            sys::mge_services_write_file(self.raw, name.as_ptr(), data.as_ptr().cast(), data.len())
        };
        check(result)
    }
    pub fn read_file(&self, name: &str) -> Option<Vec<u8>> {
        let name = cstring(name);
        let mut size = 0;
        let data = unsafe { sys::mge_services_read_file(self.raw, name.as_ptr(), &mut size) };
        // SAFETY: `size` bytes that stay until the next call
        (!data.is_null()).then(|| unsafe { std::slice::from_raw_parts(data.cast(), size) }.to_vec())
    }
    pub fn delete_file(&mut self, name: &str) -> Result<()> {
        let name = cstring(name);
        check(unsafe { sys::mge_services_delete_file(self.raw, name.as_ptr()) })
    }
    pub fn files(&self) -> Vec<String> {
        (0..unsafe { sys::mge_services_file_count(self.raw) })
            .map(|i| owned(unsafe { sys::mge_services_file_name(self.raw, i) }))
            .collect()
    }

    /// What friends see, by the keys of the store; empty: no more.
    pub fn set_presence(&mut self, key: &str, value: &str) {
        let (key, value) = (cstring(key), cstring(value));
        unsafe { sys::mge_services_set_presence(self.raw, key.as_ptr(), value.as_ptr()) }
    }
    /// `false`: there is none.
    pub fn open_overlay(&mut self, page: OverlayPage) -> bool {
        let page = match page {
            OverlayPage::Friends => sys::MGE_OVERLAY_FRIENDS,
            OverlayPage::Achievements => sys::MGE_OVERLAY_ACHIEVEMENTS,
            OverlayPage::Community => sys::MGE_OVERLAY_COMMUNITY,
            OverlayPage::Settings => sys::MGE_OVERLAY_SETTINGS,
        };
        unsafe { sys::mge_services_open_overlay(self.raw, page) }
    }
    /// In the overlay; `false`: there is none.
    pub fn open_url(&mut self, url: &str) -> bool {
        let url = cstring(url);
        unsafe { sys::mge_services_open_url(self.raw, url.as_ptr()) }
    }
    /// Saves now; [`Services::update`] does it, too, in a moment.
    pub fn sync(&mut self) -> Result<()> {
        check(unsafe { sys::mge_services_sync(self.raw) })
    }
}

impl Drop for Services {
    fn drop(&mut self) {
        unsafe { sys::mge_services_destroy(self.raw) }
    }
}

/// At the start of `main`: `true` = Steam is starting the game again, quit.
pub fn restart_through_steam(app_id: u32) -> bool {
    unsafe { sys::mge_restart_through_steam(app_id) }
}

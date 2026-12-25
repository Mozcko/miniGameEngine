//! Quests and objectives (#516). What quests there are is data: JSON with `"format": "mge-quests"`
//! (`docs/schemas/quests.schema.json`, checked by `mge validate`). The game says what happens ([`report`]), how things
//! are ([`set`]), or that an objective is done ([`complete`]); the log finds out what that means and tells it in
//! events. Quests that don't exist are no error: nothing happens.

use crate::{callbacks, check, cstring, last_error, sys, App, Dialogue, Result, Subscription};
use std::ffi::CStr;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum QuestState {
    /// Not started, or there is no such quest
    Inactive,
    Active,
    Done,
    Failed,
    /// Objectives only: another way was taken, or the quest ended without it
    Skipped,
}

/// What the data says about a quest, and how far it is.
#[derive(Debug, Clone, PartialEq)]
pub struct Quest {
    /// For the player
    pub title: String,
    pub description: String,
    /// The `data` that the game wrote in the file, as JSON; `null` if it has none
    pub data: String,
    pub state: QuestState,
    /// As in the file
    pub objectives: Vec<Objective>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct Objective {
    pub name: String,
    /// For the player
    pub title: String,
    pub description: String,
    /// As [`Quest::data`]
    pub data: String,
    pub state: QuestState,
    /// Of `times`
    pub count: i32,
    /// 0 if it doesn't count
    pub times: i32,
    /// Seconds until it fails, with a time limit
    pub left: f32,
    pub optional: bool,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum QuestEventKind {
    Started,
    /// It counted. Objectives only
    Progress,
    Done,
    Failed,
    /// Objectives only
    Skipped,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct QuestEvent {
    pub kind: QuestEventKind,
    pub quest: String,
    /// Empty = the quest itself
    pub objective: String,
    /// Of `times`, with a count
    pub count: i32,
    pub times: i32,
}

/// What [`set`] takes.
#[derive(Debug, Clone, PartialEq)]
pub enum Value {
    Bool(bool),
    Number(f64),
    Text(String),
}

impl From<bool> for Value {
    fn from(value: bool) -> Self {
        Value::Bool(value)
    }
}
impl From<f64> for Value {
    fn from(value: f64) -> Self {
        Value::Number(value)
    }
}
impl From<&str> for Value {
    fn from(value: &str) -> Self {
        Value::Text(value.to_owned())
    }
}

/// `raw` is a string of the engine that is good now, or null.
fn text(raw: *const std::ffi::c_char) -> String {
    if raw.is_null() {
        return String::new();
    }
    // SAFETY: see above
    unsafe { CStr::from_ptr(raw) }
        .to_string_lossy()
        .into_owned()
}

fn state_from(raw: sys::mge_quest_state) -> QuestState {
    match raw as u32 {
        0 => QuestState::Inactive,
        1 => QuestState::Active,
        2 => QuestState::Done,
        3 => QuestState::Failed,
        _ => QuestState::Skipped,
    }
}

pub(crate) fn event_from(raw: &sys::mge_quest_event) -> QuestEvent {
    QuestEvent {
        kind: match raw.kind as u32 {
            0 => QuestEventKind::Started,
            1 => QuestEventKind::Progress,
            2 => QuestEventKind::Done,
            3 => QuestEventKind::Failed,
            _ => QuestEventKind::Skipped,
        },
        quest: text(raw.quest),
        objective: text(raw.objective),
        count: raw.count,
        times: raw.times,
    }
}

/// The file takes the place of the one before; quests that are active go on with the new data. With mistakes in it
/// nothing changes, and the error says where they are.
pub fn load(app: &mut App, path: &str) -> Result<()> {
    let path = cstring(path);
    check(unsafe { sys::mge_quests_load(app.raw, path.as_ptr()) })
}

/// The same from a string, on top of the file: quests of the same name replace those.
pub fn add(app: &mut App, json: &str) -> Result<()> {
    let json = cstring(json);
    check(unsafe { sys::mge_quests_add(app.raw, json.as_ptr()) })
}

/// Not started yet, and what it needs is there.
pub fn can_start(app: &App, quest: &str) -> bool {
    let quest = cstring(quest);
    unsafe { sys::mge_quest_can_start(app.raw, quest.as_ptr()) }
}

/// False if it can't.
pub fn start(app: &mut App, quest: &str) -> bool {
    let quest = cstring(quest);
    unsafe { sys::mge_quest_start(app.raw, quest.as_ptr()) }
}

/// An active one, or false. `""` as the objective = the whole quest, whatever is left of it.
pub fn complete(app: &mut App, quest: &str, objective: &str) -> bool {
    let (quest, objective) = (cstring(quest), cstring(objective));
    unsafe { sys::mge_quest_complete(app.raw, quest.as_ptr(), objective.as_ptr()) }
}

/// The same.
pub fn fail(app: &mut App, quest: &str, objective: &str) -> bool {
    let (quest, objective) = (cstring(quest), cstring(objective));
    unsafe { sys::mge_quest_fail(app.raw, quest.as_ptr(), objective.as_ptr()) }
}

/// As if it had never started.
pub fn reset(app: &mut App, quest: &str) -> bool {
    let quest = cstring(quest);
    unsafe { sys::mge_quest_reset(app.raw, quest.as_ptr()) }
}

/// Something happened, so many times: `("killed", "wolf", 1)`. Returns how many objectives counted it.
pub fn report(app: &mut App, event: &str, subject: &str, times: i32) -> i32 {
    let (event, subject) = (cstring(event), cstring(subject));
    unsafe { sys::mge_quests_report(app.raw, event.as_ptr(), subject.as_ptr(), times) }
}

/// What the `when` and `failWhen` of the data look at.
pub fn set(app: &mut App, variable: &str, value: impl Into<Value>) {
    let variable = cstring(variable);
    match value.into() {
        Value::Bool(v) => unsafe { sys::mge_quests_set_bool(app.raw, variable.as_ptr(), v) },
        Value::Number(v) => unsafe { sys::mge_quests_set_number(app.raw, variable.as_ptr(), v) },
        Value::Text(v) => {
            let v = cstring(&v);
            unsafe { sys::mge_quests_set_string(app.raw, variable.as_ptr(), v.as_ptr()) }
        }
    }
}

/// 0 if nobody has set it.
pub fn number(app: &App, variable: &str) -> f64 {
    let variable = cstring(variable);
    unsafe { sys::mge_quests_get_number(app.raw, variable.as_ptr()) }
}

/// False if nobody has set it.
pub fn flag(app: &App, variable: &str) -> bool {
    let variable = cstring(variable);
    unsafe { sys::mge_quests_get_bool(app.raw, variable.as_ptr()) }
}

/// Empty if nobody has set it.
pub fn string(app: &App, variable: &str) -> String {
    let variable = cstring(variable);
    text(unsafe { sys::mge_quests_get_string(app.raw, variable.as_ptr()) })
}

/// `""` as the objective = the quest.
pub fn state(app: &App, quest: &str, objective: &str) -> QuestState {
    let quest = cstring(quest);
    let part = cstring(objective);
    let part = if objective.is_empty() {
        std::ptr::null()
    } else {
        part.as_ptr()
    };
    state_from(unsafe { sys::mge_quest_get_state(app.raw, quest.as_ptr(), part) })
}

/// The names of the quests that have started, in that order.
pub fn started(app: &App) -> Vec<String> {
    let count = unsafe { sys::mge_quests_count(app.raw) };
    (0..count)
        .map(|i| text(unsafe { sys::mge_quests_name(app.raw, i) }))
        .collect()
}

/// What the data says about it and how far it is.
pub fn quest(app: &App, name: &str) -> Option<Quest> {
    let name = cstring(name);
    // SAFETY: plain data, filled in by the call
    let mut raw: sys::mge_quest_info = unsafe { std::mem::zeroed() };
    raw.struct_size = std::mem::size_of::<sys::mge_quest_info>();
    if unsafe { sys::mge_quest_get_info(app.raw, name.as_ptr(), &mut raw) } != sys::MGE_OK {
        return None;
    }
    let mut quest = Quest {
        title: text(raw.title),
        description: text(raw.description),
        data: text(raw.data),
        state: state_from(raw.state),
        objectives: Vec::new(),
    };
    for i in 0..raw.objective_count {
        // SAFETY: as above
        let mut part: sys::mge_quest_objective = unsafe { std::mem::zeroed() };
        part.struct_size = std::mem::size_of::<sys::mge_quest_objective>();
        let r = unsafe { sys::mge_quest_get_objective(app.raw, name.as_ptr(), i, &mut part) };
        if r == sys::MGE_OK {
            quest.objectives.push(Objective {
                name: text(part.name),
                title: text(part.title),
                description: text(part.description),
                data: text(part.data),
                state: state_from(part.state),
                count: part.count,
                times: part.times,
                left: part.left,
                optional: part.optional,
            });
        }
    }
    Some(quest)
}

/// How far the player is, and the variables, as JSON.
pub fn save(app: &App) -> String {
    text(unsafe { sys::mge_quests_save(app.raw) })
}

/// Nothing changes if it isn't something that [`save`] returned.
pub fn restore(app: &mut App, state: &str) -> Result<()> {
    let state = cstring(state);
    if unsafe { sys::mge_quests_restore(app.raw, state.as_ptr()) } {
        Ok(())
    } else {
        Err(last_error(sys::MGE_ERROR_INVALID_ARGUMENT))
    }
}

/// Before a dialogue goes on: the quests get its variables, and it gets `"active"`, `"done"`… in `$quest_wolves` and
/// `$quest_wolves_hunt`, for its `<<if>>`s.
pub fn share_with_dialogue(app: &mut App, dialogue: &mut Dialogue) {
    unsafe { sys::mge_quests_share_with_dialogue(app.raw, dialogue.raw) }
}

/// `<<quest start wolves>>`, `<<quest complete wolves [reward]>>`, `<<quest fail wolves [hunt]>>`,
/// `<<quest reset wolves>>`, `<<quest report talked shepherd [3]>>`. Call it at a command: false if it's another one.
/// It shares before and after that.
pub fn run_command(app: &mut App, dialogue: &mut Dialogue) -> bool {
    unsafe { sys::mge_quests_run_command(app.raw, dialogue.raw) }
}

/// Calls `handler` after `update` for each event, until [`App::unsubscribe`] or the app ends.
pub fn on_event(app: &mut App, handler: impl FnMut(&QuestEvent) + 'static) -> Option<Subscription> {
    let key = callbacks::insert(callbacks::Callback::Quest(Box::new(handler)));
    let sub = unsafe {
        sys::mge_quests_on_event(
            app.raw,
            Some(callbacks::quest),
            key as usize as *mut std::ffi::c_void,
        )
    };
    if sub == 0 {
        callbacks::remove(key);
        return None;
    }
    callbacks::track_subscription(sub, key);
    Some(Subscription(sub))
}

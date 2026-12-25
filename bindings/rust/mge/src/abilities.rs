//! Abilities, effects and tags (#514). What they do is data: JSON with `"format": "mge-abilities"`
//! (`docs/schemas/abilities.schema.json`, checked by `mge validate`). Costs and changes go to the entity's
//! [`attributes`](crate::attributes). The app makes time go by for cooldowns, casts and effects in each fixed step,
//! before [`Game::fixed_update`](crate::Game::fixed_update).

use crate::{callbacks, check, cstring, sys, App, Entity, Result, Subscription};
use std::ffi::CStr;

/// Whether an ability can be used, or why not.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum AbilityCheck {
    Ok,
    /// There is no such ability in the data
    Unknown,
    /// The entity doesn't have it: [`grant`]
    NotKnown,
    /// Something else, or the same
    Casting,
    /// No charge left
    Cooldown,
    /// One that it needs isn't there, or one that blocks it is
    Tags,
    /// Not enough of an attribute
    Cost,
    /// It has effects for a target, and there is none
    NoTarget,
}

/// For the buttons of a HUD.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct AbilityStatus {
    /// As if there was a target
    pub check: AbilityCheck,
    pub charges: i32,
    pub max_charges: i32,
    /// Seconds until the next charge is back, 0 if none is missing
    pub recharge: f32,
    /// How long that takes in all
    pub cooldown: f32,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub struct EffectId(pub u32);

/// An effect that is on an entity.
#[derive(Debug, Clone, PartialEq)]
pub struct ActiveEffect {
    pub id: EffectId,
    pub effect: String,
    /// Who caused it
    pub source: Option<Entity>,
    pub stacks: i32,
    /// Seconds. 0 = until it is removed
    pub duration: f32,
    pub remaining: f32,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum AbilityEventKind {
    /// With a cast time
    CastStarted,
    /// Paid for, and its effects are on
    Used,
    /// `reason`: `Ok` = by [`cancel`]
    CastCancelled,
    /// Also instant ones
    EffectStarted,
    /// It came again to somebody who had it
    EffectAgain,
    EffectEnded,
}

#[derive(Debug, Clone, PartialEq)]
pub struct AbilityEvent {
    pub kind: AbilityEventKind,
    /// Who uses the ability, or has the effect
    pub entity: Entity,
    /// The target of the ability, or who caused the effect
    pub other: Option<Entity>,
    pub name: String,
    /// Of the effect
    pub stacks: i32,
    /// Why the cast was cancelled
    pub reason: AbilityCheck,
}

fn check_from(raw: sys::mge_ability_check) -> AbilityCheck {
    match raw as u32 {
        0 => AbilityCheck::Ok,
        2 => AbilityCheck::NotKnown,
        3 => AbilityCheck::Casting,
        4 => AbilityCheck::Cooldown,
        5 => AbilityCheck::Tags,
        6 => AbilityCheck::Cost,
        7 => AbilityCheck::NoTarget,
        _ => AbilityCheck::Unknown,
    }
}

fn entity_from(raw: sys::mge_entity) -> Option<Entity> {
    (raw != Entity::NULL.0).then_some(Entity(raw))
}

/// `raw` is a string of the engine that is good now, or null.
fn text(raw: *const std::ffi::c_char) -> Option<String> {
    // SAFETY: see above
    (!raw.is_null()).then(|| {
        unsafe { CStr::from_ptr(raw) }
            .to_string_lossy()
            .into_owned()
    })
}

pub(crate) fn event_from(raw: &sys::mge_ability_event) -> AbilityEvent {
    AbilityEvent {
        kind: match raw.kind as u32 {
            0 => AbilityEventKind::CastStarted,
            1 => AbilityEventKind::Used,
            2 => AbilityEventKind::CastCancelled,
            3 => AbilityEventKind::EffectStarted,
            4 => AbilityEventKind::EffectAgain,
            _ => AbilityEventKind::EffectEnded,
        },
        entity: Entity(raw.entity),
        other: entity_from(raw.other),
        name: text(raw.name).unwrap_or_default(),
        stacks: raw.stacks,
        reason: check_from(raw.reason),
    }
}

/// The file takes the place of the one before. Loading it again while the game runs changes the effects that are on,
/// too. With mistakes in it nothing changes, and the error says where they are.
pub fn load(app: &mut App, path: &str) -> Result<()> {
    let path = cstring(path);
    check(unsafe { sys::mge_abilities_load(app.raw, path.as_ptr()) })
}

/// The same from a string, on top of the file: abilities and effects of the same name replace those.
pub fn add(app: &mut App, json: &str) -> Result<()> {
    let json = cstring(json);
    check(unsafe { sys::mge_abilities_add(app.raw, json.as_ptr()) })
}

/// From now on the entity can use it.
pub fn grant(app: &mut App, entity: Entity, ability: &str) -> Result<()> {
    let ability = cstring(ability);
    check(unsafe { sys::mge_ability_grant(app.raw, entity.0, ability.as_ptr()) })
}

pub fn revoke(app: &mut App, entity: Entity, ability: &str) -> Result<()> {
    let ability = cstring(ability);
    check(unsafe { sys::mge_ability_revoke(app.raw, entity.0, ability.as_ptr()) })
}

/// What the entity can use, in the order in which it was granted.
pub fn known(app: &App, entity: Entity) -> Vec<String> {
    let count = unsafe { sys::mge_ability_count(app.raw, entity.0) };
    (0..count)
        .filter_map(|i| text(unsafe { sys::mge_ability_name(app.raw, entity.0, i) }))
        .collect()
}

/// Uses it, or starts casting it.
pub fn cast(app: &mut App, entity: Entity, ability: &str, target: Option<Entity>) -> AbilityCheck {
    let ability = cstring(ability);
    let target = target.unwrap_or(Entity::NULL);
    check_from(unsafe { sys::mge_ability_cast(app.raw, entity.0, ability.as_ptr(), target.0) })
}

/// Whether it could be used now.
pub fn can_cast(app: &App, entity: Entity, ability: &str, target: Option<Entity>) -> AbilityCheck {
    let ability = cstring(ability);
    let target = target.unwrap_or(Entity::NULL);
    check_from(unsafe { sys::mge_ability_can_cast(app.raw, entity.0, ability.as_ptr(), target.0) })
}

/// Stops what the entity is casting, which costs nothing then. False if it was nothing.
pub fn cancel(app: &mut App, entity: Entity) -> bool {
    unsafe { sys::mge_ability_cancel(app.raw, entity.0) }
}

/// The ability that the entity is casting, its seconds in all and those left.
pub fn casting(app: &App, entity: Entity) -> Option<(String, f32, f32)> {
    let (mut time, mut left) = (0.0, 0.0);
    let name = unsafe { sys::mge_ability_casting(app.raw, entity.0, &mut time, &mut left) };
    text(name).map(|name| (name, time, left))
}

pub fn status(app: &App, entity: Entity, ability: &str) -> AbilityStatus {
    let ability = cstring(ability);
    // SAFETY: plain data, filled in by the call
    let mut raw: sys::mge_ability_status = unsafe { std::mem::zeroed() };
    raw.struct_size = std::mem::size_of::<sys::mge_ability_status>();
    unsafe { sys::mge_ability_get_status(app.raw, entity.0, ability.as_ptr(), &mut raw) };
    AbilityStatus {
        check: check_from(raw.check),
        charges: raw.charges,
        max_charges: raw.max_charges,
        recharge: raw.recharge,
        cooldown: raw.cooldown,
    }
}

/// An effect without an ability: a trap, a projectile. False if a tag is missing or blocks it, or it is there and
/// doesn't stack. `source` = who caused it.
pub fn apply(app: &mut App, target: Entity, effect: &str, source: Option<Entity>) -> bool {
    let effect = cstring(effect);
    let source = source.unwrap_or(Entity::NULL);
    unsafe { sys::mge_effect_apply(app.raw, target.0, effect.as_ptr(), source.0) }
}

/// Returns how many effects of that name ended.
pub fn remove(app: &mut App, entity: Entity, effect: &str) -> usize {
    let effect = cstring(effect);
    unsafe { sys::mge_effect_remove(app.raw, entity.0, effect.as_ptr()) as usize }
}

/// The same for the effects that give that tag or a kind of it.
pub fn remove_tagged(app: &mut App, entity: Entity, tag: &str) -> usize {
    let tag = cstring(tag);
    unsafe { sys::mge_effect_remove_tagged(app.raw, entity.0, tag.as_ptr()) as usize }
}

pub fn remove_id(app: &mut App, entity: Entity, id: EffectId) -> bool {
    unsafe { sys::mge_effect_remove_id(app.raw, entity.0, id.0) }
}

/// Those that are on the entity, the oldest one first.
pub fn effects(app: &App, entity: Entity) -> Vec<ActiveEffect> {
    let count = unsafe { sys::mge_effect_count(app.raw, entity.0) };
    (0..count)
        .filter_map(|i| {
            // SAFETY: plain data, filled in by the call
            let mut raw: sys::mge_active_effect = unsafe { std::mem::zeroed() };
            raw.struct_size = std::mem::size_of::<sys::mge_active_effect>();
            let r = unsafe { sys::mge_effect_get(app.raw, entity.0, i, &mut raw) };
            (r == sys::MGE_OK).then(|| ActiveEffect {
                id: EffectId(raw.id),
                effect: text(raw.effect).unwrap_or_default(),
                source: entity_from(raw.source),
                stacks: raw.stacks,
                duration: raw.duration,
                remaining: raw.remaining,
            })
        })
        .collect()
}

/// Tags are words with dots, `immune.fire`. These are the entity's own ones, besides those of its effects.
pub fn add_tag(app: &mut App, entity: Entity, tag: &str) -> Result<()> {
    let tag = cstring(tag);
    check(unsafe { sys::mge_tag_add(app.raw, entity.0, tag.as_ptr()) })
}

pub fn remove_tag(app: &mut App, entity: Entity, tag: &str) -> bool {
    let tag = cstring(tag);
    unsafe { sys::mge_tag_remove(app.raw, entity.0, tag.as_ptr()) }
}

/// That one or a kind of it, its own or of an effect: `status` with `status.burning`.
pub fn has_tag(app: &App, entity: Entity, tag: &str) -> bool {
    let tag = cstring(tag);
    unsafe { sys::mge_tag_has(app.raw, entity.0, tag.as_ptr()) }
}

/// Calls `handler` after `update` for each event, until [`App::unsubscribe`] or the app ends.
pub fn on_event(
    app: &mut App,
    handler: impl FnMut(&AbilityEvent) + 'static,
) -> Option<Subscription> {
    let key = callbacks::insert(callbacks::Callback::Ability(Box::new(handler)));
    let sub = unsafe {
        sys::mge_abilities_on_event(
            app.raw,
            Some(callbacks::ability),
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

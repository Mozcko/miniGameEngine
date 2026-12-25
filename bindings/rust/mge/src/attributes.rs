//! Attributes and modifiers (#513): health, strength, speed... as numbers with a name, and what changes them for a
//! while or until it is taken off. A value is (base + every [`ModifierOp::Add`]) × (1 + every
//! [`ModifierOp::Percent`]) × each [`ModifierOp::Multiply`]; an [`ModifierOp::Override`] replaces all of that; then
//! come the limits. The app takes time off the modifiers in each fixed step, before
//! [`Game::fixed_update`](crate::Game::fixed_update).

use crate::{callbacks, check, cstring, sys, App, Entity, Result, Subscription};
use std::ffi::CStr;

/// An attribute; `Attribute::new` has no limits.
#[derive(Debug, Clone, PartialEq)]
pub struct Attribute {
    pub name: String,
    pub base: f32,
    pub min: f32,
    pub max: f32,
    /// The value of this other attribute is also a maximum
    pub max_from: Option<String>,
}

impl Attribute {
    pub fn new(name: &str, base: f32) -> Self {
        // SAFETY: plain data, filled in by the call
        let mut r: sys::mge_attribute = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_attribute_default(&mut r) };
        Self {
            name: name.into(),
            base,
            min: r.min,
            max: r.max,
            max_from: None,
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(u32)]
pub enum ModifierOp {
    #[default]
    Add = 0,
    /// 0.2 = +20 %. Two of them make +40 %
    Percent = 1,
    Multiply = 2,
    /// The one with the highest priority wins, and of those the last one added
    Override = 3,
}

/// What changes an attribute; `Default` = adds nothing to none.
#[derive(Debug, Clone, PartialEq)]
pub struct Modifier {
    /// It may be one that is defined later, or never
    pub attribute: String,
    pub op: ModifierOp,
    pub value: f32,
    /// Seconds. 0 = until it is removed
    pub duration: f32,
    /// What it comes from, to remove all of its modifiers at once
    pub source: String,
    /// Between overrides
    pub priority: i32,
}

impl Default for Modifier {
    fn default() -> Self {
        // SAFETY: plain data, filled in by the call
        let mut r: sys::mge_modifier = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_modifier_default(&mut r) };
        from_raw(&r)
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub struct ModifierId(pub u32);

/// A modifier that an entity has.
#[derive(Debug, Clone, PartialEq)]
pub struct ActiveModifier {
    pub id: ModifierId,
    pub modifier: Modifier,
    /// Seconds
    pub remaining: f32,
}

fn text(raw: *const std::ffi::c_char) -> String {
    if raw.is_null() {
        return String::new();
    }
    // SAFETY: a string of the engine, good until the attributes change
    unsafe { CStr::from_ptr(raw) }
        .to_string_lossy()
        .into_owned()
}

fn from_raw(raw: &sys::mge_modifier) -> Modifier {
    Modifier {
        attribute: text(raw.attribute),
        op: match raw.op as u32 {
            1 => ModifierOp::Percent,
            2 => ModifierOp::Multiply,
            3 => ModifierOp::Override,
            _ => ModifierOp::Add,
        },
        value: raw.value,
        duration: raw.duration,
        source: text(raw.source),
        priority: raw.priority,
    }
}

/// Adds an attribute to the entity, or replaces the one of that name.
pub fn define(app: &mut App, entity: Entity, attribute: &Attribute) -> Result<()> {
    let name = cstring(&attribute.name);
    let max_from = attribute.max_from.as_deref().map(cstring);
    let raw = sys::mge_attribute {
        struct_size: std::mem::size_of::<sys::mge_attribute>(),
        name: name.as_ptr(),
        base: attribute.base,
        min: attribute.min,
        max: attribute.max,
        max_from: max_from.as_ref().map_or(std::ptr::null(), |m| m.as_ptr()),
    };
    check(unsafe { sys::mge_attributes_define(app.raw, entity.0, &raw) })
}

pub fn remove(app: &mut App, entity: Entity, name: &str) -> Result<()> {
    let name = cstring(name);
    check(unsafe { sys::mge_attributes_remove(app.raw, entity.0, name.as_ptr()) })
}

/// All of the entity's attributes, and their modifiers.
pub fn remove_all(app: &mut App, entity: Entity) -> Result<()> {
    check(unsafe { sys::mge_attributes_remove(app.raw, entity.0, std::ptr::null()) })
}

/// Those of the entity, in the order in which they were defined.
pub fn all(app: &App, entity: Entity) -> Vec<Attribute> {
    let count = unsafe { sys::mge_attributes_count(app.raw, entity.0) };
    (0..count)
        .filter_map(|i| {
            // SAFETY: plain data, filled in by the call
            let mut raw: sys::mge_attribute = unsafe { std::mem::zeroed() };
            raw.struct_size = std::mem::size_of::<sys::mge_attribute>();
            let r = unsafe { sys::mge_attributes_get(app.raw, entity.0, i, &mut raw) };
            (r == sys::MGE_OK).then(|| Attribute {
                name: text(raw.name),
                base: raw.base,
                min: raw.min,
                max: raw.max,
                max_from: (!raw.max_from.is_null()).then(|| text(raw.max_from)),
            })
        })
        .collect()
}

/// With the modifiers; `None` if the entity has no such attribute.
pub fn value(app: &App, entity: Entity, name: &str) -> Option<f32> {
    let name = cstring(name);
    let value = unsafe { sys::mge_attributes_value(app.raw, entity.0, name.as_ptr(), f32::NAN) };
    (!value.is_nan()).then_some(value)
}

/// Without them.
pub fn base(app: &App, entity: Entity, name: &str) -> Option<f32> {
    let name = cstring(name);
    let base = unsafe { sys::mge_attributes_base(app.raw, entity.0, name.as_ptr(), f32::NAN) };
    (!base.is_nan()).then_some(base)
}

/// The base stays within the limits.
pub fn set_base(app: &mut App, entity: Entity, name: &str, base: f32) -> Result<()> {
    let name = cstring(name);
    check(unsafe { sys::mge_attributes_set_base(app.raw, entity.0, name.as_ptr(), base) })
}

/// Damage, healing, experience... Moves the base, and returns how much of `by` there was room for.
pub fn change(app: &mut App, entity: Entity, name: &str, by: f32) -> Result<f32> {
    let name = cstring(name);
    let mut changed = 0.0;
    check(unsafe {
        sys::mge_attributes_change(app.raw, entity.0, name.as_ptr(), by, &mut changed)
    })?;
    Ok(changed)
}

/// `None` without an attribute, or with a value or a duration that makes no sense.
pub fn add_modifier(app: &mut App, entity: Entity, modifier: &Modifier) -> Option<ModifierId> {
    let attribute = cstring(&modifier.attribute);
    let source = cstring(&modifier.source);
    let raw = sys::mge_modifier {
        struct_size: std::mem::size_of::<sys::mge_modifier>(),
        attribute: attribute.as_ptr(),
        op: modifier.op as _,
        value: modifier.value,
        duration: modifier.duration,
        source: source.as_ptr(),
        priority: modifier.priority,
        remaining: 0.0,
        id: 0,
    };
    let id = unsafe { sys::mge_attributes_add_modifier(app.raw, entity.0, &raw) };
    (id != sys::MGE_INVALID_MODIFIER).then_some(ModifierId(id))
}

pub fn remove_modifier(app: &mut App, entity: Entity, id: ModifierId) -> Result<()> {
    check(unsafe { sys::mge_attributes_remove_modifier(app.raw, entity.0, id.0) })
}

/// Returns how many came from that source.
pub fn remove_modifiers(app: &mut App, entity: Entity, source: &str) -> usize {
    let source = cstring(source);
    unsafe { sys::mge_attributes_remove_modifiers(app.raw, entity.0, source.as_ptr()) as usize }
}

/// Its value, and how long it still lasts (0 = until it is removed).
pub fn update_modifier(
    app: &mut App,
    entity: Entity,
    id: ModifierId,
    value: f32,
    remaining: f32,
) -> Result<()> {
    check(unsafe { sys::mge_attributes_update_modifier(app.raw, entity.0, id.0, value, remaining) })
}

/// Those of the entity, in the order in which they were added.
pub fn modifiers(app: &App, entity: Entity) -> Vec<ActiveModifier> {
    let count = unsafe { sys::mge_attributes_modifier_count(app.raw, entity.0) };
    (0..count)
        .filter_map(|i| {
            // SAFETY: plain data, filled in by the call
            let mut raw: sys::mge_modifier = unsafe { std::mem::zeroed() };
            raw.struct_size = std::mem::size_of::<sys::mge_modifier>();
            let r = unsafe { sys::mge_attributes_get_modifier(app.raw, entity.0, i, &mut raw) };
            (r == sys::MGE_OK).then(|| ActiveModifier {
                id: ModifierId(raw.id),
                modifier: from_raw(&raw),
                remaining: raw.remaining,
            })
        })
        .collect()
}

/// Calls `handler(entity, attribute, before, after)` after `update` for each value that changed, once however often
/// it did, until [`App::unsubscribe`] or the app ends.
pub fn on_change(
    app: &mut App,
    handler: impl FnMut(Entity, &str, f32, f32) + 'static,
) -> Option<Subscription> {
    let key = callbacks::insert(callbacks::Callback::Attribute(Box::new(handler)));
    let sub = unsafe {
        sys::mge_attributes_on_change(
            app.raw,
            Some(callbacks::attribute),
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

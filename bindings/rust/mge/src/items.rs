//! Items, inventories and equipment (#515). What items are is data: JSON with `"format": "mge-items"`
//! (`docs/schemas/items.schema.json`, checked by `mge validate`). An inventory is a list of slots; those of equipment
//! put the modifiers of their item on the entity's [`attributes`](crate::attributes). Heroes, chests and shops are
//! entities with one. Slots and entities that don't exist are no error: nothing happens.

use crate::{callbacks, check, cstring, last_error, sys, App, Entity, Result, Subscription};
use std::ffi::CStr;

/// As a count: as many as there are.
pub const ALL: i32 = i32::MAX;

/// What the data says about an item.
#[derive(Debug, Clone, PartialEq)]
pub struct Item {
    /// For the player
    pub title: String,
    pub description: String,
    pub max_stack: i32,
    pub weight: f32,
    /// The `data` that the game wrote in the file, as JSON; `null` if it has none
    pub data: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Slot {
    /// Empty if there is none
    pub item: String,
    pub count: i32,
    /// Of one that isn't like the others: [`give_instance`]
    pub instance: Option<Entity>,
    /// Of an equipment slot
    pub name: String,
    /// The tag that its item must have. Empty = anything
    pub accepts: String,
    pub equips: bool,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ItemEventKind {
    /// Also from another inventory
    Added,
    Removed,
    Equipped,
    Unequipped,
    Used,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ItemEvent {
    pub kind: ItemEventKind,
    pub entity: Entity,
    pub item: String,
    pub count: i32,
    /// Where it is, or was. The first one of several
    pub slot: usize,
    pub instance: Option<Entity>,
}

fn entity_from(raw: sys::mge_entity) -> Option<Entity> {
    (raw != Entity::NULL.0).then_some(Entity(raw))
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

fn place(slot: i32) -> Option<usize> {
    usize::try_from(slot).ok()
}

/// A slot that is too far away for the C API doesn't exist either.
fn raw_slot(slot: usize) -> i32 {
    i32::try_from(slot).unwrap_or(-1)
}

pub(crate) fn event_from(raw: &sys::mge_item_event) -> ItemEvent {
    ItemEvent {
        kind: match raw.kind as u32 {
            0 => ItemEventKind::Added,
            1 => ItemEventKind::Removed,
            2 => ItemEventKind::Equipped,
            3 => ItemEventKind::Unequipped,
            _ => ItemEventKind::Used,
        },
        entity: Entity(raw.entity),
        item: text(raw.item),
        count: raw.count,
        slot: place(raw.slot).unwrap_or_default(),
        instance: entity_from(raw.instance),
    }
}

/// The file takes the place of the one before. Loading it again while the game runs changes the equipment that is on,
/// too. With mistakes in it nothing changes, and the error says where they are.
pub fn load(app: &mut App, path: &str) -> Result<()> {
    let path = cstring(path);
    check(unsafe { sys::mge_items_load(app.raw, path.as_ptr()) })
}

/// The same from a string, on top of the file: items of the same name replace those.
pub fn add(app: &mut App, json: &str) -> Result<()> {
    let json = cstring(json);
    check(unsafe { sys::mge_items_add(app.raw, json.as_ptr()) })
}

/// What the data says about it.
pub fn info(app: &App, item: &str) -> Option<Item> {
    let item = cstring(item);
    // SAFETY: plain data, filled in by the call
    let mut raw: sys::mge_item_info = unsafe { std::mem::zeroed() };
    raw.struct_size = std::mem::size_of::<sys::mge_item_info>();
    let r = unsafe { sys::mge_item_get_info(app.raw, item.as_ptr(), &mut raw) };
    (r == sys::MGE_OK).then(|| Item {
        title: text(raw.title),
        description: text(raw.description),
        max_stack: raw.max_stack,
        weight: raw.weight,
        data: text(raw.data),
    })
}

/// Gives the entity an inventory if it has none, and slots. `accepts` = a tag that the items must have, `""` =
/// anything. Returns the place of the first new one.
pub fn add_slots(app: &mut App, entity: Entity, count: i32, accepts: &str) -> Result<usize> {
    let accepts = cstring(accepts);
    let slot = unsafe { sys::mge_inventory_add_slots(app.raw, entity.0, count, accepts.as_ptr()) };
    place(slot).ok_or_else(|| last_error(sys::MGE_ERROR_INVALID_ARGUMENT))
}

/// The same with an equipment slot.
pub fn add_equipment(app: &mut App, entity: Entity, name: &str, accepts: &str) -> Result<usize> {
    let (name, accepts) = (cstring(name), cstring(accepts));
    let slot = unsafe {
        sys::mge_inventory_add_equipment(app.raw, entity.0, name.as_ptr(), accepts.as_ptr())
    };
    place(slot).ok_or_else(|| last_error(sys::MGE_ERROR_INVALID_ARGUMENT))
}

/// The slots of the entity as they are now.
pub fn slots(app: &App, entity: Entity) -> Vec<Slot> {
    let count = unsafe { sys::mge_inventory_slot_count(app.raw, entity.0) };
    (0..count)
        .filter_map(|i| slot(app, entity, i as usize))
        .collect()
}

pub fn slot(app: &App, entity: Entity, slot: usize) -> Option<Slot> {
    // SAFETY: plain data, filled in by the call
    let mut raw: sys::mge_inventory_slot = unsafe { std::mem::zeroed() };
    raw.struct_size = std::mem::size_of::<sys::mge_inventory_slot>();
    let r = unsafe { sys::mge_inventory_get_slot(app.raw, entity.0, raw_slot(slot), &mut raw) };
    (r == sys::MGE_OK).then(|| Slot {
        item: text(raw.item),
        count: raw.count,
        instance: entity_from(raw.instance),
        name: text(raw.name),
        accepts: text(raw.accepts),
        equips: raw.equips,
    })
}

/// The place of an equipment slot.
pub fn find(app: &App, entity: Entity, name: &str) -> Option<usize> {
    let name = cstring(name);
    place(unsafe { sys::mge_inventory_find(app.raw, entity.0, name.as_ptr()) })
}

/// How many there are, not in equipment slots.
pub fn count(app: &App, entity: Entity, item: &str) -> i32 {
    let item = cstring(item);
    unsafe { sys::mge_inventory_count(app.raw, entity.0, item.as_ptr()) }
}

/// How many [`give`] could put.
pub fn room(app: &App, entity: Entity, item: &str) -> i32 {
    let item = cstring(item);
    unsafe { sys::mge_inventory_room(app.raw, entity.0, item.as_ptr()) }
}

/// Returns how many there was room for.
pub fn give(app: &mut App, entity: Entity, item: &str, count: i32) -> i32 {
    let item = cstring(item);
    unsafe { sys::mge_inventory_give(app.raw, entity.0, item.as_ptr(), count) }
}

/// One that isn't like the others of its name: `instance` is an entity of the game's with its durability, its
/// enchantments… It doesn't stack. False if there is no room.
pub fn give_instance(app: &mut App, entity: Entity, item: &str, instance: Entity) -> bool {
    let item = cstring(item);
    unsafe { sys::mge_inventory_give_instance(app.raw, entity.0, item.as_ptr(), instance.0) }
}

/// Returns how many it had.
pub fn take(app: &mut App, entity: Entity, item: &str, count: i32) -> i32 {
    let item = cstring(item);
    unsafe { sys::mge_inventory_take(app.raw, entity.0, item.as_ptr(), count) }
}

/// Returns how many there were in that slot.
pub fn discard(app: &mut App, entity: Entity, slot: usize, count: i32) -> i32 {
    unsafe { sys::mge_inventory_discard(app.raw, entity.0, raw_slot(slot), count) }
}

/// What a drag & drop does: into an empty slot, onto a stack of the same, or it changes places with something else.
/// `from` and `to` may be of the same entity. Returns how many moved.
pub fn transfer(app: &mut App, from: (Entity, usize), to: (Entity, usize), count: i32) -> i32 {
    unsafe {
        sys::mge_inventory_move(
            app.raw,
            from.0 .0,
            raw_slot(from.1),
            to.0 .0,
            raw_slot(to.1),
            count,
        )
    }
}

/// Puts a part of a stack in an empty slot, and returns that.
pub fn split(app: &mut App, entity: Entity, slot: usize, count: i32) -> Option<usize> {
    place(unsafe { sys::mge_inventory_split(app.raw, entity.0, raw_slot(slot), count) })
}

/// Into the first equipment slot that accepts it.
pub fn equip(app: &mut App, entity: Entity, slot: usize) -> Option<usize> {
    place(unsafe { sys::mge_inventory_equip(app.raw, entity.0, raw_slot(slot)) })
}

/// Returns where it went.
pub fn unequip(app: &mut App, entity: Entity, slot: usize) -> Option<usize> {
    place(unsafe { sys::mge_inventory_unequip(app.raw, entity.0, raw_slot(slot)) })
}

/// Puts the effects of the item on `target` (`None` = on whoever uses it). False, and it isn't used up, if none could
/// be put.
pub fn use_item(app: &mut App, entity: Entity, slot: usize, target: Option<Entity>) -> bool {
    let target = target.unwrap_or(Entity::NULL);
    unsafe { sys::mge_inventory_use(app.raw, entity.0, raw_slot(slot), target.0) }
}

/// Joins stacks and puts them in order.
pub fn sort(app: &mut App, entity: Entity) {
    unsafe { sys::mge_inventory_sort(app.raw, entity.0) }
}

/// Of everything, also what it wears.
pub fn weight(app: &App, entity: Entity) -> f32 {
    unsafe { sys::mge_inventory_weight(app.raw, entity.0) }
}

/// Calls `handler` after `update` for each event, until [`App::unsubscribe`] or the app ends.
pub fn on_event(app: &mut App, handler: impl FnMut(&ItemEvent) + 'static) -> Option<Subscription> {
    let key = callbacks::insert(callbacks::Callback::Item(Box::new(handler)));
    let sub = unsafe {
        sys::mge_items_on_event(
            app.raw,
            Some(callbacks::item),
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

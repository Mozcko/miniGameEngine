// NOLINTBEGIN(readability-identifier-naming)
// C API: items, inventories and equipment (#515)
#include <mge/c/mge_c_internal.h>
#include <mge/c/mge_c_structs.h>

#include <mge/core/Assets.h>
#include <mge/core/EventBus.h>
#include <mge/core/Json.h>
#include <mge/gameplay/Inventory.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mge::c_impl {
    void stepItems(mge_app& app) {
        if (app.world && app.items) {
            app.items->update(app.world->registry());
        }
    }
} // namespace mge::c_impl

namespace {

    using mge::c_impl::fromEngineEntity;
    using mge::c_impl::toEngineEntity;

    // Null without an app that runs
    mge::ItemSystem* systemOf(mge_app* app) {
        if (!app || !app->world || !app->app) return nullptr;
        if (!app->items) app->items = std::make_unique<mge::ItemSystem>(&app->app->events());
        return app->items.get();
    }

    mge::Inventory* inventoryOf(mge_app* app, mge_entity entity) {
        return app && app->world ? app->world->registry().tryGet<mge::Inventory>(toEngineEntity(entity))
                                 : nullptr;
    }

    // The entity's, made if it has none; null if there is no such entity
    mge::Inventory* getOrAdd(mge_app* app, mge_entity entity) {
        if (!systemOf(app)) return nullptr;
        if (mge::Inventory* inventory = inventoryOf(app, entity)) return inventory;
        mge::Registry& registry = app->world->registry();
        if (!registry.valid(toEngineEntity(entity))) {
            mge::c_impl::setLastError("Inventory: there is no such entity");
            return nullptr;
        }
        return &registry.add<mge::Inventory>(toEngineEntity(entity));
    }

    std::optional<mge::ItemLibrary> parse(std::string_view json, const std::string& where) {
        std::vector<std::string> errors;
        std::optional<mge::ItemLibrary> library = mge::parseItemText(json, &errors);
        if (!library) {
            std::string message = where;
            for (const std::string& error : errors) message += "\n" + error;
            mge::c_impl::setLastError(message);
        }
        return library;
    }

} // namespace

extern "C" {

mge_result mge_items_load(mge_app* app, const char* path) {
    mge::ItemSystem* system = systemOf(app);
    if (!system || !path) return MGE_ERROR_INVALID_ARGUMENT;
    const std::optional<std::vector<std::uint8_t>> bytes = mge::readAssetFile(path);
    if (!bytes) {
        mge::c_impl::setLastError(std::string("mge_items_load: can't read ") + path);
        return MGE_ERROR_NOT_FOUND;
    }
    std::optional<mge::ItemLibrary> library =
        parse({reinterpret_cast<const char*>(bytes->data()), bytes->size()}, path);
    if (!library) return MGE_ERROR_INVALID_ARGUMENT;
    system->use(std::move(*library));
    return MGE_OK;
}

mge_result mge_items_add(mge_app* app, const char* json) {
    mge::ItemSystem* system = systemOf(app);
    if (!system || !json) return MGE_ERROR_INVALID_ARGUMENT;
    const std::optional<mge::ItemLibrary> library = parse(json, "mge_items_add");
    if (!library) return MGE_ERROR_INVALID_ARGUMENT;
    system->add(*library);
    return MGE_OK;
}

mge_result mge_item_get_info(mge_app* app, const char* item, mge_item_info* out_info) {
    const mge::ItemSystem* system = systemOf(app);
    if (!system || !item || !out_info) return MGE_ERROR_INVALID_ARGUMENT;
    const mge::ItemDef* def = system->library().item(item);
    if (!def) return MGE_ERROR_NOT_FOUND;
    app->itemData = mge::json::write(def->data);
    mge_item_info full{};
    full.title = def->title.c_str();
    full.description = def->description.c_str();
    full.max_stack = def->maxStack;
    full.weight = def->weight;
    full.data = app->itemData.c_str();
    return mge::c_impl::writeStruct(full, out_info, "out_info");
}

int32_t mge_inventory_add_slots(mge_app* app, mge_entity entity, int32_t count, const char* accepts) {
    if (count <= 0) {
        mge::c_impl::setLastError("mge_inventory_add_slots: count must be positive");
        return -1;
    }
    mge::Inventory* inventory = getOrAdd(app, entity);
    return inventory ? inventory->addSlots(count, mge::c_impl::text(accepts)) : -1;
}

int32_t mge_inventory_add_equipment(mge_app* app, mge_entity entity, const char* name, const char* accepts) {
    if (!name) {
        mge::c_impl::setLastError("mge_inventory_add_equipment: it needs a name");
        return -1;
    }
    mge::Inventory* inventory = getOrAdd(app, entity);
    return inventory ? inventory->addEquipment(name, mge::c_impl::text(accepts)) : -1;
}

int32_t mge_inventory_slot_count(mge_app* app, mge_entity entity) {
    const mge::Inventory* inventory = inventoryOf(app, entity);
    return inventory ? static_cast<int32_t>(inventory->slots.size()) : 0;
}

mge_result mge_inventory_get_slot(mge_app* app, mge_entity entity, int32_t slot,
                                  mge_inventory_slot* out_slot) {
    if (!out_slot) return MGE_ERROR_INVALID_ARGUMENT;
    if (slot < 0 || slot >= mge_inventory_slot_count(app, entity)) return MGE_ERROR_NOT_FOUND;
    const mge::InventorySlot& from = inventoryOf(app, entity)->slots[static_cast<std::size_t>(slot)];
    mge_inventory_slot full{};
    full.item = from.item.c_str();
    full.count = from.count;
    full.instance = fromEngineEntity(from.instance);
    full.name = from.name.c_str();
    full.accepts = from.accepts.c_str();
    full.equips = from.equips;
    return mge::c_impl::writeStruct(full, out_slot, "out_slot");
}

int32_t mge_inventory_find(mge_app* app, mge_entity entity, const char* name) {
    const mge::Inventory* inventory = inventoryOf(app, entity);
    return inventory && name ? inventory->find(name) : -1;
}

int32_t mge_inventory_count(mge_app* app, mge_entity entity, const char* item) {
    const mge::Inventory* inventory = inventoryOf(app, entity);
    return inventory && item ? inventory->count(item) : 0;
}

int32_t mge_inventory_room(mge_app* app, mge_entity entity, const char* item) {
    const mge::ItemSystem* system = systemOf(app);
    return system && item ? system->roomFor(app->world->registry(), toEngineEntity(entity), item) : 0;
}

int32_t mge_inventory_give(mge_app* app, mge_entity entity, const char* item, int32_t count) {
    mge::ItemSystem* system = systemOf(app);
    return system && item ? system->give(app->world->registry(), toEngineEntity(entity), item, count) : 0;
}

int32_t mge_inventory_take(mge_app* app, mge_entity entity, const char* item, int32_t count) {
    mge::ItemSystem* system = systemOf(app);
    return system && item ? system->take(app->world->registry(), toEngineEntity(entity), item, count) : 0;
}

int32_t mge_inventory_discard(mge_app* app, mge_entity entity, int32_t slot, int32_t count) {
    mge::ItemSystem* system = systemOf(app);
    return system ? system->discard(app->world->registry(), toEngineEntity(entity), slot, count) : 0;
}

bool mge_inventory_give_instance(mge_app* app, mge_entity entity, const char* item, mge_entity instance) {
    mge::ItemSystem* system = systemOf(app);
    const mge::Entity one = toEngineEntity(instance);
    return system && item && app->world->registry().valid(one) &&
           system->give(app->world->registry(), toEngineEntity(entity), item, 1, one) == 1;
}

int32_t mge_inventory_move(mge_app* app, mge_entity from, int32_t from_slot, mge_entity to, int32_t to_slot,
                           int32_t count) {
    mge::ItemSystem* system = systemOf(app);
    return system ? system->move(app->world->registry(), toEngineEntity(from), from_slot, toEngineEntity(to),
                                 to_slot, count)
                  : 0;
}

int32_t mge_inventory_split(mge_app* app, mge_entity entity, int32_t slot, int32_t count) {
    mge::ItemSystem* system = systemOf(app);
    return system ? system->split(app->world->registry(), toEngineEntity(entity), slot, count) : -1;
}

int32_t mge_inventory_equip(mge_app* app, mge_entity entity, int32_t slot) {
    mge::ItemSystem* system = systemOf(app);
    return system ? system->equip(app->world->registry(), toEngineEntity(entity), slot) : -1;
}

int32_t mge_inventory_unequip(mge_app* app, mge_entity entity, int32_t slot) {
    mge::ItemSystem* system = systemOf(app);
    return system ? system->unequip(app->world->registry(), toEngineEntity(entity), slot) : -1;
}

bool mge_inventory_use(mge_app* app, mge_entity entity, int32_t slot, mge_entity target) {
    mge::ItemSystem* system = systemOf(app);
    return system && system->useItem(app->world->registry(), *mge::c_impl::abilitySystem(app),
                                     toEngineEntity(entity), slot, toEngineEntity(target));
}

void mge_inventory_sort(mge_app* app, mge_entity entity) {
    if (mge::ItemSystem* system = systemOf(app)) system->sort(app->world->registry(), toEngineEntity(entity));
}

float mge_inventory_weight(mge_app* app, mge_entity entity) {
    const mge::ItemSystem* system = systemOf(app);
    return system ? system->weight(app->world->registry(), toEngineEntity(entity)) : 0.0f;
}

mge_subscription mge_items_on_event(mge_app* app, mge_item_fn fn, void* user_data) {
    if (!systemOf(app) || !fn) return 0;
    return app->app->events().subscribe<mge::ItemEvent>([fn, user_data](const mge::ItemEvent& event) {
        mge_item_event out{};
        out.kind = static_cast<mge_item_event_kind>(event.kind);
        out.entity = fromEngineEntity(event.entity);
        out.item = event.item.c_str();
        out.count = event.count;
        out.slot = event.slot;
        out.instance = fromEngineEntity(event.instance);
        fn(&out, user_data);
    });
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)

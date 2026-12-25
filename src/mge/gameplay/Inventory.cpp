#include <mge/gameplay/Inventory.h>

#include <mge/core/EventBus.h>
#include <mge/core/Log.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/World.h>
#include <mge/gameplay/Abilities.h>

#include <algorithm>
#include <cstddef>
#include <tuple>
#include <utility>

namespace mge {

    namespace {
        Inventory* inventoryOf(Registry& registry, Entity entity) {
            return registry.valid(entity) ? registry.tryGet<Inventory>(entity) : nullptr;
        }

        // Null if there is no such slot
        InventorySlot* slotOf(Registry& registry, Entity entity, int slot) {
            Inventory* inventory = inventoryOf(registry, entity);
            return inventory && slot >= 0 && slot < static_cast<int>(inventory->slots.size())
                       ? &inventory->slots[static_cast<std::size_t>(slot)]
                       : nullptr;
        }

        bool stacksWith(const InventorySlot& a, const InventorySlot& b) {
            return a.item == b.item && a.instance.isNull() && b.instance.isNull();
        }
    } // namespace

    // --- Inventory ---

    int Inventory::addSlots(int count, std::string_view accepts) {
        const auto first = static_cast<int>(slots.size());
        for (int i = 0; i < count; ++i) {
            slots.emplace_back().accepts = accepts;
        }
        return first;
    }

    int Inventory::addEquipment(std::string_view name, std::string_view accepts) {
        InventorySlot& slot = slots.emplace_back();
        slot.name = name;
        slot.accepts = accepts;
        slot.equips = true;
        return static_cast<int>(slots.size()) - 1;
    }

    int Inventory::find(std::string_view name) const {
        for (std::size_t i = 0; i < slots.size(); ++i) {
            if (slots[i].equips && slots[i].name == name) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    int Inventory::count(std::string_view item) const {
        int all = 0;
        for (const InventorySlot& slot : slots) {
            all += !slot.equips && !slot.empty() && slot.item == item ? slot.count : 0;
        }
        return all;
    }

    // --- ItemSystem: the data ---

    void ItemSystem::use(ItemLibrary library) {
        m_library = std::move(library);
        m_library.merge(m_added);
        m_changed = true;
    }

    void ItemSystem::use(Handle<ItemLibrary> library) {
        m_asset = std::move(library);
        m_assetVersion = 0;
    }

    void ItemSystem::add(const ItemLibrary& library) {
        m_added.merge(library);
        m_library.merge(library);
        m_changed = true;
    }

    int ItemSystem::maxStack(std::string_view item) const {
        const ItemDef* def = m_library.item(item);
        return def ? def->maxStack : 1;
    }

    bool ItemSystem::accepts(const InventorySlot& slot, std::string_view item) const {
        if (slot.accepts.empty()) {
            return true;
        }
        const ItemDef* def = m_library.item(item);
        return def && def->hasTag(slot.accepts);
    }

    // --- Changes ---

    // Replaces the modifiers of what was in the slot with those of what is there. False if it has some and
    // the entity no Attributes, yet
    bool ItemSystem::wear(Registry& registry, Entity entity, InventorySlot& slot) const {
        Attributes* attributes = registry.tryGet<Attributes>(entity);
        for (const ModifierId id : slot.modifiers) {
            if (attributes) {
                attributes->removeModifier(id);
            }
        }
        slot.modifiers.clear();
        const ItemDef* def = slot.equips && !slot.empty() ? m_library.item(slot.item) : nullptr;
        if (!def || def->modifiers.empty()) {
            return true;
        }
        for (const AttributeModifier& modifier : def->modifiers) {
            if (attributes) {
                AttributeModifier added = modifier;
                added.source = def->name;
                added.duration = 0.0f;
                slot.modifiers.push_back(attributes->addModifier(std::move(added)));
            }
        }
        return attributes != nullptr;
    }

    void ItemSystem::emit(ItemEvent::Kind kind, Entity entity, const Contents& contents, int slot) {
        if (m_events) {
            m_events->emit(ItemEvent{kind, entity, contents.item, contents.count, slot, contents.instance});
        }
    }

    // All changes end here: what a slot has from now on
    void ItemSystem::put(Registry& registry, Entity entity, int slot, Contents contents) {
        InventorySlot& to = *slotOf(registry, entity, slot);
        if (contents.count <= 0) {
            contents = {};
        }
        Contents before{to.item, to.count, to.instance};
        to.item = contents.item;
        to.count = contents.count;
        to.instance = contents.instance;
        if (!to.equips || (before.item == to.item && before.instance == to.instance)) {
            return;
        }
        if (before.count > 0) {
            emit(ItemEvent::Kind::Unequipped, entity, before, slot);
        }
        if (!wear(registry, entity, to)) {
            registry.get<Inventory>(entity).changed = true;
        }
        if (!to.empty()) {
            emit(ItemEvent::Kind::Equipped, entity, contents, slot);
        }
    }

    // How many of them there is room for. Only counts if not `really`. `first` = the first slot they went to
    int ItemSystem::fill(Registry& registry, Entity entity, std::string_view item, int count, bool really,
                         int& first) const {
        Inventory* inventory = inventoryOf(registry, entity);
        const ItemDef* def = m_library.item(item);
        if (!inventory || !def) {
            return 0;
        }
        int left = std::max(count, 0);
        for (const bool intoEmpty : {false, true}) {
            for (std::size_t i = 0; i < inventory->slots.size() && left > 0; ++i) {
                InventorySlot& slot = inventory->slots[i];
                const bool fits = intoEmpty ? slot.empty() && accepts(slot, item)
                                            : !slot.empty() && slot.item == item && slot.instance.isNull();
                const int added = std::min(left, def->maxStack - (intoEmpty ? 0 : slot.count));
                if (slot.equips || !fits || added <= 0) {
                    continue;
                }
                left -= added;
                first = first < 0 ? static_cast<int>(i) : first;
                if (really) {
                    slot.item = item;
                    slot.count = (intoEmpty ? 0 : slot.count) + added;
                    slot.instance = kNullEntity;
                }
            }
        }
        return std::max(count, 0) - left;
    }

    int ItemSystem::give(Registry& registry, Entity entity, std::string_view item, int count,
                         Entity instance) {
        if (!m_library.item(item)) {
            MGE_LOG_WARN("Gameplay", "ItemSystem::give: there is no item \"", item, "\"");
            return 0;
        }
        int slot = -1;
        int given = 0;
        if (instance.isNull()) {
            given = fill(registry, entity, item, count, true, slot);
        } else if (Inventory* inventory = inventoryOf(registry, entity)) {
            for (std::size_t i = 0; i < inventory->slots.size() && given == 0; ++i) {
                const InventorySlot& to = inventory->slots[i];
                if (to.empty() && !to.equips && accepts(to, item)) {
                    slot = static_cast<int>(i);
                    given = 1;
                    put(registry, entity, slot, {std::string(item), 1, instance});
                }
            }
        }
        if (given > 0) {
            emit(ItemEvent::Kind::Added, entity, {std::string(item), given, instance}, slot);
        }
        return given;
    }

    int ItemSystem::roomFor(Registry& registry, Entity entity, std::string_view item) const {
        int slot = -1;
        return fill(registry, entity, item, kAll, false, slot);
    }

    int ItemSystem::take(Registry& registry, Entity entity, std::string_view item, int count) {
        const Inventory* inventory = inventoryOf(registry, entity);
        int taken = 0;
        for (std::size_t i = inventory ? inventory->slots.size() : 0; i-- > 0 && taken < count;) {
            const InventorySlot& slot = inventory->slots[i];
            if (!slot.equips && !slot.empty() && slot.item == item) {
                taken += discard(registry, entity, static_cast<int>(i), count - taken);
            }
        }
        return taken;
    }

    int ItemSystem::discard(Registry& registry, Entity entity, int slot, int count) {
        const InventorySlot* from = slotOf(registry, entity, slot);
        if (!from || from->empty() || count <= 0) {
            return 0;
        }
        const Contents gone{from->item, std::min(count, from->count), from->instance};
        put(registry, entity, slot, {from->item, from->count - gone.count, from->instance});
        emit(ItemEvent::Kind::Removed, entity, gone, slot);
        return gone.count;
    }

    int ItemSystem::move(Registry& registry, Entity from, int fromSlot, Entity to, int toSlot, int count) {
        const InventorySlot* source = slotOf(registry, from, fromSlot);
        const InventorySlot* target = slotOf(registry, to, toSlot);
        if (!source || !target || source == target || source->empty() || count <= 0 ||
            !accepts(*target, source->item)) {
            return 0;
        }
        const Contents moved{source->item, std::min(count, source->count), source->instance};
        const Contents there{target->item, target->count, target->instance};
        const Contents left{source->item, source->count - moved.count, source->instance};
        const auto tell = [&](const Contents& what, Entity giver, int giverSlot, Entity taker,
                              int takerSlot) {
            if (from != to) {
                emit(ItemEvent::Kind::Removed, giver, what, giverSlot);
                emit(ItemEvent::Kind::Added, taker, what, takerSlot);
            }
        };
        if (there.count <= 0) {
            put(registry, from, fromSlot, left);
            put(registry, to, toSlot, moved);
        } else if (stacksWith(*source, *target)) {
            const int joined = std::min(moved.count, maxStack(moved.item) - there.count);
            if (joined <= 0) {
                return 0;
            }
            put(registry, from, fromSlot, {left.item, source->count - joined, left.instance});
            put(registry, to, toSlot, {there.item, there.count + joined, there.instance});
            tell({moved.item, joined, moved.instance}, from, fromSlot, to, toSlot);
            return joined;
        } else {
            if (left.count > 0 || !accepts(*source, there.item)) {
                return 0;
            }
            put(registry, from, fromSlot, there);
            put(registry, to, toSlot, moved);
            tell(there, to, toSlot, from, fromSlot);
        }
        tell(moved, from, fromSlot, to, toSlot);
        return moved.count;
    }

    int ItemSystem::split(Registry& registry, Entity entity, int slot, int count) {
        const InventorySlot* from = slotOf(registry, entity, slot);
        if (!from || count <= 0 || count >= from->count) {
            return -1;
        }
        const std::vector<InventorySlot>& slots = registry.get<Inventory>(entity).slots;
        for (std::size_t i = 0; i < slots.size(); ++i) {
            const auto to = static_cast<int>(i);
            if (slots[i].empty() && !slots[i].equips && move(registry, entity, slot, to, count) > 0) {
                return to;
            }
        }
        return -1;
    }

    int ItemSystem::equip(Registry& registry, Entity entity, int slot) {
        const InventorySlot* from = slotOf(registry, entity, slot);
        if (!from || from->empty() || from->equips) {
            return -1;
        }
        const std::vector<InventorySlot>& slots = registry.get<Inventory>(entity).slots;
        for (const bool onlyEmpty : {true, false}) {
            for (std::size_t i = 0; i < slots.size(); ++i) {
                const auto to = static_cast<int>(i);
                if (slots[i].equips && (slots[i].empty() || !onlyEmpty) &&
                    move(registry, entity, slot, to) > 0) {
                    return to;
                }
            }
        }
        return -1;
    }

    int ItemSystem::unequip(Registry& registry, Entity entity, int slot) {
        const InventorySlot* from = slotOf(registry, entity, slot);
        if (!from || from->empty() || !from->equips) {
            return -1;
        }
        const std::vector<InventorySlot>& slots = registry.get<Inventory>(entity).slots;
        for (std::size_t i = 0; i < slots.size(); ++i) {
            const auto to = static_cast<int>(i);
            if (slots[i].empty() && !slots[i].equips && move(registry, entity, slot, to) > 0) {
                return to;
            }
        }
        return -1;
    }

    bool ItemSystem::useItem(Registry& registry, AbilitySystem& abilities, Entity entity, int slot,
                             Entity target) {
        const InventorySlot* from = slotOf(registry, entity, slot);
        const ItemDef* def = from && !from->empty() ? m_library.item(from->item) : nullptr;
        if (!def) {
            return false;
        }
        const Contents one{from->item, 1, from->instance};
        bool worked = false;
        for (const std::string& effect : def->useEffects) {
            worked |= abilities.apply(registry, target.isNull() ? entity : target, effect, entity);
        }
        if (worked) {
            emit(ItemEvent::Kind::Used, entity, one, slot);
            if (def->consumed) {
                discard(registry, entity, slot, 1);
            }
        }
        return worked;
    }

    void ItemSystem::sort(Registry& registry, Entity entity) {
        Inventory* inventory = inventoryOf(registry, entity);
        if (!inventory) {
            return;
        }
        std::vector<InventorySlot*> bag;
        std::vector<Contents> all;
        for (InventorySlot& slot : inventory->slots) {
            if (slot.equips || !slot.accepts.empty()) {
                continue;
            }
            bag.push_back(&slot);
            int left = slot.count;
            for (Contents& other : all) {
                if (other.item == slot.item && other.instance.isNull() && slot.instance.isNull()) {
                    const int joined = std::clamp(maxStack(slot.item) - other.count, 0, std::max(left, 0));
                    other.count += joined;
                    left -= joined;
                }
            }
            if (left > 0) {
                all.push_back({slot.item, left, slot.instance});
            }
        }
        const auto key = [this](const Contents& contents) {
            const ItemDef* def = m_library.item(contents.item);
            const std::string_view tag = def && !def->tags.empty() ? def->tags.front() : std::string_view();
            const std::string_view title = def ? def->title : contents.item;
            return std::tuple(!def, tag, title, std::string_view(contents.item), -contents.count);
        };
        std::stable_sort(all.begin(), all.end(),
                         [&key](const Contents& a, const Contents& b) { return key(a) < key(b); });
        for (std::size_t i = 0; i < bag.size(); ++i) {
            Contents contents = i < all.size() ? std::move(all[i]) : Contents{};
            bag[i]->item = std::move(contents.item);
            bag[i]->count = contents.count;
            bag[i]->instance = contents.instance;
        }
    }

    float ItemSystem::weight(Registry& registry, Entity entity) const {
        float all = 0.0f;
        if (const Inventory* inventory = inventoryOf(registry, entity)) {
            for (const InventorySlot& slot : inventory->slots) {
                const ItemDef* def = slot.empty() ? nullptr : m_library.item(slot.item);
                all += def ? def->weight * static_cast<float>(slot.count) : 0.0f;
            }
        }
        return all;
    }

    void ItemSystem::update(Registry& registry) {
        if (m_asset.ready() && m_asset.version() != m_assetVersion) {
            m_assetVersion = m_asset.version();
            use(*m_asset);
        }
        const bool all = std::exchange(m_changed, false);
        registry.each<Inventory>([&](Entity entity, Inventory& inventory) {
            if (!all && !inventory.changed) {
                return;
            }
            inventory.changed = false;
            for (InventorySlot& slot : inventory.slots) {
                inventory.changed |= !wear(registry, entity, slot);
            }
        });
    }

    void addItemSystem(World& world, ItemSystem& system) {
        world.addSystem(SystemPhase::Fixed, "ItemSystem",
                        [&system](World& w, float) { system.update(w.registry()); });
    }

} // namespace mge

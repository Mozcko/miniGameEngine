#pragma once

#include <mge/core/AssetManager.h>
#include <mge/core/ecs/Entity.h>
#include <mge/gameplay/Attributes.h>
#include <mge/gameplay/ItemData.h>

#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

// Inventories (#515): slots with stacks of items, and equipment slots, whose items change the entity's
// Attributes. What the items are is data (ItemData.h). A hero, a chest and a shop are entities with an
// Inventory. Headless.
//
//   ItemSystem items(&app.events());
//   items.use(app.assets().load<ItemLibrary>("game.items.json")); // registerItemLoader first
//   addItemSystem(app.world(), items);                            // Before addAttributeSystem
//
//   Inventory& bag = registry.add<Inventory>(hero);
//   bag.addSlots(20);
//   bag.addEquipment("hand", "weapon");
//   items.give(registry, hero, "potion", 3);
//   items.equip(registry, hero, slot);
//   items.move(registry, chest, 0, hero, 5); // Puts, joins stacks or swaps, as a drag & drop does
namespace mge {

    class AbilitySystem;
    class EventBus;
    class Registry;
    class World;

    struct InventorySlot {
        std::string item; // "" = nothing
        int count = 0;
        // For one that isn't like the others of its name: an entity with its durability, its enchantments…
        // It doesn't stack. The game makes the entity, and destroys it.
        Entity instance{};

        std::string name;    // Of an equipment slot: "head"
        std::string accepts; // A tag that its item must have ("weapon"), "" = anything
        bool equips = false; // The modifiers of its item are on

        std::vector<ModifierId> modifiers{}; // Those, in the Attributes of the entity

        bool empty() const { return count <= 0; }
    };

    // Component
    struct Inventory {
        std::vector<InventorySlot> slots;
        // ItemSystem::update looks at the equipment again. For who changes `slots` without the system
        bool changed = true;

        // They return the place of the (first) new one
        int addSlots(int count, std::string_view accepts = {});
        int addEquipment(std::string_view name, std::string_view accepts = {});
        int find(std::string_view name) const; // An equipment slot, or -1
        // How many there are, as many as ItemSystem::take could take: not those in equipment slots
        int count(std::string_view item) const;
    };

    // On the event bus
    struct ItemEvent {
        enum class Kind : std::uint8_t {
            Added, // Also from another inventory
            Removed,
            Equipped,
            Unequipped,
            Used
        };
        Kind kind = Kind::Added;
        Entity entity{};
        std::string item;
        int count = 1;
        int slot = -1; // Where it is, or was. The first one of several
        Entity instance{};
    };

    // Slots are places in Inventory::slots. Those that don't exist, and entities without an Inventory, are
    // no error: nothing happens.
    class ItemSystem {
    public:
        static constexpr int kAll = std::numeric_limits<int>::max();

        explicit ItemSystem(EventBus* events = nullptr) : m_events(events) {}

        // What there is. Equipment that is on changes along with it: hot reload
        void use(ItemLibrary library);
        void use(Handle<ItemLibrary> library); // From when it's loaded, and again when its file changes
        void add(const ItemLibrary& library);  // On top of it, also when that changes
        const ItemLibrary& library() const { return m_library; }

        // Into stacks that there are, then into empty slots, not equipment ones. Returns how many there was
        // room for. With an `instance` it's one.
        int give(Registry& registry, Entity entity, std::string_view item, int count = 1,
                 Entity instance = kNullEntity);
        int roomFor(Registry& registry, Entity entity, std::string_view item) const; // As many as give could
        // From the last slots first, not equipment ones. Returns how many it had
        int take(Registry& registry, Entity entity, std::string_view item, int count = 1);
        int discard(Registry& registry, Entity entity, int slot, int count = kAll); // How many there were

        // Into an empty slot, onto a stack of the same (as many as fit), or the other way round with
        // something else (only all of it). Returns how many moved, 0 if a slot doesn't accept it.
        int move(Registry& registry, Entity from, int fromSlot, Entity to, int toSlot, int count = kAll);
        int move(Registry& registry, Entity entity, int fromSlot, int toSlot, int count = kAll) {
            return move(registry, entity, fromSlot, entity, toSlot, count);
        }
        // These return the slot it went to, or -1.
        int split(Registry& registry, Entity entity, int slot, int count); // Part of a stack, to an empty one
        // Into the first equipment slot that accepts it, an empty one if there is; what was there comes back
        int equip(Registry& registry, Entity entity, int slot);
        int unequip(Registry& registry, Entity entity, int slot);

        // Puts its effects on `target` (nobody = on whoever uses it), and takes one away if it's `consumed`.
        // False, and nothing is taken, if none of them could be put.
        bool useItem(Registry& registry, AbilitySystem& abilities, Entity entity, int slot,
                     Entity target = kNullEntity);
        // Joins stacks and puts them in order: first tag, title. Not equipment, nor slots for something
        void sort(Registry& registry, Entity entity);
        float weight(Registry& registry, Entity entity) const; // Of everything, also what it wears
        bool accepts(const InventorySlot& slot, std::string_view item) const;

        // New data, and inventories that were changed by hand or loaded. addItemSystem does it.
        void update(Registry& registry);

    private:
        struct Contents {
            std::string item;
            int count = 0;
            Entity instance{};
        };
        void put(Registry& registry, Entity entity, int slot, Contents contents);
        int fill(Registry& registry, Entity entity, std::string_view item, int count, bool really,
                 int& first) const;
        bool wear(Registry& registry, Entity entity, InventorySlot& slot) const;
        int maxStack(std::string_view item) const;
        void emit(ItemEvent::Kind kind, Entity entity, const Contents& contents, int slot);

        EventBus* m_events = nullptr;
        ItemLibrary m_library; // In use, with what was added
        ItemLibrary m_added;
        Handle<ItemLibrary> m_asset;
        std::uint32_t m_assetVersion = 0;
        bool m_changed = false; // The library, since the last update
    };

    // In the Fixed phase. Add it before addAttributeSystem.
    void addItemSystem(World& world, ItemSystem& system);

} // namespace mge

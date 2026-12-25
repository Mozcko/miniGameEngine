#pragma once

#include <mge/core/ecs/Registry.h>

#include <cstddef>
#include <vector>

namespace mge {

    // What a system reads and writes (#496), so that World can run it together with others that don't touch
    // the same. It has to be complete: also what it looks up in other entities with get() or tryGet(), and
    // what it shares with other systems that isn't a component. With what it writes, it can also add and
    // remove components of those types. It can't create or destroy entities.
    //   world.addSystem(SystemPhase::Fixed, "movement", SystemAccess().reads<Velocity>().writes<Transform>(),
    //                   [](World& w, float dt) { ... });
    class SystemAccess {
    public:
        template <typename... Ts> SystemAccess& reads() {
            (add<Ts>(m_reads), ...);
            return *this;
        }
        template <typename... Ts> SystemAccess& writes() {
            (add<Ts>(m_writes), ...);
            return *this;
        }
        // Components registered at run time
        SystemAccess& readsRuntime(ComponentTypeId type);
        SystemAccess& writesRuntime(ComponentTypeId type);
        // Any other object, by its address: a CollisionWorld, a list that the game fills...
        SystemAccess& readsShared(const void* object);
        SystemAccess& writesShared(const void* object);

        // One of them writes what the other one reads or writes
        bool conflictsWith(const SystemAccess& other) const;

    private:
        friend class Registry;
        friend class World;

        enum class Kind {
            Component,
            RuntimeComponent,
            Shared
        };
        struct Item {
            Kind kind;
            std::size_t id; // Or the address
        };
        using Items = std::vector<Item>;

        template <typename T> void add(Items& items) {
            items.push_back({Kind::Component, ecs_detail::typeId<T>()});
            m_createPools.push_back([](Registry& registry) { registry.pool<T>(); });
        }
        static bool contains(const Items& items, const Item& item);
        bool allows(Kind kind, std::size_t id, bool write) const;

        Items m_reads, m_writes;
        // The first use of a type adds its pool to the registry, and others may be looking there
        std::vector<void (*)(Registry&)> m_createPools;
    };
}

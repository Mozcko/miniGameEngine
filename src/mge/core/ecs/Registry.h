#pragma once

#include <mge/core/Log.h>
#include <mge/core/ScratchVector.h>
#include <mge/core/ecs/Entity.h>
#include <mge/core/ecs/PoolGroup.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace mge {

    class Registry;
    class SystemAccess;

    namespace ecs_detail {
        // The system that this thread is running, if it has declared what it uses (#496): Debug builds check
        // that it uses nothing else
        struct RunningSystem {
            const Registry* registry = nullptr;
            const SystemAccess* access = nullptr;
        };
        inline thread_local RunningSystem runningSystem;

        template <typename T> class Pool : public PoolBase {
        public:
            template <typename... Args> T& emplace(Entity entity, Args&&... args) {
                if (contains(entity.index)) {
                    // Replace existing component
                    T& existing = m_data[m_sparse[entity.index]];
                    existing = T{std::forward<Args>(args)...};
                    return existing;
                }
                if (m_group) m_group->beforeChange();
                if (entity.index >= m_sparse.size()) m_sparse.resize(entity.index + 1, kAbsent);
                m_sparse[entity.index] = static_cast<std::uint32_t>(m_dense.size());
                m_dense.push_back(entity);
                m_data.push_back(T{std::forward<Args>(args)...});
                if (!m_group) return m_data.back();
                m_group->added(entity.index);
                return get(entity.index);
            }

            void remove(std::uint32_t index) override {
                if (!contains(index)) return;
                if (m_group) {
                    m_group->beforeChange();
                    m_group->removing(index);
                }
                // Swap-and-pop: the last element fills the gap (arrays remain contiguous)
                const std::uint32_t position = m_sparse[index];
                const std::uint32_t last = static_cast<std::uint32_t>(m_dense.size() - 1);
                if (position != last) {
                    m_dense[position] = m_dense[last];
                    m_data[position] = std::move(m_data[last]);
                    m_sparse[m_dense[position].index] = position;
                }
                m_dense.pop_back();
                m_data.pop_back();
                m_sparse[index] = kAbsent;
            }

            T& get(std::uint32_t index) { return m_data[m_sparse[index]]; }
            const T& get(std::uint32_t index) const { return m_data[m_sparse[index]]; }
            T* data() { return m_data.data(); } // In the order of entities()

        private:
            void swapData(std::uint32_t a, std::uint32_t b) override {
                using std::swap;
                swap(m_data[a], m_data[b]);
            }

            std::vector<T> m_data;
        };

        // Type-erased sparse-set storage for runtime components.
        // Keeps aligned memory in fixed-size pages (kPageSize) that are never moved or freed
        // until the pool is destroyed: pointers survive additions (addRaw), whereas removals
        // use swap-and-pop (invalidating the removed pointer and the last element moved into its slot).
        // In a group, entering and leaving it also exchanges two elements.
        class RawPool : public PoolBase {
        public:
            static constexpr std::size_t kPageSize = 64;

            RawPool(std::size_t elementSize, std::size_t elementAlign)
                : m_elementSize(elementSize),
                  m_elementAlign(elementAlign > 0 ? elementAlign : alignof(std::max_align_t)),
                  m_stride(calculateStride(elementSize, m_elementAlign)) {}

            ~RawPool() override { deallocate(); }

            RawPool(const RawPool&) = delete;
            RawPool& operator=(const RawPool&) = delete;

            RawPool(RawPool&& other) noexcept
                : m_elementSize(other.m_elementSize), m_elementAlign(other.m_elementAlign),
                  m_stride(other.m_stride), m_pages(std::move(other.m_pages)) {
                m_sparse = std::move(other.m_sparse);
                m_dense = std::move(other.m_dense);
                other.m_pages.clear();
            }

            RawPool& operator=(RawPool&& other) noexcept {
                if (this != &other) {
                    deallocate();
                    m_sparse = std::move(other.m_sparse);
                    m_dense = std::move(other.m_dense);
                    m_elementSize = other.m_elementSize;
                    m_elementAlign = other.m_elementAlign;
                    m_stride = other.m_stride;
                    m_pages = std::move(other.m_pages);
                    other.m_pages.clear();
                }
                return *this;
            }

            void* emplace(Entity entity) {
                if (contains(entity.index)) {
                    void* ptr = slotPtr(m_sparse[entity.index]);
                    if (m_elementSize > 0) std::memset(ptr, 0, m_elementSize);
                    return ptr;
                }
                if (entity.index >= m_sparse.size()) {
                    m_sparse.resize(entity.index + 1, kAbsent);
                }
                if (m_group) m_group->beforeChange();
                const std::size_t pos = m_dense.size();
                const std::size_t pageIndex = pos / kPageSize;
                if (pageIndex >= m_pages.size()) {
                    // Geometric growth before operator new to avoid O(n^2) reallocations and leaks
                    if (m_pages.size() == m_pages.capacity()) {
                        m_pages.reserve(m_pages.empty() ? 8 : m_pages.capacity() * 2);
                    }
                    auto* page = static_cast<std::byte*>(
                        ::operator new(kPageSize * m_stride, std::align_val_t{m_elementAlign}));
                    m_pages.push_back(page);
                }
                m_dense.push_back(entity);
                m_sparse[entity.index] = static_cast<std::uint32_t>(pos);
                void* ptr = slotPtr(pos);
                if (m_elementSize > 0) std::memset(ptr, 0, m_elementSize);
                if (!m_group) return ptr;
                m_group->added(entity.index);
                return get(entity.index);
            }

            void remove(std::uint32_t index) override {
                if (!contains(index)) return;
                if (m_group) {
                    m_group->beforeChange();
                    m_group->removing(index);
                }
                const std::uint32_t position = m_sparse[index];
                const std::uint32_t last = static_cast<std::uint32_t>(m_dense.size() - 1);
                if (position != last) {
                    m_dense[position] = m_dense[last];
                    if (m_elementSize > 0) {
                        std::memcpy(slotPtr(position), slotPtr(last), m_elementSize);
                    }
                    m_sparse[m_dense[position].index] = position;
                }
                m_dense.pop_back();
                m_sparse[index] = kAbsent;
            }

            void* get(std::uint32_t index) { return slotPtr(m_sparse[index]); }

            const void* get(std::uint32_t index) const { return slotPtr(m_sparse[index]); }

            // Returns nullptr if absent; avoids a double lookup in m_sparse during eachRaw.
            void* tryGetRaw(std::uint32_t index) {
                if (index >= m_sparse.size()) return nullptr;
                const std::uint32_t pos = m_sparse[index];
                return pos != kAbsent ? slotPtr(pos) : nullptr;
            }

            // The component at a place of entities()
            void* at(std::size_t position) { return slotPtr(position); }

            std::size_t elementSize() const { return m_elementSize; }
            std::size_t elementAlign() const { return m_elementAlign; }
            std::size_t stride() const { return m_stride; }

        private:
            void swapData(std::uint32_t a, std::uint32_t b) override {
                std::swap_ranges(slotPtr(a), slotPtr(a) + m_elementSize, slotPtr(b));
            }

            static std::size_t calculateStride(std::size_t size, std::size_t align) {
                const std::size_t aligned = (size + align - 1) & ~(align - 1);
                return std::max<std::size_t>(aligned > 0 ? aligned : align, 1);
            }

            std::byte* slotPtr(std::size_t denseIndex) const {
                return m_pages[denseIndex / kPageSize] + (denseIndex % kPageSize) * m_stride;
            }

            void deallocate() {
                for (std::byte* page : m_pages) {
                    ::operator delete(page, std::align_val_t{m_elementAlign});
                }
                m_pages.clear();
            }

            std::size_t m_elementSize = 0;
            std::size_t m_elementAlign = 1;
            std::size_t m_stride = 0;
            std::vector<std::byte*> m_pages;
        };

        // Unique ID per component type (0, 1, 2...), assigned the first time the type is used
        inline std::size_t nextTypeId() {
            static std::atomic<std::size_t> counter{0};
            return counter++;
        }
        template <typename T> std::size_t typeId() {
            static const std::size_t kId = nextTypeId();
            return kId;
        }
    }

    using ComponentTypeId = std::size_t;
    inline constexpr ComponentTypeId kInvalidComponentType = std::numeric_limits<ComponentTypeId>::max();

    struct RuntimeComponentInfo {
        std::string name;
        std::size_t size = 0;
        std::size_t align = 1;
    };

    template <typename... Ts> class View;

    // Entity and component registry (lightweight ECS). Any movable type can be a component.
    // Not thread-safe, except for systems that declare what they use (SystemAccess). Do not add or remove
    // components of the types being iterated inside an each(): use a deferred list instead.
    class Registry {
    public:
        Entity create();
        // Destroys the entity and all of its components. Ignores invalid handles.
        void destroy(Entity entity);
        bool valid(Entity entity) const;
        std::size_t aliveCount() const { return m_alive; }
        // Every alive entity, sorted by index (O(capacity); for tools and inspection, not per-frame code)
        std::vector<Entity> aliveEntities() const;

        template <typename T, typename... Args> T& add(Entity entity, Args&&... args) {
            MGE_ASSERT(valid(entity), "add() called on an invalid entity");
            MGE_ASSERT(canChange<T>(), kUndeclaredWrite);
            ecs_detail::Pool<T>& components = pool<T>();
            MGE_ASSERT(components.contains(entity.index) || canReorder(components), kUndeclaredGroup);
            return components.emplace(entity, std::forward<Args>(args)...);
        }

        template <typename T> bool has(Entity entity) const {
            const auto* p = findPool<T>();
            return valid(entity) && p && p->contains(entity.index);
        }

        template <typename T> T& get(Entity entity) {
            MGE_ASSERT(has<T>(entity), "get() called for a component the entity does not have");
            return pool<T>().get(entity.index);
        }

        // nullptr if the entity is invalid or does not have the component
        template <typename T> T* tryGet(Entity entity) {
            return has<T>(entity) ? &pool<T>().get(entity.index) : nullptr;
        }

        template <typename T> void remove(Entity entity) {
            MGE_ASSERT(canChange<T>(), kUndeclaredWrite);
            if (!valid(entity)) return;
            auto* p = findPool<T>();
            if (!p || !p->contains(entity.index)) return;
            MGE_ASSERT(canReorder(*p), kUndeclaredGroup);
            p->remove(entity.index);
        }

        template <typename T> std::size_t count() const {
            const auto* p = findPool<T>();
            return p ? p->size() : 0;
        }

        // Entities that have ALL components Ts
        template <typename... Ts> View<Ts...> view();

        // Shortcut: registry.each<A, B>([](Entity e, A& a, B& b) { ... });
        template <typename... Ts, typename Fn> void each(Fn&& fn);

        // Keeps the entities that have all of Ts together, in the same order in the storage of each type
        // (#502). each<Ts...>, with the types in any order, is then a walk through arrays, several times as
        // fast; the other queries work as before. For the few sets of components that a game visits most:
        // adding or removing any of Ts costs a little more. Call it once, at the start. A type can be in one
        // group: false, and an error in the log, if one of them is in another already. While it exists,
        // adding one of Ts to an entity may move those of another entity (a reference to one is valid only
        // until the next add or remove of any of Ts), and a system with a SystemAccess that adds or removes
        // one of them has to declare that it writes all.
        template <typename... Ts> bool group();
        // Entities in the group of exactly Ts, 0 if there is none
        template <typename... Ts> std::size_t groupSize() const;

        // --- Runtime components (C, Python, etc.) ---
        // Pointers returned by addRaw(), getRaw(), and eachRaw() remain valid when adding
        // components (pages are never relocated). Removing a component (removeRaw) or destroying
        // an entity (destroy) performs swap-and-pop and invalidates pointers to that component and
        // to the one that was last in its pool. Those of components in a group (groupRaw) are valid until a
        // component of the group is added to an entity that doesn't have it, or removed.
        bool isValidRuntimeComponent(ComponentTypeId type) const {
            return type < m_rawPools.size() && m_rawPools[type] != nullptr;
        }
        ComponentTypeId registerRuntimeComponent(std::string name, std::size_t size, std::size_t align);
        // kInvalidComponentType if no runtime component has this name
        ComponentTypeId findRuntimeComponent(std::string_view name) const;
        const RuntimeComponentInfo* runtimeComponentInfo(ComponentTypeId type) const;
        void* addRaw(Entity entity, ComponentTypeId type);
        void* getRaw(Entity entity, ComponentTypeId type);
        const void* getRaw(Entity entity, ComponentTypeId type) const;
        bool hasRaw(Entity entity, ComponentTypeId type) const;
        bool removeRaw(Entity entity, ComponentTypeId type);

        void eachRaw(const ComponentTypeId* types, std::size_t typeCount,
                     const std::function<void(Entity, void**)>& callback);

        template <typename Container, typename Fn> void eachRaw(const Container& types, Fn&& callback) {
            eachRaw(types.data(), types.size(), std::forward<Fn>(callback));
        }

        // group() for runtime components
        bool groupRaw(const ComponentTypeId* types, std::size_t typeCount);

    private:
        template <typename... Ts> friend class View;
        friend class SystemAccess;

        // For MGE_ASSERT: whether the system that this thread is running, if any, has declared it
        static constexpr const char* kUndeclaredUse =
            "A system uses a component that isn't in its SystemAccess";
        static constexpr const char* kUndeclaredWrite =
            "A system adds or removes a component that its SystemAccess doesn't write";
        static constexpr const char* kUndeclaredEntities =
            "A system with a SystemAccess can't create or destroy entities, nor register components";
        static constexpr const char* kUndeclaredGroup = "A system adds or removes a component of a group: "
                                                        "its SystemAccess has to write all of the group's";
        bool isUnrestricted() const { return ecs_detail::runningSystem.registry != this; }
        template <typename T> bool canUse() const {
            return isUnrestricted() || isDeclared(ecs_detail::typeId<T>(), false);
        }
        template <typename T> bool canChange() const {
            return isUnrestricted() || isDeclared(ecs_detail::typeId<T>(), true);
        }
        bool canReorder(const ecs_detail::PoolBase& pool) const;
        static bool isDeclared(std::size_t type, bool write);
        static bool isDeclaredRuntime(ComponentTypeId type, bool write);

        template <typename T> ecs_detail::Pool<T>& pool() {
            MGE_ASSERT(canUse<T>(), kUndeclaredUse);
            const std::size_t id = ecs_detail::typeId<T>();
            if (id >= m_pools.size()) m_pools.resize(id + 1);
            if (!m_pools[id]) m_pools[id] = std::make_unique<ecs_detail::Pool<T>>();
            return static_cast<ecs_detail::Pool<T>&>(*m_pools[id]);
        }

        template <typename T> const ecs_detail::Pool<T>* findPool() const {
            MGE_ASSERT(canUse<T>(), kUndeclaredUse);
            const std::size_t id = ecs_detail::typeId<T>();
            if (id >= m_pools.size() || !m_pools[id]) return nullptr;
            return static_cast<const ecs_detail::Pool<T>*>(m_pools[id].get());
        }

        template <typename T> ecs_detail::Pool<T>* findPool() {
            return const_cast<ecs_detail::Pool<T>*>(std::as_const(*this).findPool<T>());
        }

        bool makeGroup(std::vector<ecs_detail::PoolGroup::Member> members, bool runtime);
        // The group of exactly these pools, nullptr if there is none
        static const ecs_detail::PoolGroup* groupOf(std::initializer_list<const ecs_detail::PoolBase*> pools);

        std::vector<std::uint32_t> m_generations; // Current generation of each index
        std::vector<std::uint32_t> m_freeIndices; // Free indices available for reuse
        std::size_t m_alive = 0;
        std::vector<std::unique_ptr<ecs_detail::PoolGroup>> m_groups;
        std::vector<std::unique_ptr<ecs_detail::PoolBase>> m_pools;   // Indexed by typeId
        std::vector<std::unique_ptr<ecs_detail::RawPool>> m_rawPools; // Indexed by ComponentTypeId
        std::unordered_map<std::string, ComponentTypeId> m_runtimeComponentNames;
        std::vector<RuntimeComponentInfo> m_runtimeComponents;
    };

    // View over entities that have all components Ts. Iterates the smallest pool
    // and checks the rest, so cost is proportional to the least common component. If the components are a
    // group (Registry::group) it goes through their arrays instead.
    template <typename... Ts> class View {
    public:
        explicit View(Registry& registry) : m_registry(registry) {}

        template <typename Fn> void each(Fn&& fn) {
            const ecs_detail::PoolBase* smallest = smallestPool();
            if (!smallest || smallest->size() == 0) return; // Some type has no components yet
            if constexpr (sizeof...(Ts) > 1) {
                if (smallest->group()) {
                    if (const auto* group = Registry::groupOf({m_registry.findPool<Ts>()...})) {
                        eachInGroup(*group, fn);
                        return;
                    }
                }
            }
            // Copy the entity list: the callback may add/remove components or destroy
            // entities without invalidating the iterator or visiting entities created during this pass.
            ScratchVector<Entity> entities;
            *entities = smallest->entities();
            visit(*entities, 0, fn);
        }

        std::size_t count() {
            std::size_t n = 0;
            each([&n](Entity, Ts&...) { n++; });
            return n;
        }

    private:
        template <typename Fn> void eachInGroup(const ecs_detail::PoolGroup& group, Fn& fn) {
            ecs_detail::GroupWalk walk(group);
            const Entity* const entities = group.members().front().pool->entities().data();
            const std::size_t size = group.size();
            const std::tuple<Ts*...> data(m_registry.findPool<Ts>()->data()...);
            for (std::size_t i = 0; i < size; ++i) {
                const Entity entity = entities[i];
                fn(entity, std::get<Ts*>(data)[i]...);
                if (walk.changed()) { // The arrays may be elsewhere now, and in another order
                    visit(walk.entities(), i + 1, fn);
                    return;
                }
            }
        }

        template <typename Fn> void visit(const std::vector<Entity>& entities, std::size_t first, Fn& fn) {
            for (std::size_t i = first; i < entities.size(); ++i) {
                const Entity entity = entities[i];
                if (!m_registry.valid(entity)) {
                    continue;
                }
                // Re-fetch pools in case a pool was created or resized during iteration
                auto pools = std::make_tuple(m_registry.findPool<Ts>()...);
                if ((std::get<ecs_detail::Pool<Ts>*>(pools) && ...) &&
                    (std::get<ecs_detail::Pool<Ts>*>(pools)->contains(entity.index) && ...)) {
                    fn(entity, std::get<ecs_detail::Pool<Ts>*>(pools)->get(entity.index)...);
                }
            }
        }

        const ecs_detail::PoolBase* smallestPool() const {
            const ecs_detail::PoolBase* pools[] = {m_registry.findPool<Ts>()...};
            const ecs_detail::PoolBase* best = nullptr;
            for (const auto* p : pools) {
                if (!p) return nullptr;
                if (!best || p->size() < best->size()) best = p;
            }
            return best;
        }

        Registry& m_registry;
    };

    template <typename... Ts> View<Ts...> Registry::view() {
        return View<Ts...>(*this);
    }

    template <typename... Ts> bool Registry::group() {
        static_assert(sizeof...(Ts) > 1, "A group has two or more component types");
        return makeGroup({{&pool<Ts>(), ecs_detail::typeId<Ts>()}...}, false);
    }

    template <typename... Ts> std::size_t Registry::groupSize() const {
        const ecs_detail::PoolGroup* group = groupOf({findPool<Ts>()...});
        return group ? group->size() : 0;
    }

    template <typename... Ts, typename Fn> void Registry::each(Fn&& fn) {
        view<Ts...>().each(std::forward<Fn>(fn));
    }
}

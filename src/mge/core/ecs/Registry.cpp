#include <mge/core/ecs/Registry.h>

#include <mge/core/Log.h>
#include <mge/core/ecs/SystemAccess.h>

namespace mge {

    namespace {
        constexpr std::size_t kMaxRuntimeComponentSize = 1024u * 1024u;
        constexpr std::size_t kMaxRuntimeComponentAlign = 4096u;
    } // namespace

    bool Registry::isDeclared(std::size_t type, bool write) {
        return ecs_detail::runningSystem.access->allows(SystemAccess::Kind::Component, type, write);
    }

    bool Registry::isDeclaredRuntime(ComponentTypeId type, bool write) {
        return ecs_detail::runningSystem.access->allows(SystemAccess::Kind::RuntimeComponent, type, write);
    }

    Entity Registry::create() {
        MGE_ASSERT(isUnrestricted(), kUndeclaredEntities);
        Entity entity;
        if (!m_freeIndices.empty()) {
            entity.index = m_freeIndices.back();
            m_freeIndices.pop_back();
        } else {
            entity.index = static_cast<std::uint32_t>(m_generations.size());
            m_generations.push_back(0);
        }
        entity.generation = m_generations[entity.index];
        m_alive++;
        return entity;
    }

    void Registry::destroy(Entity entity) {
        MGE_ASSERT(isUnrestricted(), kUndeclaredEntities);
        if (!valid(entity)) return;
        for (auto& pool : m_pools) {
            if (pool) pool->remove(entity.index);
        }
        for (auto& rawPool : m_rawPools) {
            if (rawPool) rawPool->remove(entity.index);
        }
        // The new generation invalidates all stale handles for this index
        m_generations[entity.index]++;
        m_freeIndices.push_back(entity.index);
        m_alive--;
    }

    bool Registry::valid(Entity entity) const {
        return entity.index < m_generations.size() && m_generations[entity.index] == entity.generation;
    }

    std::vector<Entity> Registry::aliveEntities() const {
        std::vector<bool> free(m_generations.size(), false);
        for (const std::uint32_t index : m_freeIndices) free[index] = true;
        std::vector<Entity> entities;
        entities.reserve(m_alive);
        for (std::uint32_t i = 0; i < m_generations.size(); ++i)
            if (!free[i]) entities.push_back(Entity{i, m_generations[i]});
        return entities;
    }

    ComponentTypeId Registry::findRuntimeComponent(std::string_view name) const {
        const auto it = m_runtimeComponentNames.find(std::string(name));
        return it == m_runtimeComponentNames.end() ? kInvalidComponentType : it->second;
    }

    const RuntimeComponentInfo* Registry::runtimeComponentInfo(ComponentTypeId type) const {
        return type < m_runtimeComponents.size() ? &m_runtimeComponents[type] : nullptr;
    }

    ComponentTypeId Registry::registerRuntimeComponent(std::string name, std::size_t size,
                                                       std::size_t align) {
        MGE_ASSERT(isUnrestricted(), kUndeclaredEntities);
        if (name.empty()) {
            MGE_LOG_ERROR("Ecs", "registerRuntimeComponent: component name cannot be empty");
            return kInvalidComponentType;
        }
        const std::size_t actualAlign = align == 0 ? alignof(std::max_align_t) : align;
        if ((actualAlign & (actualAlign - 1)) != 0 || actualAlign > kMaxRuntimeComponentAlign) {
            MGE_LOG_ERROR("Ecs", "registerRuntimeComponent('", name, "'): invalid alignment ", align,
                          " (must be a power of 2 and <= ", kMaxRuntimeComponentAlign, ")");
            return kInvalidComponentType;
        }
        if (size >= kMaxRuntimeComponentSize) {
            MGE_LOG_ERROR("Ecs", "registerRuntimeComponent('", name, "'): invalid size ", size,
                          " (must be < ", kMaxRuntimeComponentSize, ")");
            return kInvalidComponentType;
        }

        auto it = m_runtimeComponentNames.find(name);
        if (it != m_runtimeComponentNames.end()) {
            const ComponentTypeId existingId = it->second;
            const auto& existingPool = m_rawPools[existingId];
            if (existingPool->elementSize() == size && existingPool->elementAlign() == actualAlign) {
                return existingId;
            }
            MGE_LOG_ERROR("Ecs", "registerRuntimeComponent('", name,
                          "'): layout conflict (registered size=", existingPool->elementSize(),
                          " align=", existingPool->elementAlign(), ", requested size=", size,
                          " align=", actualAlign, ")");
            return kInvalidComponentType;
        }
        const ComponentTypeId id = m_rawPools.size();
        m_rawPools.push_back(std::make_unique<ecs_detail::RawPool>(size, actualAlign));
        m_runtimeComponents.push_back(RuntimeComponentInfo{name, size, actualAlign});
        m_runtimeComponentNames.emplace(std::move(name), id);
        return id;
    }

    void* Registry::addRaw(Entity entity, ComponentTypeId type) {
        if (!valid(entity) || !isValidRuntimeComponent(type)) {
            return nullptr;
        }
        MGE_ASSERT(isUnrestricted() || isDeclaredRuntime(type, true), kUndeclaredWrite);
        return m_rawPools[type]->emplace(entity);
    }

    void* Registry::getRaw(Entity entity, ComponentTypeId type) {
        if (!hasRaw(entity, type)) {
            return nullptr;
        }
        return m_rawPools[type]->get(entity.index);
    }

    const void* Registry::getRaw(Entity entity, ComponentTypeId type) const {
        if (!hasRaw(entity, type)) {
            return nullptr;
        }
        return m_rawPools[type]->get(entity.index);
    }

    bool Registry::hasRaw(Entity entity, ComponentTypeId type) const {
        if (!valid(entity) || !isValidRuntimeComponent(type)) return false;
        MGE_ASSERT(isUnrestricted() || isDeclaredRuntime(type, false), kUndeclaredUse);
        return m_rawPools[type]->contains(entity.index);
    }

    bool Registry::removeRaw(Entity entity, ComponentTypeId type) {
        if (!hasRaw(entity, type)) return false;
        MGE_ASSERT(isUnrestricted() || isDeclaredRuntime(type, true), kUndeclaredWrite);
        m_rawPools[type]->remove(entity.index);
        return true;
    }

    void Registry::eachRaw(const ComponentTypeId* types, std::size_t typeCount,
                           const std::function<void(Entity, void**)>& callback) {
        if (typeCount == 0 || !types || !callback) return;

        constexpr std::size_t kStackCap = 8;
        ecs_detail::RawPool* stackPools[kStackCap];
        std::vector<ecs_detail::RawPool*> heapPools;
        ecs_detail::RawPool** pools = stackPools;
        if (typeCount > kStackCap) {
            heapPools.resize(typeCount);
            pools = heapPools.data();
        }

        const ecs_detail::RawPool* smallest = nullptr;
        for (std::size_t i = 0; i < typeCount; ++i) {
            const ComponentTypeId id = types[i];
            if (!isValidRuntimeComponent(id)) return;
            MGE_ASSERT(isUnrestricted() || isDeclaredRuntime(id, false), kUndeclaredUse);
            auto* p = m_rawPools[id].get();
            pools[i] = p;
            if (!smallest || p->size() < smallest->size()) {
                smallest = p;
            }
        }
        if (!smallest || smallest->size() == 0) return;

        // Copy entities before iterating to tolerate structural additions/removals during the callback
        ScratchVector<Entity> entities;
        *entities = smallest->entities();
        void* stackPtrs[kStackCap];
        std::vector<void*> heapPtrs;
        void** ptrs = stackPtrs;
        if (typeCount > kStackCap) {
            heapPtrs.resize(typeCount);
            ptrs = heapPtrs.data();
        }

        for (Entity entity : *entities) {
            if (!valid(entity)) {
                continue;
            }
            bool hasAll = true;
            for (std::size_t i = 0; i < typeCount; ++i) {
                void* ptr = pools[i]->tryGetRaw(entity.index);
                if (!ptr) {
                    hasAll = false;
                    break;
                }
                ptrs[i] = ptr;
            }
            if (!hasAll) {
                continue;
            }
            callback(entity, ptrs);
        }
    }
}

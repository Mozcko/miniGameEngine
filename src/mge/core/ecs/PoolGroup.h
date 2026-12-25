#pragma once

#include <mge/core/ScratchVector.h>
#include <mge/core/ecs/Entity.h>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

// Internal: the untyped side of the Registry's component pools and of their groups (#502)
namespace mge::ecs_detail {

    class PoolGroup;

    // Sparse-set storage for a component type:
    //   sparse[entity.index] -> position in dense arrays (or kAbsent)
    //   dense[i] = owning entity, data[i] = component
    // Iteration traverses contiguous arrays; add/remove/lookup is O(1).
    class PoolBase {
    public:
        virtual ~PoolBase() = default;
        virtual void remove(std::uint32_t index) = 0;
        // Exchanges the places of two components
        void swapPositions(std::uint32_t a, std::uint32_t b);
        bool contains(std::uint32_t index) const {
            return index < m_sparse.size() && m_sparse[index] != kAbsent;
        }
        std::uint32_t position(std::uint32_t index) const { return m_sparse[index]; }
        std::size_t size() const { return m_dense.size(); }
        const std::vector<Entity>& entities() const { return m_dense; }
        // The group that decides the order of this pool; nullptr: none
        const PoolGroup* group() const { return m_group; }

    protected:
        static constexpr std::uint32_t kAbsent = 0xFFFFFFFFu;
        virtual void swapData(std::uint32_t a, std::uint32_t b) = 0;

        std::vector<std::uint32_t> m_sparse;
        std::vector<Entity> m_dense;
        PoolGroup* m_group = nullptr;

    private:
        friend class PoolGroup;
    };

    // Two or more pools that keep the entities that are in all of them at the front, in the same order: to
    // visit those entities is to walk the first size() places of each. A pool can be in one group.
    class PoolGroup {
    public:
        struct Member {
            PoolBase* pool;
            std::size_t type; // Id of the component
        };

        // The pools must not be in another group
        PoolGroup(std::vector<Member> members, bool runtime);

        const std::vector<Member>& members() const { return m_members; }
        bool isRuntime() const { return m_runtime; } // Components registered at run time
        std::uint32_t size() const { return m_size; }

        // The pools call these: before anything moves, after a component is added, before one is removed
        void beforeChange();
        void added(std::uint32_t index);
        void removing(std::uint32_t index);

    private:
        void swapInAll(std::uint32_t index, std::uint32_t position);

        std::vector<Member> m_members;
        std::uint32_t m_size = 0;
        bool m_runtime = false;
    };

    // An iteration over a group on this thread. Like that of a view it may add and remove components and
    // destroy entities: before the first such change the entities still to visit are copied, and the caller
    // goes on with them one by one. Changes come from this thread: a system that makes them runs with no
    // other that uses these components.
    class GroupWalk {
    public:
        explicit GroupWalk(const PoolGroup& group) : m_group(group), m_outer(s_innermost) {
            s_innermost = this;
        }
        ~GroupWalk() { s_innermost = m_outer; }
        GroupWalk(const GroupWalk&) = delete;
        GroupWalk& operator=(const GroupWalk&) = delete;

        bool changed() const { return m_changed; }
        // After a change: the group's entities before it
        const std::vector<Entity>& entities() { return *m_entities; }

    private:
        friend class PoolGroup;
        static inline thread_local GroupWalk* s_innermost = nullptr;

        const PoolGroup& m_group;
        GroupWalk* m_outer;
        ScratchVector<Entity> m_entities;
        bool m_changed = false;
    };
}

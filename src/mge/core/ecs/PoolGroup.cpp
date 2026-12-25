#include <mge/core/ecs/PoolGroup.h>

#include <algorithm>
#include <utility>

namespace mge::ecs_detail {

    void PoolBase::swapPositions(std::uint32_t a, std::uint32_t b) {
        if (a == b) return;
        swapData(a, b);
        std::swap(m_dense[a], m_dense[b]);
        m_sparse[m_dense[a].index] = a;
        m_sparse[m_dense[b].index] = b;
    }

    PoolGroup::PoolGroup(std::vector<Member> members, bool runtime)
        : m_members(std::move(members)), m_runtime(runtime) {
        const PoolBase* smallest = m_members.front().pool;
        for (const Member& member : m_members) {
            member.pool->m_group = this;
            if (member.pool->size() < smallest->size()) smallest = member.pool;
        }
        // Each entity that enters changes places with one that has been looked at already
        for (std::size_t i = 0; i < smallest->size(); ++i) added(smallest->entities()[i].index);
    }

    void PoolGroup::beforeChange() {
        for (GroupWalk* walk = GroupWalk::s_innermost; walk; walk = walk->m_outer) {
            if (&walk->m_group != this || walk->m_changed) continue;
            const std::vector<Entity>& entities = m_members.front().pool->entities();
            walk->m_entities->assign(entities.begin(), entities.begin() + m_size);
            walk->m_changed = true;
        }
    }

    void PoolGroup::added(std::uint32_t index) {
        const bool inAll = std::all_of(m_members.begin(), m_members.end(), [index](const Member& member) {
            return member.pool->contains(index);
        });
        if (inAll) swapInAll(index, m_size++);
    }

    void PoolGroup::removing(std::uint32_t index) {
        // Only the entities in the group have the same position, below its size, in every pool
        if (m_members.front().pool->contains(index) && m_members.front().pool->position(index) < m_size)
            swapInAll(index, --m_size);
    }

    void PoolGroup::swapInAll(std::uint32_t index, std::uint32_t position) {
        for (const Member& member : m_members)
            member.pool->swapPositions(member.pool->position(index), position);
    }
}

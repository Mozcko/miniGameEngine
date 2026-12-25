#include <mge/physics/SleepingBodies.h>

#include <algorithm>
#include <cmath>

namespace mge {

    namespace {

        // The blocks around each body are looked at once every so many steps
        constexpr std::uint32_t kBlockTurns = 16;
        // Blocks this near a body count as touching it (m)
        constexpr float kNear = 0.03f;
        // More blocks than this around a body aren't watched
        constexpr float kMaxBlocks = 4096.0f;
        // Bodies whose bounds take more cells than this don't go into the hash
        constexpr float kMaxHashCells = 64.0f;
        // A support that doesn't rotate, and is never quite still, may move this much (m)
        constexpr float kSupportMoves = 0.005f;

        bool precedes(Entity a, Entity b) {
            return a.index != b.index ? a.index < b.index : a.generation < b.generation;
        }

        // Which of the blocks that touch the box are solid, as a hash. 0 if there are too many.
        std::uint32_t solidBlocks(const SolidQuery& voxels, const Aabb& box) {
            const glm::vec3 low = glm::floor(box.min - kNear);
            const glm::vec3 high = glm::floor(box.max + kNear);
            const glm::vec3 size = high - low + 1.0f;
            if (!voxels || !(size.x * size.y * size.z <= kMaxBlocks)) {
                return 0;
            }
            std::uint32_t hash = 2166136261u;
            const glm::ivec3 first(low);
            const glm::ivec3 last(high);
            for (int y = first.y; y <= last.y; ++y) {
                for (int z = first.z; z <= last.z; ++z) {
                    for (int x = first.x; x <= last.x; ++x) {
                        hash = (hash ^ (voxels(glm::ivec3(x, y, z)) ? 1u : 0u)) * 16777619u;
                    }
                }
            }
            return hash;
        }

        bool isStill(const RigidBody& body) {
            return body.velocity == glm::vec3(0.0f) && body.angularVelocity == glm::vec3(0.0f);
        }

    } // namespace

    void SleepingBodies::update(std::vector<PhysicsWorld::BodyEntry>& bodies, const PhysicsSettings& settings,
                                const SolidQuery& voxels) {
        const bool changed = settings.sleepVelocity <= 0.0f || settings.gravity != m_gravity;
        m_gravity = settings.gravity;
        m_turn = (m_turn + 1) % kBlockTurns;

        // Both lists are sorted by entity
        std::size_t next = 0;
        for (std::uint32_t i = 0; i < bodies.size(); ++i) {
            PhysicsWorld::BodyEntry& entry = bodies[i];
            while (next < m_sleepers.size() && precedes(m_sleepers[next].entity, entry.entity)) {
                m_marked.push_back(m_sleepers[next].island); // This one was removed
                m_sleepers[next++].body = kNoBody;
            }
            if (next == m_sleepers.size() || m_sleepers[next].entity != entry.entity) {
                entry.body->sleeping = false;
                continue;
            }
            Sleeper& sleeper = m_sleepers[next];
            const RigidBody& body = *entry.body;
            sleeper.body = i;
            entry.asleep = true;
            const bool pushed = body.force != glm::vec3(0.0f) || body.torque != glm::vec3(0.0f);
            if (changed || pushed || !body.sleeping || !body.canSleep || !isStill(body) || !body.oriented() ||
                body.inverseMass() <= 0.0f || entry.transform->position != sleeper.position ||
                entry.transform->rotation != sleeper.rotation ||
                (next % kBlockTurns == m_turn && solidBlocks(voxels, sleeper.bounds) != sleeper.blocks)) {
                m_marked.push_back(sleeper.island);
            }
            ++next;
        }
        for (; next < m_sleepers.size(); ++next) {
            m_marked.push_back(m_sleepers[next].island);
            m_sleepers[next].body = kNoBody;
        }

        auto entry = bodies.begin();
        for (const Support& support : m_supports) {
            while (entry != bodies.end() && precedes(entry->entity, support.entity)) {
                ++entry;
            }
            bool same = entry != bodies.end() && entry->entity == support.entity;
            if (same && entry->body->inverseMass() <= 0.0f) {
                same = entry->transform->position == support.position &&
                       entry->transform->rotation == support.rotation;
            } else if (same) {
                same = glm::length(entry->body->velocity) < settings.sleepVelocity &&
                       glm::length(entry->transform->position - support.position) < kSupportMoves;
            }
            if (!same) {
                m_marked.push_back(support.island);
            }
        }
        wakeMarked(bodies);

        if (m_changed || m_hash.cellSize() != settings.cellSize) {
            rebuildHash(settings.cellSize);
        }
    }

    void SleepingBodies::reserve(std::size_t bodies) {
        m_sleepers.reserve(bodies);
        m_supports.reserve(bodies);
        m_marked.reserve(bodies);
        m_woken.reserve(bodies);
        m_large.reserve(bodies);
        m_hash.reserve(bodies);
    }

    void SleepingBodies::rebuildHash(float cellSize) {
        if (m_hash.cellSize() != cellSize) {
            m_hash = SpatialHash(cellSize);
        }
        m_hash.clear();
        m_large.clear();
        for (std::uint32_t i = 0; i < m_sleepers.size(); ++i) {
            const Aabb& bounds = m_sleepers[i].bounds;
            const glm::vec3 cells = bounds.size() / cellSize + 1.0f;
            if (cells.x * cells.y * cells.z > kMaxHashCells) {
                m_large.push_back(i);
            } else {
                m_hash.insert(i, bounds);
            }
        }
        m_changed = false;
    }

    void SleepingBodies::query(const Aabb& box, std::vector<std::uint32_t>& found) const {
        found.clear();
        if (m_hash.size() > 0) {
            m_hash.query(box, found);
        }
        for (const std::uint32_t i : m_large) {
            if (m_sleepers[i].bounds.intersects(box)) {
                found.push_back(i);
            }
        }
        // To indices of bodies, which are in the same order as the sleepers
        for (std::uint32_t& i : found) {
            i = m_sleepers[i].body;
        }
        std::sort(found.begin(), found.end());
    }

    void SleepingBodies::mark(const PhysicsWorld::BodyEntry& body) {
        const auto found =
            std::lower_bound(m_sleepers.begin(), m_sleepers.end(), body.entity,
                             [](const Sleeper& s, Entity entity) { return precedes(s.entity, entity); });
        if (found != m_sleepers.end() && found->entity == body.entity) {
            m_marked.push_back(found->island);
        }
    }

    bool SleepingBodies::wakeMarked(std::vector<PhysicsWorld::BodyEntry>& bodies) {
        if (m_marked.empty()) {
            return false;
        }
        m_woken.insert(m_woken.end(), m_marked.begin(), m_marked.end());
        m_marked.clear();
        std::sort(m_woken.begin(), m_woken.end());
        m_woken.erase(std::unique(m_woken.begin(), m_woken.end()), m_woken.end());

        for (const Sleeper& sleeper : m_sleepers) {
            if (sleeper.body != kNoBody && wokeUp(sleeper.island)) {
                bodies[sleeper.body].asleep = false;
                bodies[sleeper.body].body->wake();
            }
        }
        const auto woke = [&](const auto& item) { return wokeUp(item.island); };
        m_sleepers.erase(std::remove_if(m_sleepers.begin(), m_sleepers.end(), woke), m_sleepers.end());
        m_supports.erase(std::remove_if(m_supports.begin(), m_supports.end(), woke), m_supports.end());
        m_changed = true;
        return true;
    }

    bool SleepingBodies::wokeUp(std::uint32_t island) const {
        return std::binary_search(m_woken.begin(), m_woken.end(), island);
    }

    void SleepingBodies::add(PhysicsWorld::BodyEntry& entry, std::uint32_t island, const SolidQuery& voxels) {
        RigidBody& body = *entry.body;
        body.sleeping = true;
        body.velocity = body.angularVelocity = glm::vec3(0.0f);

        Sleeper sleeper;
        sleeper.entity = entry.entity;
        sleeper.island = island;
        sleeper.position = entry.transform->position;
        sleeper.rotation = entry.transform->rotation;
        sleeper.bounds = body.bounds(sleeper.position, glm::normalize(sleeper.rotation));
        sleeper.blocks = solidBlocks(voxels, sleeper.bounds);
        m_sleepers.push_back(sleeper);
        m_changed = true;
    }

    void SleepingBodies::addSupport(const PhysicsWorld::BodyEntry& support, std::uint32_t island) {
        m_supports.push_back(
            {support.entity, island, support.transform->position, support.transform->rotation});
    }

    void SleepingBodies::end() {
        std::sort(m_sleepers.begin(), m_sleepers.end(),
                  [](const Sleeper& a, const Sleeper& b) { return precedes(a.entity, b.entity); });
        std::sort(m_supports.begin(), m_supports.end(), [](const Support& a, const Support& b) {
            return a.entity != b.entity ? precedes(a.entity, b.entity) : a.island < b.island;
        });
        m_supports.erase(std::unique(m_supports.begin(), m_supports.end(),
                                     [](const Support& a, const Support& b) {
                                         return a.entity == b.entity && a.island == b.island;
                                     }),
                         m_supports.end());
    }

} // namespace mge

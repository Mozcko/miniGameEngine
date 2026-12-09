#include <mge/core/ai/Perception.h>

#include <algorithm>
#include <cmath>

namespace mge {

    namespace {
        std::uint64_t key(Entity e) {
            return (std::uint64_t(e.index) << 32) | e.generation;
        }

        glm::vec3 flatForward(const glm::vec3& forward) {
            const glm::vec3 f(forward.x, 0.0f, forward.z);
            const float len = glm::length(f);
            return len > 1e-6f ? f / len : glm::vec3(0.0f, 0.0f, -1.0f);
        }
    } // namespace

    bool inSightCone(const glm::vec3& eye, const glm::vec3& forward, const glm::vec3& target,
                     const SightSettings& sight) {
        const glm::vec3 offset = target - eye;
        if (std::abs(offset.y) > sight.heightTolerance) return false;
        const glm::vec3 flat(offset.x, 0.0f, offset.z);
        const float distance = glm::length(flat);
        if (distance > sight.range) return false;
        if (distance <= sight.closeRange || distance < 1e-5f) return true;
        const float cosHalf = std::cos(glm::radians(std::clamp(sight.fovDegrees, 0.0f, 360.0f) * 0.5f));
        return glm::dot(flat / distance, flatForward(forward)) >= cosHalf - 1e-6f;
    }

    std::vector<glm::vec3> sightConeOutline(const glm::vec3& eye, const glm::vec3& forward,
                                            const SightSettings& sight, int segments) {
        std::vector<glm::vec3> points{eye};
        const glm::vec3 f = flatForward(forward);
        const float baseAngle = std::atan2(f.x, -f.z);
        const float half = glm::radians(sight.fovDegrees * 0.5f);
        segments = std::max(segments, 1);
        for (int i = 0; i <= segments; ++i) {
            const float a = baseAngle - half + 2.0f * half * float(i) / float(segments);
            points.push_back(eye + glm::vec3(std::sin(a), 0.0f, -std::cos(a)) * sight.range);
        }
        points.push_back(eye);
        return points;
    }

    PerceivedTarget& Perception::remember(Entity entity) {
        auto it = std::lower_bound(m_memory.begin(), m_memory.end(), entity,
                                   [](const PerceivedTarget& t, Entity e) { return key(t.entity) < key(e); });
        if (it != m_memory.end() && it->entity == entity) return *it;
        PerceivedTarget t;
        t.entity = entity;
        return *m_memory.insert(it, t);
    }

    void Perception::update(const glm::vec3& eye, const glm::vec3& forward,
                            const std::vector<PerceptionTarget>& targets,
                            const std::vector<NoiseEvent>& noises, const LineOfSight& lineOfSight, float dt) {
        m_time += std::max(dt, 0.0f);
        for (PerceivedTarget& t : m_memory) t.visible = t.heard = false;

        for (const PerceptionTarget& target : targets) {
            if (!inSightCone(eye, forward, target.position, settings.sight)) continue;
            if (lineOfSight && !lineOfSight(eye, target.position)) continue;
            PerceivedTarget& t = remember(target.entity);
            t.visible = true;
            t.everSeen = true;
            t.lastKnownPosition = target.position;
            t.lastSensedTime = m_time;
        }
        for (const NoiseEvent& noise : noises) {
            if (noise.source.isNull()) continue;
            if (glm::distance(eye, noise.position) > noise.radius * settings.hearingMultiplier) continue;
            PerceivedTarget& t = remember(noise.source);
            t.heard = true;
            if (!t.visible) t.lastKnownPosition = noise.position; // Seeing beats hearing
            t.lastSensedTime = m_time;
        }
        // Forget stale targets
        m_memory.erase(std::remove_if(m_memory.begin(), m_memory.end(),
                                      [&](const PerceivedTarget& t) {
                                          return m_time - t.lastSensedTime > settings.memorySeconds;
                                      }),
                       m_memory.end());
    }

    const PerceivedTarget* Perception::find(Entity entity) const {
        for (const PerceivedTarget& t : m_memory)
            if (t.entity == entity) return &t;
        return nullptr;
    }

    const PerceivedTarget* Perception::best() const {
        const PerceivedTarget* best = nullptr;
        for (const PerceivedTarget& t : m_memory) {
            if (!best || (t.visible && !best->visible) ||
                (t.visible == best->visible && t.lastSensedTime > best->lastSensedTime))
                best = &t;
        }
        return best;
    }

    bool Perception::seesAnything() const {
        return std::any_of(m_memory.begin(), m_memory.end(),
                           [](const PerceivedTarget& t) { return t.visible; });
    }

    void Perception::forget(Entity entity) {
        m_memory.erase(std::remove_if(m_memory.begin(), m_memory.end(),
                                      [&](const PerceivedTarget& t) { return t.entity == entity; }),
                       m_memory.end());
    }

    float utilityScore(const std::vector<float>& considerations, float weight) {
        if (considerations.empty()) return 0.0f;
        float score = 1.0f;
        for (float c : considerations) score *= std::clamp(c, 0.0f, 1.0f);
        // Compensation (Dave Mark): each factor's share of the loss is reduced as the count grows
        const float modification = 1.0f - 1.0f / float(considerations.size());
        const float makeUp = (1.0f - score) * modification;
        score = score + makeUp * score;
        return score * std::max(weight, 0.0f);
    }

} // namespace mge

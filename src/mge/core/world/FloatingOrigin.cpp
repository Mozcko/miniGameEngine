#include <mge/core/world/FloatingOrigin.h>

#include <mge/core/ecs/Transform.h>

#include <algorithm>
#include <cmath>

namespace mge {

    FloatingOrigin::FloatingOrigin(double threshold, double granularity)
        : m_threshold(std::max(threshold, 1.0)), m_granularity(std::max(granularity, 1e-3)) {}

    std::optional<glm::vec3> FloatingOrigin::update(glm::vec3 focus) {
        if (glm::length(glm::dvec3(focus)) <= m_threshold) return std::nullopt;
        // Snap the new origin to the granularity grid (in world space) so shifts are round numbers
        const glm::dvec3 world = m_origin + glm::dvec3(focus);
        const glm::dvec3 snapped = glm::round(world / m_granularity) * m_granularity;
        return shiftBy(snapped - m_origin);
    }

    std::optional<glm::vec3> FloatingOrigin::update(Registry& registry, glm::vec3 focus) {
        if (glm::length(glm::dvec3(focus)) <= m_threshold) return std::nullopt;
        const glm::dvec3 world = m_origin + glm::dvec3(focus);
        const glm::dvec3 snapped = glm::round(world / m_granularity) * m_granularity;
        rebaseTransforms(registry, glm::vec3(snapped - m_origin));
        return shiftBy(snapped - m_origin);
    }

    glm::vec3 FloatingOrigin::recenter(const glm::dvec3& world) {
        return shiftBy(world - m_origin);
    }

    glm::vec3 FloatingOrigin::shiftBy(const glm::dvec3& delta) {
        m_origin += delta;
        const glm::vec3 shift(delta);
        ++m_rebases;
        // Copy: a listener may add or remove listeners
        const std::vector<std::pair<int, Listener>> listeners = m_listeners;
        for (const auto& entry : listeners)
            if (entry.second) entry.second(shift);
        return shift;
    }

    int FloatingOrigin::addListener(Listener listener) {
        m_listeners.emplace_back(m_nextId, std::move(listener));
        return m_nextId++;
    }

    void FloatingOrigin::removeListener(int id) {
        m_listeners.erase(std::remove_if(m_listeners.begin(), m_listeners.end(),
                                         [id](const auto& entry) { return entry.first == id; }),
                          m_listeners.end());
    }

    void rebaseTransforms(Registry& registry, const glm::vec3& shift) {
        registry.each<Transform>([&](Entity e, Transform& t) {
            if (!registry.has<Parent>(e)) t.position -= shift;
        });
    }

} // namespace mge

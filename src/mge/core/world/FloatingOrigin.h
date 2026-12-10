#pragma once

#include <mge/core/ecs/Registry.h>

#include <glm/glm.hpp>

#include <functional>
#include <optional>
#include <vector>

// Large worlds (#224): a floating origin. Everything in the engine stays in float "local" coordinates near
// the origin; the true world position is origin() (double) + local. When the focus (camera or player) gets
// farther than `threshold` from the local origin, update() moves the origin there – snapped to `granularity`
// – and shifts the scene back by the same amount: root Transforms (rebaseTransforms) and whatever the
// listeners move (physics interpolation state, particles, nav agents, game data). Positions near the focus
// then keep full float precision (~0.1 mm at 1 km) however far from the world origin the player walks.
//
//     FloatingOrigin origin;                                   // threshold 512 m
//     origin.addListener([&](const glm::vec3& shift) { mge::rebasePhysics(registry, shift); });
//     ... each frame, after moving the player:
//     origin.update(registry, playerPosition);                  // shifts registry roots + listeners if
//     needed hud = origin.toWorld(playerPosition);                     // dvec3 world position (saves, maps,
//     network)
namespace mge {

    class FloatingOrigin {
    public:
        // shift = the local offset subtracted from everything (new local = old local − shift)
        using Listener = std::function<void(const glm::vec3& shift)>;

        explicit FloatingOrigin(double threshold = 512.0, double granularity = 64.0);

        const glm::dvec3& origin() const { return m_origin; }
        double threshold() const { return m_threshold; }
        // World ↔ local (local is float, relative to origin())
        glm::vec3 toLocal(const glm::dvec3& world) const { return glm::vec3(world - m_origin); }
        glm::dvec3 toWorld(const glm::vec3& local) const { return m_origin + glm::dvec3(local); }

        // Moves the origin when `focus` (local) is farther than the threshold; returns the shift applied (and
        // already passed to the listeners), or nullopt. The overload with a registry also rebases its root
        // Transforms first.
        std::optional<glm::vec3> update(glm::vec3 focus);
        std::optional<glm::vec3> update(Registry& registry, glm::vec3 focus);
        // Moves the origin to an exact world position (teleport, load a save): returns the local shift
        glm::vec3 recenter(const glm::dvec3& world);

        int addListener(Listener listener); // Returns an id for removeListener
        void removeListener(int id);
        int rebaseCount() const { return m_rebases; }

    private:
        glm::vec3 shiftBy(const glm::dvec3& delta);

        glm::dvec3 m_origin{0.0};
        double m_threshold;
        double m_granularity;
        std::vector<std::pair<int, Listener>> m_listeners;
        int m_nextId = 1;
        int m_rebases = 0;
    };

    // Subtracts `shift` from every root Transform (entities without a Parent); children follow their parents
    void rebaseTransforms(Registry& registry, const glm::vec3& shift);

} // namespace mge

#pragma once

#include <mge/core/ecs/Entity.h>

#include <glm/glm.hpp>

#include <functional>
#include <vector>

// Perception for AI agents (#210), headless and deterministic: sight cones checked with a line-of-sight
// hook (raycast against the game's collision), hearing through noise events with a radius, and a memory of
// each target's last known position that fades after a while.
namespace mge {

    // true when nothing blocks the segment (e.g. raycastVoxels / CollisionWorld / a grid DDA)
    using LineOfSight = std::function<bool(const glm::vec3& from, const glm::vec3& to)>;

    struct SightSettings {
        float range = 12.0f;
        float fovDegrees = 90.0f;     // Full cone angle
        float closeRange = 1.5f;      // Noticed all around within this distance (if in line of sight)
        float heightTolerance = 3.0f; // Max vertical difference (y) for a sighting
    };

    // Is `target` inside the cone (eye position, forward direction) and range? Ignores line of sight
    bool inSightCone(const glm::vec3& eye, const glm::vec3& forward, const glm::vec3& target,
                     const SightSettings& sight);

    // Points of the cone's outline in the xz plane (eye, then the arc), for DebugDraw lines
    std::vector<glm::vec3> sightConeOutline(const glm::vec3& eye, const glm::vec3& forward,
                                            const SightSettings& sight, int segments = 12);

    struct NoiseEvent {
        glm::vec3 position{0.0f};
        float radius = 8.0f; // Heard by agents within this distance
        Entity source = kNullEntity;
    };

    struct PerceptionTarget {
        Entity entity = kNullEntity;
        glm::vec3 position{0.0f};
    };

    struct PerceivedTarget {
        Entity entity = kNullEntity;
        glm::vec3 lastKnownPosition{0.0f};
        float lastSensedTime = 0.0f; // Perception time of the last sighting or noise
        bool visible = false;        // Seen this update
        bool heard = false;          // Heard this update
        bool everSeen = false;
    };

    struct PerceptionSettings {
        SightSettings sight;
        float hearingMultiplier = 1.0f; // Scales every noise radius for this agent
        float memorySeconds = 6.0f;     // Forget a target not sensed for this long
    };

    // One agent's senses. update() once per Fixed step with the candidate targets and this step's noises.
    class Perception {
    public:
        PerceptionSettings settings;

        void update(const glm::vec3& eye, const glm::vec3& forward,
                    const std::vector<PerceptionTarget>& targets, const std::vector<NoiseEvent>& noises,
                    const LineOfSight& lineOfSight, float dt);

        const std::vector<PerceivedTarget>& memory() const { return m_memory; }
        const PerceivedTarget* find(Entity entity) const;
        // Visible targets first, then the most recently sensed; nullptr if nothing is remembered
        const PerceivedTarget* best() const;
        bool seesAnything() const;
        void forget(Entity entity);
        void clear() { m_memory.clear(); }
        float time() const { return m_time; }

    private:
        PerceivedTarget& remember(Entity entity);
        std::vector<PerceivedTarget> m_memory; // Sorted by entity (deterministic)
        float m_time = 0.0f;
    };

    // Utility AI (#210): pick the option with the best score. Each consideration returns 0..1; an option's
    // score is weight × the product of its considerations, compensated for the number of considerations (so
    // options with many factors are not unfairly penalised).
    template <typename Context> struct UtilityOption {
        const char* name = "";
        float weight = 1.0f;
        std::vector<std::function<float(const Context&)>> considerations;
    };

    float utilityScore(const std::vector<float>& considerations, float weight = 1.0f);

    // Index of the best option (-1 if none scores above 0); ties keep the earlier option. scores (optional)
    // receives every option's score.
    template <typename Context>
    int chooseUtility(const std::vector<UtilityOption<Context>>& options, const Context& context,
                      std::vector<float>* scores = nullptr) {
        int best = -1;
        float bestScore = 0.0f;
        std::vector<float> values;
        if (scores) scores->clear();
        for (std::size_t i = 0; i < options.size(); ++i) {
            values.clear();
            for (const auto& c : options[i].considerations) values.push_back(c ? c(context) : 0.0f);
            const float score = utilityScore(values, options[i].weight);
            if (scores) scores->push_back(score);
            if (score > bestScore) {
                bestScore = score;
                best = int(i);
            }
        }
        return best;
    }

} // namespace mge

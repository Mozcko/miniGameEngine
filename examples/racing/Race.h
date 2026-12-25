#pragma once

#include <examples/racing/Track.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/physics/PhysicsWorld.h>
#include <mge/physics/RigidBody.h>
#include <mge/physics/Vehicle.h>

#include <cstddef>
#include <optional>
#include <vector>

namespace racing {

    constexpr std::size_t kCars = 4;
    constexpr int kLaps = 3;
    constexpr float kCountdown = 3.0f; // Seconds
    constexpr glm::vec3 kChassis{0.9f, 0.35f, 2.1f};
    constexpr float kWheelRadius = 0.36f;

    enum class Phase {
        Countdown,
        Racing,
        Finished // The player has: the others go on
    };

    struct Controls {
        float throttle = 0.0f; // -1..1
        float steer = 0.0f;    // -1..1, right is positive
        float handbrake = 0.0f;
    };

    struct Racer {
        mge::Entity car = mge::kNullEntity;
        float skill = 1.0f; // Of the driver: share of the grip that it dares to use
        float lane = 0.0f;  // Where it likes to drive, metres to the right of the center

        float distance = 0.0f; // Along the road
        float progress = 0.0f; // The same, but it goes on growing lap after lap. Negative before the start
        int laps = 0;          // Completed
        float lapTime = 0.0f;
        std::optional<float> lastLap;
        std::optional<float> bestLap;
        std::optional<float> finish; // Its time in the race
        float lost = 0.0f;           // Seconds that it's been stuck, overturned or far from the road
    };

    // The race: racer 0 is the player's
    class Race {
    public:
        Race();

        // The player's car is driven by `controls`; without them, as the others
        void step(float dt, const std::optional<Controls>& controls);
        void putBack(std::size_t racer); // On the road, where it was

        Phase phase() const { return m_phase; }
        float time() const { return m_time; } // Negative in the countdown
        const Track& track() const { return m_track; }
        const Racer& racer(std::size_t index) const { return m_racers[index]; }
        int lap(std::size_t racer) const;      // 1..kLaps
        int position(std::size_t racer) const; // 1..kCars
        const std::vector<mge::Entity>& crates() const { return m_crates; }

        mge::Registry& registry() { return m_registry; }
        mge::PhysicsWorld& physics() { return m_physics; }
        mge::Vehicle& vehicle(std::size_t racer) { return m_registry.get<mge::Vehicle>(m_racers[racer].car); }

    private:
        void place(std::size_t racer, float distance, float lane);
        Controls drive(std::size_t racer);
        void setGrip(std::size_t racer);
        void follow(std::size_t racer, float dt);

        Track m_track;
        mge::Registry m_registry;
        mge::PhysicsWorld m_physics;
        std::vector<Racer> m_racers;
        std::vector<mge::Entity> m_crates;
        Phase m_phase = Phase::Countdown;
        float m_time = -kCountdown;
        bool m_isPlayed = false; // By someone, in this step
    };

} // namespace racing

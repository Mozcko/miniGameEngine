#include <examples/racing/Race.h>

#include <mge/physics/MeshCollider.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

namespace racing {

    namespace {

        using mge::Entity;
        using mge::RigidBody;
        using mge::Transform;
        using mge::Vehicle;

        constexpr float kGravity = 20.0f;
        constexpr float kReach = 30.0f;      // Of the search of where a car is on the road
        constexpr float kLostSeconds = 2.5f; // Until it's put back

        // -z to `forward`, y to `up`
        glm::quat facing(const RoadPoint& road) {
            return glm::normalize(glm::quat_cast(glm::mat3(road.right, road.up, -road.forward)));
        }

    } // namespace

    Race::Race() {
        m_physics.settings().gravity = {0.0f, -kGravity, 0.0f};
        for (const mge::MeshData& mesh : {m_track.groundMesh(), m_track.roadMesh()}) {
            const Entity ground = m_registry.create();
            m_registry.add<Transform>(ground);
            m_registry.add<RigidBody>(ground, RigidBody::staticMesh(std::make_shared<mge::MeshCollider>(
                                                  mge::MeshCollider::fromMesh(mesh))));
        }

        struct Driver {
            float skill;
            float lane;
        };
        constexpr std::array<Driver, kCars> kDrivers = {
            {{0.8f, 0.0f}, {0.85f, -2.0f}, {0.8f, 2.0f}, {0.75f, 0.5f}}};
        m_racers.resize(kCars);
        for (std::size_t i = 0; i < kCars; ++i) {
            Racer& racer = m_racers[i];
            racer.skill = kDrivers[i].skill;
            racer.lane = kDrivers[i].lane;
            racer.car = m_registry.create();
            m_registry.add<Transform>(racer.car);
            RigidBody& body = m_registry.add<RigidBody>(racer.car, RigidBody::box(kChassis, 1200.0f));
            body.friction = 0.2f; // It slides along what it hits
            m_registry.add<Vehicle>(racer.car,
                                    Vehicle::car(1.7f, 2.7f, -0.1f, kWheelRadius, Vehicle::Drive::Rear));
            // The player starts last
            const auto row = static_cast<float>((i + kCars - 1) % kCars);
            racer.progress = -8.0f - 7.0f * row;
            place(i, racer.progress, (i % 2 == 0) ? 2.2f : -2.2f);
        }

        // Crates outside the first curve, in piles of three
        for (int pile = 0; pile < 6; ++pile) {
            const RoadPoint road = m_track.at(95.0f + 6.0f * static_cast<float>(pile));
            const float side = road.curvature > 0.0f ? -1.0f : 1.0f;
            const glm::vec3 beside = road.position + road.right * (side * (Track::kHalfWidth + 1.6f));
            for (const glm::vec3 part : {glm::vec3(0.0f, 0.4f, -0.45f), glm::vec3(0.0f, 0.4f, 0.45f),
                                         glm::vec3(0.0f, 1.25f, 0.0f)}) {
                const Entity crate = m_registry.create();
                const glm::quat rotation = facing(road);
                m_registry.add<Transform>(crate, beside + rotation * part, rotation);
                m_registry.add<RigidBody>(crate, RigidBody::box(glm::vec3(0.4f), 20.0f));
                m_crates.push_back(crate);
            }
        }
    }

    void Race::place(std::size_t index, float distance, float lane) {
        Racer& racer = m_racers[index];
        racer.distance = m_track.wrap(distance);
        racer.lost = 0.0f;
        const RoadPoint road = m_track.at(distance);
        Transform& transform = m_registry.get<Transform>(racer.car);
        transform.position = road.position + road.right * lane + road.up * 0.85f;
        transform.rotation = facing(road);
        RigidBody& body = m_registry.get<RigidBody>(racer.car);
        body.velocity = glm::vec3(0.0f);
        body.angularVelocity = glm::vec3(0.0f);
        body.previousPosition = transform.position; // Not drawn on its way there
        body.previousRotation = transform.rotation;
        body.wake();
    }

    void Race::putBack(std::size_t index) {
        if (m_phase != Phase::Countdown) place(index, m_racers[index].distance, 0.0f);
    }

    int Race::lap(std::size_t index) const {
        return std::clamp(static_cast<int>(std::floor(m_racers[index].progress / m_track.length())) + 1, 1,
                          kLaps);
    }

    int Race::position(std::size_t index) const {
        // Who has finished keeps the place
        const auto isAhead = [](const Racer& a, const Racer& b) {
            if (a.finish || b.finish) return a.finish && (!b.finish || *a.finish < *b.finish);
            return a.progress > b.progress;
        };
        return 1 + static_cast<int>(std::count_if(m_racers.begin(), m_racers.end(), [&](const Racer& other) {
                   return isAhead(other, m_racers[index]);
               }));
    }

    // Aims at a point ahead on the road, as fast as the curves that come allow
    Controls Race::drive(std::size_t index) {
        const Racer& racer = m_racers[index];
        const Transform& transform = m_registry.get<Transform>(racer.car);
        const Vehicle& car = m_registry.get<Vehicle>(racer.car);
        const float speed = std::max(car.speed, 0.0f);

        // Beside a car that is right ahead and slower
        float lane = racer.lane;
        for (std::size_t other = 0; other < kCars; ++other) {
            if (other == index) continue;
            const Racer& rival = m_racers[other];
            const float gap = rival.progress - racer.progress;
            const float faster = speed - m_registry.get<Vehicle>(rival.car).speed;
            if (gap < 0.0f || gap > 8.0f + 1.5f * std::max(faster, 0.0f)) continue;
            const float there = m_track.offset(m_registry.get<Transform>(rival.car).position, rival.distance);
            if (std::abs(there - lane) < 2.4f) lane = there > 0.0f ? there - 2.8f : there + 2.8f;
        }

        const RoadPoint aim = m_track.at(racer.distance + 5.0f + 0.45f * speed);
        const glm::vec3 target = aim.position + aim.right * lane;
        const glm::vec3 local = glm::inverse(transform.rotation) * (target - transform.position);
        Controls controls;
        controls.steer = std::clamp(std::atan2(local.x, -local.z) * 1.6f / car.maxSteer, -1.0f, 1.0f);

        const float grip = car.wheels.front().grip * racer.skill * kGravity;
        const float braking = 0.6f * car.braking * racer.skill;
        float allowed = car.topSpeed;
        for (float ahead = 0.0f; ahead < speed * speed / (2.0f * braking) + 10.0f; ahead += 4.0f) {
            const float curvature = std::abs(m_track.at(racer.distance + ahead).curvature);
            const float inCurve = grip / std::max(curvature, 1e-3f);
            allowed = std::min(allowed, std::sqrt(inCurve + 2.0f * braking * ahead));
        }
        controls.throttle = std::clamp((allowed - speed) * 0.5f, -1.0f, 1.0f);
        if (speed < 3.0f) controls.throttle = std::max(controls.throttle, 0.5f); // Doesn't go backwards
        return controls;
    }

    // Grass has half the grip of the road
    void Race::setGrip(std::size_t index) {
        const Racer& racer = m_racers[index];
        for (mge::VehicleWheel& wheel : m_registry.get<Vehicle>(racer.car).wheels) {
            const float side = std::abs(m_track.offset(wheel.contactPoint, racer.distance));
            const bool onRoad = side < Track::kHalfWidth + Track::kCurb;
            wheel.grip = (onRoad ? 1.3f : 0.65f) * (wheel.handbrake ? 1.12f : 1.0f);
        }
    }

    // Where it is on the road, its laps, and whether it needs help
    void Race::follow(std::size_t index, float dt) {
        Racer& racer = m_racers[index];
        const Transform& transform = m_registry.get<Transform>(racer.car);
        const float distance = m_track.nearest(transform.position, racer.distance, kReach);
        float moved = distance - racer.distance;
        if (moved > m_track.length() * 0.5f) moved -= m_track.length();
        if (moved < -m_track.length() * 0.5f) moved += m_track.length();
        const float before = racer.progress;
        racer.distance = distance;
        racer.progress += moved;
        if (m_phase == Phase::Countdown) return;

        if (!racer.finish) racer.lapTime += dt;
        const float length = m_track.length();
        const int lapBefore = static_cast<int>(std::floor(before / length));
        const int lapNow = static_cast<int>(std::floor(racer.progress / length));
        // Going back over the line and crossing it again isn't another lap
        if (lapNow > lapBefore && lapNow > racer.laps && !racer.finish) {
            racer.laps = lapNow;
            if (lapNow > 0) {
                racer.lastLap = racer.lapTime;
                racer.bestLap = std::min(racer.bestLap.value_or(racer.lapTime), racer.lapTime);
                racer.lapTime = 0.0f;
            }
            if (lapNow >= kLaps) racer.finish = m_time;
        }

        const RoadPoint road = m_track.at(distance);
        const glm::vec3 up = transform.rotation * glm::vec3(0.0f, 1.0f, 0.0f);
        const bool isFar = glm::distance(road.position, transform.position) > 25.0f;
        const bool isStuck =
            (index != 0 || !m_isPlayed) && !racer.finish && m_registry.get<Vehicle>(racer.car).speed < 1.0f;
        racer.lost = isFar || isStuck || up.y < 0.3f ? racer.lost + dt : 0.0f;
        if (racer.lost > kLostSeconds) putBack(index);
    }

    void Race::step(float dt, const std::optional<Controls>& controls) {
        m_time += dt;
        m_isPlayed = controls.has_value();
        if (m_phase == Phase::Countdown && m_time >= 0.0f) m_phase = Phase::Racing;
        for (std::size_t i = 0; i < kCars; ++i) {
            Vehicle& car = m_registry.get<Vehicle>(m_racers[i].car);
            Controls input;
            if (m_phase == Phase::Countdown) {
                input.handbrake = 1.0f;
            } else if (m_racers[i].finish) {
                input = drive(i); // A lap of honor
                input.throttle = std::min(input.throttle, car.speed > 12.0f ? 0.0f : 0.4f);
            } else {
                input = i == 0 && controls ? *controls : drive(i);
            }
            car.throttle = input.throttle;
            car.steer = input.steer;
            car.handbrake = input.handbrake;
            setGrip(i);
        }
        m_physics.step(m_registry, dt);
        for (std::size_t i = 0; i < kCars; ++i) follow(i, dt);
        if (m_racers[0].finish) m_phase = Phase::Finished;
    }

} // namespace racing

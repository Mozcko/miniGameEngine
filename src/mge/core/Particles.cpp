#include <mge/core/Particles.h>

#include <mge/core/Jobs.h>
#include <mge/core/ScratchVector.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/ecs/World.h>

#include <algorithm>
#include <cmath>

namespace mge {

    namespace {
        template <typename T, typename Mix>
        T evaluateKeys(const std::array<float, 4>& times, const std::array<T, 4>& values, int count, float t,
                       Mix mix) {
            count = std::clamp(count, 1, 4);
            if (t <= times[0] || count == 1) return values[0];
            for (int i = 1; i < count; ++i) {
                if (t <= times[std::size_t(i)]) {
                    const float span = times[std::size_t(i)] - times[std::size_t(i - 1)];
                    const float f = span > 0.0f ? (t - times[std::size_t(i - 1)]) / span : 1.0f;
                    return mix(values[std::size_t(i - 1)], values[std::size_t(i)], f);
                }
            }
            return values[std::size_t(count - 1)];
        }

        float lerp(float a, float b, float t) {
            return a + (b - a) * t;
        }

        glm::vec3 anyPerpendicular(const glm::vec3& v) {
            const glm::vec3 other = std::abs(v.x) < 0.9f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0);
            return glm::normalize(glm::cross(v, other));
        }
    } // namespace

    float ParticleCurve::evaluate(float t) const {
        return evaluateKeys(times, values, count, t, [](float a, float b, float f) { return lerp(a, b, f); });
    }

    glm::vec4 ParticleGradient::evaluate(float t) const {
        return evaluateKeys(times, colors, count, t,
                            [](const glm::vec4& a, const glm::vec4& b, float f) { return a + (b - a) * f; });
    }

    ParticleEmitter::ParticleEmitter(const ParticleEmitterDesc& desc)
        : m_desc(desc), m_particles(std::max<std::uint32_t>(desc.capacity, 1)), m_rng(desc.seed, 0x5eedu) {}

    void ParticleEmission::play() {
        *this = ParticleEmission();
    }

    std::uint32_t ParticleEmission::advance(const ParticleEmitterDesc& desc, float dt) {
        if (!m_emitting) return 0;
        std::uint32_t count = 0;
        // Bursts (the first one right away)
        if (desc.burstCount > 0) {
            if (!m_firstBurstDone) {
                count += std::uint32_t(desc.burstCount);
                m_firstBurstDone = true;
                m_burstTimer = 0.0f;
            } else if (desc.burstInterval > 0.0f) {
                m_burstTimer += dt;
                while (m_burstTimer >= desc.burstInterval) {
                    m_burstTimer -= desc.burstInterval;
                    count += std::uint32_t(desc.burstCount);
                }
            }
        }
        // Continuous rate
        if (desc.rate > 0.0f) {
            m_accumulator += desc.rate * dt;
            const float whole = std::floor(m_accumulator);
            m_accumulator -= whole;
            count += std::uint32_t(whole);
        }
        m_time += dt;
        const bool oneBurstOnly = desc.rate <= 0.0f && desc.burstCount > 0 && desc.burstInterval <= 0.0f;
        if (oneBurstOnly && desc.duration <= 0.0f) {
            m_emitting = false; // A single burst: done emitting
        } else if (desc.duration > 0.0f && m_time >= desc.duration) {
            if (desc.loop) {
                m_time -= desc.duration;
                m_firstBurstDone = false;
            } else {
                m_emitting = false;
            }
        }
        return count;
    }

    void ParticleEmitter::shiftOrigin(const glm::vec3& shift) {
        if (!m_desc.worldSpace) return; // Local-space particles follow the emitter
        for (std::size_t i = 0; i < m_count; ++i) m_particles[i].position -= shift;
    }

    void ParticleEmitter::clear() {
        m_count = 0;
    }

    int ParticleEmitter::frameOf(const Particle& p) const {
        const int frames = std::max(m_desc.frames, 1);
        return std::min(int(p.t() * float(frames)), frames - 1);
    }

    glm::vec3 ParticleEmitter::randomDirection(const glm::vec3& axis, float coneDegrees) {
        // Uniform over the spherical cap around axis
        const float cosMax = std::cos(glm::radians(std::clamp(coneDegrees, 0.0f, 180.0f)));
        const float z = lerp(1.0f, cosMax, m_rng.nextFloat01());
        const float phi = 6.2831853f * m_rng.nextFloat01();
        const float r = std::sqrt(std::max(0.0f, 1.0f - z * z));
        const glm::vec3 u = anyPerpendicular(axis);
        const glm::vec3 v = glm::cross(axis, u);
        return glm::normalize(axis * z + u * (r * std::cos(phi)) + v * (r * std::sin(phi)));
    }

    void ParticleEmitter::spawn(const glm::vec3& origin, const glm::quat& rotation) {
        if (m_count >= m_particles.size()) {
            ++m_dropped;
            return;
        }
        Particle& p = m_particles[m_count++];
        const float dirLength = glm::length(m_desc.direction);
        const glm::vec3 axis = dirLength > 1e-6f ? m_desc.direction / dirLength : glm::vec3(0, 1, 0);
        glm::vec3 offset(0.0f);
        glm::vec3 dir = axis;
        switch (m_desc.shape) {
        case EmitterShape::Point: dir = randomDirection(axis, m_desc.coneAngle); break;
        case EmitterShape::Sphere: {
            dir = randomDirection(axis, 180.0f);
            offset = dir * (m_desc.radius * std::cbrt(m_rng.nextFloat01()));
            break;
        }
        case EmitterShape::Cone: {
            dir = randomDirection(axis, m_desc.coneAngle);
            const glm::vec3 u = anyPerpendicular(axis);
            const glm::vec3 v = glm::cross(axis, u);
            const float a = 6.2831853f * m_rng.nextFloat01();
            const float rr = m_desc.radius * std::sqrt(m_rng.nextFloat01());
            offset = (u * std::cos(a) + v * std::sin(a)) * rr;
            break;
        }
        case EmitterShape::Box:
            offset = glm::vec3(lerp(-1.0f, 1.0f, m_rng.nextFloat01()), lerp(-1.0f, 1.0f, m_rng.nextFloat01()),
                               lerp(-1.0f, 1.0f, m_rng.nextFloat01())) *
                     m_desc.boxHalfExtents;
            dir = randomDirection(axis, m_desc.coneAngle);
            break;
        }
        const float speed = lerp(m_desc.speedMin, m_desc.speedMax, m_rng.nextFloat01());
        if (m_desc.worldSpace) {
            p.position = origin + rotation * offset;
            p.velocity = rotation * dir * speed;
        } else {
            p.position = offset;
            p.velocity = dir * speed;
        }
        p.age = 0.0f;
        p.life = std::max(lerp(m_desc.lifeMin, m_desc.lifeMax, m_rng.nextFloat01()), 1e-3f);
        p.size = lerp(m_desc.sizeMin, m_desc.sizeMax, m_rng.nextFloat01());
        p.rotation = 6.2831853f * m_rng.nextFloat01();
        p.spin = lerp(m_desc.spinMin, m_desc.spinMax, m_rng.nextFloat01());
    }

    void ParticleEmitter::burst(int count, const glm::vec3& origin, const glm::quat& rotation) {
        m_origin = origin;
        m_rotation = rotation;
        for (int i = 0; i < count; ++i) spawn(origin, rotation);
    }

    void ParticleEmitter::update(float dt, const glm::vec3& origin, const glm::quat& rotation) {
        dt = std::max(dt, 0.0f);
        m_origin = origin;
        m_rotation = rotation;

        // Age and move (swap-remove the dead: order changes, determinism doesn't)
        const float damping = m_desc.drag > 0.0f ? std::exp(-m_desc.drag * dt) : 1.0f;
        const glm::vec3 gravity =
            m_desc.worldSpace ? m_desc.gravity : glm::inverse(rotation) * m_desc.gravity;
        for (std::size_t i = 0; i < m_count;) {
            Particle& p = m_particles[i];
            p.age += dt;
            if (p.age >= p.life) {
                p = m_particles[--m_count];
                continue;
            }
            p.velocity = (p.velocity + gravity * dt) * damping;
            p.position += p.velocity * dt;
            p.rotation += p.spin * dt;
            ++i;
        }

        const std::uint32_t count = m_emission.advance(m_desc, dt);
        for (std::uint32_t i = 0; i < count; ++i) spawn(origin, rotation);
    }

    void stepParticleEmitters(World& world, float dt) {
        Registry& registry = world.registry();
        struct Item {
            Entity entity;
            const Transform* transform;
            ParticleEmitter* emitter;
        };
        ScratchVector<Item> scratchItems;
        std::vector<Item>& items = *scratchItems;
        registry.each<Transform, ParticleEmitter>(
            [&](Entity e, Transform& t, ParticleEmitter& emitter) { items.push_back({e, &t, &emitter}); });
        constexpr std::size_t kGrain = 8;
        JobSystem* const jobs = items.size() > kGrain ? world.jobs() : nullptr;
        parallelFor(jobs, items.size(), kGrain, [&](std::size_t first, std::size_t last) {
            for (std::size_t i = first; i < last; ++i) {
                const Item& item = items[i];
                glm::vec3 position = item.transform->position;
                glm::quat rotation = item.transform->rotation;
                worldPose(registry, item.entity, position, rotation);
                item.emitter->update(dt, position, rotation);
            }
        });
        ScratchVector<Entity> finished;
        for (const Item& item : items) {
            if (item.emitter->destroyWhenFinished && item.emitter->finished())
                finished->push_back(item.entity);
        }
        for (const Entity e : *finished) registry.destroy(e);
    }

    void addParticleSystem(World& world) {
        world.addSystem(SystemPhase::Fixed, "particles",
                        [](World& w, float dt) { stepParticleEmitters(w, dt); });
    }

    namespace particles {
        ParticleEmitterDesc sparks() {
            ParticleEmitterDesc d;
            d.capacity = 64;
            d.rate = 0.0f;
            d.burstCount = 40;
            d.shape = EmitterShape::Point;
            d.coneAngle = 70.0f;
            d.speedMin = 3.0f;
            d.speedMax = 7.0f;
            d.lifeMin = 0.25f;
            d.lifeMax = 0.5f;
            d.sizeMin = 0.03f;
            d.sizeMax = 0.06f;
            d.gravity = {0.0f, -12.0f, 0.0f};
            d.drag = 2.0f;
            d.colorOverLife = {{0.0f, 0.4f, 1.0f, 1.0f},
                               {glm::vec4(1.0f, 0.95f, 0.7f, 1.0f), glm::vec4(1.0f, 0.6f, 0.15f, 1.0f),
                                glm::vec4(0.8f, 0.2f, 0.05f, 0.0f), glm::vec4(0.8f, 0.2f, 0.05f, 0.0f)},
                               3};
            d.blend = ParticleBlend::Additive;
            return d;
        }
        ParticleEmitterDesc fire() {
            ParticleEmitterDesc d;
            d.capacity = 256;
            d.rate = 90.0f;
            d.shape = EmitterShape::Cone;
            d.radius = 0.35f;
            d.coneAngle = 12.0f;
            d.speedMin = 0.8f;
            d.speedMax = 1.6f;
            d.lifeMin = 0.6f;
            d.lifeMax = 1.0f;
            d.sizeMin = 0.35f;
            d.sizeMax = 0.55f;
            d.gravity = {0.0f, 1.5f, 0.0f}; // Hot air rises
            d.drag = 0.8f;
            d.spinMin = -1.0f;
            d.spinMax = 1.0f;
            d.sizeOverLife = ParticleCurve::linear(1.0f, 0.2f);
            d.colorOverLife = {{0.0f, 0.3f, 0.7f, 1.0f},
                               {glm::vec4(1.0f, 0.85f, 0.4f, 0.9f), glm::vec4(1.0f, 0.5f, 0.1f, 0.8f),
                                glm::vec4(0.7f, 0.15f, 0.05f, 0.4f), glm::vec4(0.3f, 0.05f, 0.0f, 0.0f)},
                               4};
            d.blend = ParticleBlend::Additive;
            return d;
        }
        ParticleEmitterDesc smoke() {
            ParticleEmitterDesc d;
            d.capacity = 128;
            d.rate = 12.0f;
            d.shape = EmitterShape::Cone;
            d.radius = 0.3f;
            d.coneAngle = 15.0f;
            d.speedMin = 0.6f;
            d.speedMax = 1.0f;
            d.lifeMin = 2.5f;
            d.lifeMax = 3.5f;
            d.sizeMin = 0.5f;
            d.sizeMax = 0.7f;
            d.gravity = {0.3f, 0.4f, 0.0f}; // A little wind
            d.drag = 0.4f;
            d.spinMin = -0.5f;
            d.spinMax = 0.5f;
            d.sizeOverLife = ParticleCurve::linear(1.0f, 3.0f);
            d.colorOverLife = {{0.0f, 0.15f, 1.0f, 1.0f},
                               {glm::vec4(0.3f, 0.3f, 0.3f, 0.0f), glm::vec4(0.35f, 0.35f, 0.35f, 0.5f),
                                glm::vec4(0.5f, 0.5f, 0.5f, 0.0f), glm::vec4(0.5f, 0.5f, 0.5f, 0.0f)},
                               3};
            return d;
        }
        ParticleEmitterDesc explosion() {
            ParticleEmitterDesc d;
            d.capacity = 256;
            d.rate = 0.0f;
            d.burstCount = 160;
            d.shape = EmitterShape::Sphere;
            d.radius = 0.2f;
            d.speedMin = 2.0f;
            d.speedMax = 9.0f;
            d.lifeMin = 0.4f;
            d.lifeMax = 1.0f;
            d.sizeMin = 0.15f;
            d.sizeMax = 0.4f;
            d.gravity = {0.0f, 0.0f, 0.0f};
            d.drag = 3.0f;
            d.sizeOverLife = ParticleCurve::linear(1.0f, 2.0f);
            d.colorOverLife = {{0.0f, 0.2f, 0.6f, 1.0f},
                               {glm::vec4(1.0f, 1.0f, 0.8f, 1.0f), glm::vec4(1.0f, 0.6f, 0.1f, 1.0f),
                                glm::vec4(0.4f, 0.15f, 0.05f, 0.6f), glm::vec4(0.1f, 0.1f, 0.1f, 0.0f)},
                               4};
            d.blend = ParticleBlend::Additive;
            return d;
        }
        ParticleEmitterDesc rain() {
            ParticleEmitterDesc d;
            d.capacity = 2048;
            d.rate = 1200.0f;
            d.shape = EmitterShape::Box;
            d.boxHalfExtents = {15.0f, 0.5f, 15.0f};
            d.direction = {0.0f, -1.0f, 0.0f};
            d.coneAngle = 2.0f;
            d.speedMin = 14.0f;
            d.speedMax = 18.0f;
            d.lifeMin = 1.2f;
            d.lifeMax = 1.5f;
            d.sizeMin = 0.02f;
            d.sizeMax = 0.03f;
            d.gravity = {0.0f, -2.0f, 0.0f};
            d.colorOverLife = ParticleGradient::constant({0.7f, 0.75f, 0.9f, 0.5f});
            return d;
        }
    } // namespace particles

} // namespace mge

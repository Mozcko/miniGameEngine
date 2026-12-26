#pragma once

#include <mge/core/Random.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <array>
#include <cstdint>
#include <vector>

// Particles (#213), headless and deterministic: emitters (rate and bursts; point, sphere, cone or box shape)
// spawn particles into a fixed-capacity pool (allocated once, never per frame) that age, move with gravity
// and drag, and change colour and size over their life. Rendering lives in mge_graphics (drawParticles2D for
// Batch2D; 3D billboards follow). Same seed + same steps = same particles.
namespace mge {

    class World;

    // Piecewise-linear curve over a particle's life (t = 0..1), up to 4 keys, no allocation
    struct ParticleCurve {
        std::array<float, 4> times{0.0f, 1.0f, 1.0f, 1.0f};
        std::array<float, 4> values{1.0f, 1.0f, 1.0f, 1.0f};
        int count = 2;

        static ParticleCurve constant(float v) { return {{0.0f, 1.0f, 1.0f, 1.0f}, {v, v, v, v}, 2}; }
        static ParticleCurve linear(float from, float to) {
            return {{0.0f, 1.0f, 1.0f, 1.0f}, {from, to, to, to}, 2};
        }
        float evaluate(float t) const;
    };

    struct ParticleGradient {
        std::array<float, 4> times{0.0f, 1.0f, 1.0f, 1.0f};
        std::array<glm::vec4, 4> colors{glm::vec4(1.0f), glm::vec4(1.0f), glm::vec4(1.0f), glm::vec4(1.0f)};
        int count = 2;

        static ParticleGradient constant(const glm::vec4& c) {
            return {{0.0f, 1.0f, 1.0f, 1.0f}, {c, c, c, c}, 2};
        }
        static ParticleGradient fade(const glm::vec4& from, const glm::vec4& to) {
            return {{0.0f, 1.0f, 1.0f, 1.0f}, {from, to, to, to}, 2};
        }
        glm::vec4 evaluate(float t) const;
    };

    enum class EmitterShape : std::uint8_t {
        Point,
        Sphere, // Random point inside `radius`, moving outwards
        Cone,   // Around `direction`, within `coneAngle` degrees, starting inside `radius`
        Box,    // Random point inside `boxHalfExtents`, moving along `direction` (spread by coneAngle)
    };

    enum class ParticleBlend : std::uint8_t {
        Alpha,
        Additive
    };

    struct ParticleEmitterDesc {
        std::uint32_t capacity = 256; // Pool size: new particles are dropped when full
        // Emission
        float rate = 20.0f;         // Particles per second while emitting
        int burstCount = 0;         // Particles emitted at once…
        float burstInterval = 0.0f; // …every this many seconds (0 = once, at start)
        float duration = 0.0f;      // Seconds of emission (≤ 0 = forever)
        bool loop = false;          // Restart after `duration`
        // Shape (local space; the emitter's Transform places and rotates it)
        EmitterShape shape = EmitterShape::Point;
        glm::vec3 direction{0.0f, 1.0f, 0.0f};
        float coneAngle = 25.0f; // Degrees
        float radius = 0.0f;
        glm::vec3 boxHalfExtents{0.5f};
        bool worldSpace = true; // Particles stay where they were emitted when the emitter moves
        // Per particle (random in [min, max])
        float lifeMin = 0.8f, lifeMax = 1.2f;
        float speedMin = 1.0f, speedMax = 2.0f;
        float sizeMin = 0.2f, sizeMax = 0.3f;
        float spinMin = 0.0f, spinMax = 0.0f; // Radians per second
        glm::vec3 gravity{0.0f, -9.81f, 0.0f};
        float drag = 0.0f; // Velocity loses this fraction per second (exponential)
        ParticleGradient colorOverLife =
            ParticleGradient::fade(glm::vec4(1.0f), glm::vec4(1.0f, 1.0f, 1.0f, 0.0f));
        ParticleCurve sizeOverLife = ParticleCurve::constant(1.0f);
        // Rendering hints
        ParticleBlend blend = ParticleBlend::Alpha;
        int frames = 1; // Sprite-sheet frames played over the life
        std::uint64_t seed = 1;
    };

    struct Particle {
        glm::vec3 position{0.0f};
        glm::vec3 velocity{0.0f};
        float age = 0.0f;
        float life = 1.0f;
        float size = 1.0f;     // Start size (× sizeOverLife)
        float rotation = 0.0f; // Radians
        float spin = 0.0f;

        float t() const { return life > 0.0f ? age / life : 1.0f; } // 0..1 through its life
    };

    // When an emitter emits: rate, bursts and duration of a desc over time. For emitters on the CPU and on
    // the GPU (GpuParticleEmitter in mge_graphics)
    class ParticleEmission {
    public:
        void play(); // From the start
        void stop() { m_emitting = false; }
        bool emitting() const { return m_emitting; }
        // How many particles this step emits
        std::uint32_t advance(const ParticleEmitterDesc& desc, float dt);

    private:
        float m_time = 0.0f;
        float m_accumulator = 0.0f;
        float m_burstTimer = 0.0f;
        bool m_emitting = true;
        bool m_firstBurstDone = false;
    };

    // ECS component (with a Transform), or used on its own: update() every fixed step
    class ParticleEmitter {
    public:
        explicit ParticleEmitter(const ParticleEmitterDesc& desc = {});

        // Ages, moves and emits. origin/rotation = the emitter's world pose
        void update(float dt, const glm::vec3& origin = glm::vec3(0.0f),
                    const glm::quat& rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
        void burst(int count, const glm::vec3& origin = glm::vec3(0.0f),
                   const glm::quat& rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
        void play() { m_emission.play(); } // Starts (or restarts) emitting
        void stop() { m_emission.stop(); } // Stops emitting; living particles finish their life
        void clear();                      // Removes every particle
        // Floating origin (#224): moves world-space particles by −shift (FloatingOrigin listener)
        void shiftOrigin(const glm::vec3& shift);

        bool emitting() const { return m_emission.emitting(); }
        // Emission over and every particle dead (one-shots can then be removed)
        bool finished() const { return !emitting() && m_count == 0; }
        std::size_t aliveCount() const { return m_count; }
        // Living particles: [0, aliveCount())
        const Particle* particles() const { return m_particles.data(); }
        std::uint64_t dropped() const { return m_dropped; } // Spawns lost to a full pool
        const ParticleEmitterDesc& desc() const { return m_desc; }

        // Current colour / size / sprite frame of a living particle
        glm::vec4 colorOf(const Particle& p) const { return m_desc.colorOverLife.evaluate(p.t()); }
        float sizeOf(const Particle& p) const { return p.size * m_desc.sizeOverLife.evaluate(p.t()); }
        int frameOf(const Particle& p) const;
        // World position of a particle (adds the emitter origin for local-space emitters)
        glm::vec3 worldPosition(const Particle& p) const {
            return m_desc.worldSpace ? p.position : m_origin + m_rotation * p.position;
        }

        bool destroyWhenFinished = false; // ParticleSystem destroys the entity once finished()

    private:
        void spawn(const glm::vec3& origin, const glm::quat& rotation);
        glm::vec3 randomDirection(const glm::vec3& axis, float coneDegrees);

        ParticleEmitterDesc m_desc;
        std::vector<Particle> m_particles; // Size = capacity (allocated once)
        std::size_t m_count = 0;
        Pcg32 m_rng;
        ParticleEmission m_emission;
        std::uint64_t m_dropped = 0;
        glm::vec3 m_origin{0.0f};
        glm::quat m_rotation{1.0f, 0.0f, 0.0f, 0.0f};
    };

    // Fixed-phase system: updates every ParticleEmitter at its Transform (WorldTransform when present) and
    // destroys entities whose one-shot emitter finished (destroyWhenFinished)
    void addParticleSystem(World& world);
    void stepParticleEmitters(World& world, float dt);

    // Ready-made effects to start from (all deterministic)
    namespace particles {
        ParticleEmitterDesc sparks();    // Sword hit: a fast additive burst that falls and fades
        ParticleEmitterDesc fire();      // Bonfire flames: additive, rising, shrinking
        ParticleEmitterDesc smoke();     // Grey puffs that rise, grow and fade
        ParticleEmitterDesc explosion(); // Big radial burst with drag (also good in 2D with gravity 0)
        ParticleEmitterDesc rain();      // Box above the camera, falling fast
    } // namespace particles

} // namespace mge

#pragma once

#include <mge/core/ecs/Camera.h>
#include <mge/core/Particles.h>
#include <mge/gpu/CommandBuffer.h>
#include <mge/gpu/GpuDevice.h>
#include <mge/graphics/ParticleDraw.h>
#include <mge/graphics/Texture2D.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

// Particles that live on the GPU (#522), for effects of tens or hundreds of thousands: the CPU only says how
// many start in each step. They take the same ParticleEmitterDesc as ParticleEmitter and look the same, but
// each particle flies its own way. They can collide with what the camera saw in the last frame. For small
// effects, and for anything that the game itself has to know about its particles, use ParticleEmitter.
//     GpuParticleEmitter m_snow(device, desc);             // desc.capacity: 100000
//     m_snow.collision.enabled = true;
//     …   m_snow.update(fixedDt, position);                // As a ParticleEmitter
//     …   m_gpuParticles->simulate(*frame->cmd, m_snow, &renderer.sceneDepth());   // Before begin()
//         renderer.begin(…); …; m_gpuParticles->draw(renderer, m_snow, camera);    // After the opaque
namespace mge {

    class MeshRenderer;
    struct SceneDepth;

    // What particles on the GPU do where they meet the scene
    struct ParticleCollision {
        bool enabled = false;
        float bounce = 0.3f;   // How much of the speed towards the surface comes back
        float friction = 0.2f; // How much of the speed along it is lost
        // World units: a surface that moves takes along the particles that far behind it. Farther ones are
        // only hidden. How fast the particles are doesn't matter.
        float thickness = 0.1f;
        bool dies = false; // Ends there, like a drop of rain
    };

    // Not copyable. Release it before the device
    class GpuParticleEmitter {
    public:
        static constexpr std::uint32_t kMaxCapacity = 1u << 22;

        GpuParticleEmitter() = default; // Empty: valid() is false
        explicit GpuParticleEmitter(GpuDevice& device, const ParticleEmitterDesc& desc = {});
        bool valid() const { return static_cast<bool>(m_particles); }

        ParticleCollision collision;

        // The same as ParticleEmitter. The GPU does the steps in the next simulate()
        void update(float dt, const glm::vec3& origin = glm::vec3(0.0f),
                    const glm::quat& rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
        void burst(int count, const glm::vec3& origin = glm::vec3(0.0f),
                   const glm::quat& rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
        void play() { m_emission.play(); }
        void stop() { m_emission.stop(); }
        void clear();
        void shiftOrigin(const glm::vec3& shift);

        bool emitting() const { return m_emission.emitting(); }
        bool finished() const { return !emitting() && aliveAtMost() == 0; }
        // The CPU doesn't know how many are alive, only how many were emitted within the longest life. A pool
        // for all of them (rate × lifeMax) never drops any
        std::uint32_t aliveAtMost() const { return static_cast<std::uint32_t>(m_end - m_first); }
        std::uint64_t dropped() const { return m_dropped; }
        const ParticleEmitterDesc& desc() const { return m_desc; }
        // Another gravity (wind), rate, colour and so on while it runs, also for the living particles where
        // it concerns them. The capacity stays.
        void setDesc(const ParticleEmitterDesc& desc);

    private:
        friend class GpuParticleRenderer;
        struct Step {
            float dt = 0.0f;
            float damping = 1.0f;
            glm::vec3 shift{0.0f};
            glm::vec3 origin{0.0f};
            glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
            // Numbers of particles: [first, spawned) move, [spawned, end) start
            std::uint64_t first = 0, spawned = 0, end = 0;
        };
        struct Batch { // Emitted at the same time
            std::uint64_t end = 0;
            double gone = 0.0; // When the last one is dead
        };
        void add(const Step& step);
        void emit(Step& step, std::uint32_t count); // As many as fit

        ParticleEmitterDesc m_desc;
        ParticleEmission m_emission;
        GpuBuffer m_particles; // A ring: particle n is in slot n % capacity
        std::uint64_t m_first = 0;
        std::uint64_t m_end = 0;
        std::uint64_t m_dropped = 0;
        double m_time = 0.0;
        std::vector<Batch> m_batches; // Those that may be alive, the oldest at m_oldest
        std::size_t m_oldest = 0;
        std::vector<Step> m_steps; // Still to be done
        glm::vec3 m_origin{0.0f};
        glm::quat m_rotation{1.0f, 0.0f, 0.0f, 0.0f};
    };

    // Moves and draws them. One for all emitters
    class GpuParticleRenderer {
    public:
        GpuParticleRenderer(GpuDevice& device, SDL_GPUTextureFormat colorFormat);
        bool valid() const;

        // Does the steps since the last time, before the renderer's begin(). It is submitted before `frame`,
        // where nothing is recorded. scene: the renderer's sceneDepth(), if they collide.
        void simulate(CommandBuffer& frame, GpuParticleEmitter& emitter, const SceneDepth* scene = nullptr);

        // Inside of the renderer's pass, after the opaque geometry. Particles with alpha are sorted for this
        // camera, all of the emitter's (options.sortBackToFront). Also with several cameras in a frame.
        void draw(MeshRenderer& renderer, GpuParticleEmitter& emitter, const CameraMatrices& camera,
                  const ParticleBillboardOptions& options = {});

        // The living particles, for tests and tools: the oldest first, or in the order of the last draw(),
        // which has to have sorted this emitter. Waits for the GPU
        std::vector<Particle> read(const GpuParticleEmitter& emitter, bool sorted = false);

    private:
        bool sort(CommandBuffer& frame, const GpuParticleEmitter& emitter, const glm::vec3& eye);

        GpuDevice& m_device;
        GpuComputePipeline m_simulate;
        GpuComputePipeline m_sort;
        GpuGraphicsPipeline m_alpha;
        GpuGraphicsPipeline m_additive;
        GpuSampler m_linear;
        GpuSampler m_nearest;
        Texture2D m_dot;
        GpuBuffer m_order; // Of the last sort
        std::uint32_t m_orderCapacity = 0;
    };

} // namespace mge

#pragma once

#include "Common.h"
#include "Ecs.h"

#include <mge/core/Particles.h>
#include <mge/graphics/GpuParticles.h>
#include <mge/graphics/ParticleDraw.h>

#include <memory>
#include <optional>
#include <variant>
#include <vector>

namespace mge::python {

    class PyApplication;

    // A particle emitter: stepped and drawn by its app while the Python object lives, or a simulation updated
    // by hand when it has no app. With gpu, on the GPU of its app, if there is one
    class PyParticleEmitter {
    public:
        PyParticleEmitter(const mge::ParticleEmitterDesc& desc, PyApplication* app, bool gpu = false);
        ~PyParticleEmitter();
        PyParticleEmitter(const PyParticleEmitter&) = delete;
        PyParticleEmitter& operator=(const PyParticleEmitter&) = delete;

        mge::ParticleCollision collision; // On the GPU

        // Calls fn with the emitter, whichever it is
        template <typename Fn> auto visit(Fn&& fn) { return std::visit(fn, m_emitter); }
        template <typename Fn> auto visit(Fn&& fn) const { return std::visit(fn, m_emitter); }
        const mge::ParticleEmitter* cpu() const { return std::get_if<mge::ParticleEmitter>(&m_emitter); }
        mge::GpuParticleEmitter* gpu() { return std::get_if<mge::GpuParticleEmitter>(&m_emitter); }
        std::size_t aliveCount() const; // On the GPU: at most
        void detach();                  // The app is gone, and with it what was on its GPU

        const glm::vec3& position() const { return m_position; }
        void setPosition(const glm::vec3& position); // And detaches it from its entity
        std::optional<PyEntity> attached() const { return m_attached; }
        void attach(std::optional<PyEntity> entity);

        void burst(int count);
        void update(float dt);

    private:
        // Its entity's pose while attached, else its own position
        void pose(glm::vec3& origin, glm::quat& rotation) const;

        PyApplication* m_app = nullptr;
        std::variant<mge::ParticleEmitter, mge::GpuParticleEmitter> m_emitter;
        glm::vec3 m_position{0.0f};
        std::optional<PyEntity> m_attached;
    };

    // The app's emitters (#383, the C API's Fx.cpp): stepped after on_update, drawn at the end of the 3D pass
    class PyParticles {
    public:
        explicit PyParticles(PyApplication* app) : m_app(app) {}
        ~PyParticles() { shutdown(); }

        void add(PyParticleEmitter* emitter) { m_emitters.push_back(emitter); }
        void remove(PyParticleEmitter* emitter);

        void update(float dt);
        bool any() const; // Something to draw
        void simulate(mge::CommandBuffer& cmd, const mge::SceneDepth& scene, SDL_GPUTextureFormat format);
        void draw(mge::MeshRenderer& renderer, const mge::CameraMatrices& camera,
                  SDL_GPUTextureFormat format);
        void resetRenderer() { // The 3D pass changed its format
            m_renderer.reset();
            m_gpuRenderer.reset();
        }
        void shutdown();

    private:
        PyApplication* m_app = nullptr;
        std::vector<PyParticleEmitter*> m_emitters;
        std::unique_ptr<mge::ParticleRenderer> m_renderer;
        std::unique_ptr<mge::GpuParticleRenderer> m_gpuRenderer;
    };

} // namespace mge::python

#pragma once

#include "Common.h"
#include "Ecs.h"

#include <mge/core/Particles.h>
#include <mge/graphics/ParticleDraw.h>

#include <memory>
#include <optional>
#include <vector>

namespace mge::python {

    class PyApplication;

    // A particle emitter: stepped and drawn by its app while the Python object lives, or a simulation updated
    // by hand when it has no app
    class PyParticleEmitter {
    public:
        PyParticleEmitter(const mge::ParticleEmitterDesc& desc, PyApplication* app);
        ~PyParticleEmitter();
        PyParticleEmitter(const PyParticleEmitter&) = delete;
        PyParticleEmitter& operator=(const PyParticleEmitter&) = delete;

        mge::ParticleEmitter& emitter() { return m_emitter; }
        const mge::ParticleEmitter& emitter() const { return m_emitter; }
        void detach() { m_app = nullptr; }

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
        mge::ParticleEmitter m_emitter;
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
        void draw(mge::MeshRenderer& renderer, const glm::mat4& view, const glm::vec3& cameraPosition,
                  SDL_GPUTextureFormat format);
        void resetRenderer() { m_renderer.reset(); } // The 3D pass changed its format
        void shutdown();

    private:
        PyApplication* m_app = nullptr;
        std::vector<PyParticleEmitter*> m_emitters;
        std::unique_ptr<mge::ParticleRenderer> m_renderer;
    };

} // namespace mge::python

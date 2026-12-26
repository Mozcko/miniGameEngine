// Particles for Python (#383): ParticleEmitterDesc and ParticleEmitter, mirroring the C API's mge_particles_*
#include "Particles.h"
#include "App.h"

#include <mge/core/ecs/Transform.h>

#include <algorithm>
#include <utility>

namespace mge::python {

    namespace nb = nanobind;

    // --- PyParticleEmitter ---

    PyParticleEmitter::PyParticleEmitter(const mge::ParticleEmitterDesc& desc, PyApplication* app)
        : m_app(app), m_emitter(desc) {
        if (m_app) m_app->particles().add(this);
    }

    PyParticleEmitter::~PyParticleEmitter() {
        if (m_app) m_app->particles().remove(this);
    }

    void PyParticleEmitter::setPosition(const glm::vec3& position) {
        m_position = position;
        m_attached.reset();
    }

    void PyParticleEmitter::attach(std::optional<PyEntity> entity) {
        if (entity && !m_app) throw nb::value_error("attach() needs an emitter with an app");
        m_attached = entity;
    }

    void PyParticleEmitter::pose(glm::vec3& origin, glm::quat& rotation) const {
        origin = m_position;
        rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        if (m_app && m_attached)
            mge::worldPose(m_app->world().registry(), m_attached->toEngine(), origin, rotation);
    }

    void PyParticleEmitter::burst(int count) {
        if (count <= 0) return;
        glm::vec3 origin;
        glm::quat rotation;
        pose(origin, rotation);
        m_emitter.burst(count, origin, rotation);
    }

    void PyParticleEmitter::update(float dt) {
        glm::vec3 origin;
        glm::quat rotation;
        pose(origin, rotation);
        m_emitter.update(dt, origin, rotation);
    }

    // --- PyParticles ---

    void PyParticles::remove(PyParticleEmitter* emitter) {
        m_emitters.erase(std::remove(m_emitters.begin(), m_emitters.end(), emitter), m_emitters.end());
    }

    void PyParticles::update(float dt) {
        for (PyParticleEmitter* emitter : m_emitters) emitter->update(dt);
    }

    bool PyParticles::any() const {
        return std::any_of(m_emitters.begin(), m_emitters.end(),
                           [](const PyParticleEmitter* e) { return e->emitter().aliveCount() > 0; });
    }

    void PyParticles::draw(mge::MeshRenderer& renderer, const mge::CameraMatrices& camera,
                           SDL_GPUTextureFormat format) {
        if (!m_renderer) m_renderer = std::make_unique<mge::ParticleRenderer>(m_app->gpu()->device(), format);
        if (!m_renderer->valid()) return;
        const glm::mat4 invView = glm::inverse(camera.view);
        for (const PyParticleEmitter* emitter : m_emitters)
            m_renderer->add(emitter->emitter(), camera.position, glm::vec3(invView[0]),
                            glm::vec3(invView[1]));
        m_renderer->flush(renderer);
    }

    void PyParticles::shutdown() {
        for (PyParticleEmitter* emitter : m_emitters) emitter->detach();
        m_emitters.clear();
        m_renderer.reset();
    }

    // --- Bindings ---

    namespace {
        enum class ParticlePreset {
            Sparks,
            Fire,
            Smoke,
            Explosion,
            Rain
        };

        mge::ParticleEmitterDesc presetDesc(ParticlePreset preset) {
            switch (preset) {
            case ParticlePreset::Sparks: return mge::particles::sparks();
            case ParticlePreset::Fire: return mge::particles::fire();
            case ParticlePreset::Smoke: return mge::particles::smoke();
            case ParticlePreset::Explosion: return mge::particles::explosion();
            case ParticlePreset::Rain: return mge::particles::rain();
            }
            return {};
        }

        // Curves and gradients are lists of (life fraction, value) keys in Python
        template <typename V>
        std::vector<std::pair<float, V>> toKeys(const std::array<float, 4>& times,
                                                const std::array<V, 4>& values, int count) {
            std::vector<std::pair<float, V>> keys;
            for (int i = 0; i < count; ++i) keys.emplace_back(times[i], values[i]);
            return keys;
        }

        template <typename V>
        void fromKeys(const std::vector<std::pair<float, V>>& keys, std::array<float, 4>& times,
                      std::array<V, 4>& values, int& count) {
            if (keys.empty() || keys.size() > times.size()) throw nb::value_error("Expected 1 to 4 keys");
            for (std::size_t i = 0; i < keys.size(); ++i) {
                if (keys[i].first < 0.0f || keys[i].first > 1.0f ||
                    (i > 0 && keys[i].first < keys[i - 1].first))
                    throw nb::value_error("Key times go from 0 to 1 in ascending order");
            }
            for (std::size_t i = 0; i < times.size(); ++i) {
                const auto& key = keys[std::min(i, keys.size() - 1)];
                times[i] = key.first;
                values[i] = key.second;
            }
            count = static_cast<int>(keys.size());
        }
    } // namespace

    void initParticles(nb::module_& m) {
        nb::enum_<ParticlePreset>(m, "ParticlePreset")
            .value("SPARKS", ParticlePreset::Sparks)
            .value("FIRE", ParticlePreset::Fire)
            .value("SMOKE", ParticlePreset::Smoke)
            .value("EXPLOSION", ParticlePreset::Explosion)
            .value("RAIN", ParticlePreset::Rain);
        nb::enum_<mge::EmitterShape>(m, "EmitterShape")
            .value("POINT", mge::EmitterShape::Point)
            .value("SPHERE", mge::EmitterShape::Sphere)
            .value("CONE", mge::EmitterShape::Cone)
            .value("BOX", mge::EmitterShape::Box);

        using Desc = mge::ParticleEmitterDesc;
        nb::class_<Desc>(m, "ParticleEmitterDesc", "What an emitter spawns. Ranges are random per particle.")
            .def(nb::init<>())
            .def_static("preset", &presetDesc, nb::arg("preset"), "The settings of a preset, to adjust.")
            .def_prop_rw(
                "capacity", [](const Desc& d) { return d.capacity; },
                [](Desc& d, std::uint32_t capacity) { d.capacity = std::max(capacity, 1u); },
                "Pool size: new particles are dropped when it is full.")
            .def_rw("rate", &Desc::rate, "Particles per second.")
            .def_rw("burst_count", &Desc::burstCount, "Emitted at once, every burst_interval.")
            .def_rw("burst_interval", &Desc::burstInterval, "Seconds; 0 = only once, at the start.")
            .def_rw("duration", &Desc::duration, "Seconds of emission; 0 = forever.")
            .def_rw("loop", &Desc::loop, "Restart after duration.")
            .def_rw("shape", &Desc::shape)
            .def_rw("direction", &Desc::direction)
            .def_rw("cone_angle", &Desc::coneAngle, "Degrees.")
            .def_rw("radius", &Desc::radius)
            .def_rw("box_half_extents", &Desc::boxHalfExtents)
            .def_rw("world_space", &Desc::worldSpace,
                    "Particles stay where they were emitted when the emitter moves.")
            .def_rw("life_min", &Desc::lifeMin)
            .def_rw("life_max", &Desc::lifeMax)
            .def_rw("speed_min", &Desc::speedMin)
            .def_rw("speed_max", &Desc::speedMax)
            .def_rw("size_min", &Desc::sizeMin)
            .def_rw("size_max", &Desc::sizeMax)
            .def_rw("gravity", &Desc::gravity)
            .def_rw("drag", &Desc::drag, "Fraction of the velocity lost per second.")
            .def_prop_rw(
                "color_over_life",
                [](const Desc& d) {
                    return toKeys(d.colorOverLife.times, d.colorOverLife.colors, d.colorOverLife.count);
                },
                [](Desc& d, const std::vector<std::pair<float, glm::vec4>>& keys) {
                    fromKeys(keys, d.colorOverLife.times, d.colorOverLife.colors, d.colorOverLife.count);
                },
                "1 to 4 (life fraction, Vec4) keys.")
            .def_prop_rw(
                "size_over_life",
                [](const Desc& d) {
                    return toKeys(d.sizeOverLife.times, d.sizeOverLife.values, d.sizeOverLife.count);
                },
                [](Desc& d, const std::vector<std::pair<float, float>>& keys) {
                    fromKeys(keys, d.sizeOverLife.times, d.sizeOverLife.values, d.sizeOverLife.count);
                },
                "1 to 4 (life fraction, size multiplier) keys.")
            .def_prop_rw(
                "additive", [](const Desc& d) { return d.blend == mge::ParticleBlend::Additive; },
                [](Desc& d, bool additive) {
                    d.blend = additive ? mge::ParticleBlend::Additive : mge::ParticleBlend::Alpha;
                },
                "Additive blending (fire, sparks) instead of alpha.")
            .def_rw("seed", &Desc::seed, "Same seed and steps = same particles.");

        nb::class_<PyParticleEmitter>(m, "ParticleEmitter",
                                      "Particles stepped after on_update and drawn in the 3D pass while this "
                                      "object lives (keep a reference). Without an app, call update(dt).")
            .def(
                "__init__",
                [](PyParticleEmitter* self, const Desc& desc, mge::Application* app) {
                    new (self) PyParticleEmitter(desc, static_cast<PyApplication*>(app));
                },
                nb::arg("desc"), nb::arg("app") = nb::none())
            .def(
                "__init__",
                [](PyParticleEmitter* self, ParticlePreset preset, mge::Application* app) {
                    new (self) PyParticleEmitter(presetDesc(preset), static_cast<PyApplication*>(app));
                },
                nb::arg("preset"), nb::arg("app") = nb::none())
            .def_prop_rw("position", &PyParticleEmitter::position, &PyParticleEmitter::setPosition,
                         nb::rv_policy::copy, "Where it emits; setting it detaches it from its entity.")
            .def("attach", &PyParticleEmitter::attach, nb::arg("entity").none(),
                 "Emits from an entity's Transform (position and rotation); None goes back to `position`.")
            .def_prop_ro("attached", &PyParticleEmitter::attached)
            .def("burst", &PyParticleEmitter::burst, nb::arg("count"), "Emits `count` particles now.")
            .def(
                "play", [](PyParticleEmitter& e) { e.emitter().play(); }, "Starts or restarts emitting.")
            .def(
                "stop", [](PyParticleEmitter& e) { e.emitter().stop(); },
                "Stops emitting; living particles finish.")
            .def(
                "clear", [](PyParticleEmitter& e) { e.emitter().clear(); }, "Removes every particle.")
            .def("update", &PyParticleEmitter::update, nb::arg("dt"))
            .def_prop_ro("alive_count", [](const PyParticleEmitter& e) { return e.emitter().aliveCount(); })
            .def_prop_ro("emitting", [](const PyParticleEmitter& e) { return e.emitter().emitting(); })
            .def_prop_ro(
                "finished", [](const PyParticleEmitter& e) { return e.emitter().finished(); },
                "Emission over and every particle dead.");
    }

} // namespace mge::python

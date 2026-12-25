// glTF models and animation for Python (#383): Model, ModelInstance and AnimatorController, mirroring the C
// API's mge_model_* / mge_animation_* / mge_animator_* functions.
#include "Models.h"
#include "App.h"

#include <mge/core/anim/Morph.h>
#include <mge/gltf/GltfLoader.h>

#include <algorithm>
#include <filesystem>
#include <variant>

#include <nanobind/stl/variant.h>

namespace mge::python {

    namespace nb = nanobind;

    // --- PyModels ---

    std::shared_ptr<ModelData> PyModels::add(const std::optional<mge::GltfModel>& gltf,
                                             const std::string& what) {
        if (!gltf) throw EngineError("Can't load model " + what);
        auto data = std::make_shared<ModelData>();
        data->app = m_app;
        // Headless: the node tree, skins and clips without GPU data, so instances still animate
        data->model =
            m_app->gpu() ? mge::uploadModel(m_app->gpu()->device(), *gltf) : mge::modelStructure(*gltf);
        for (std::size_t i = 0; i < gltf->animations.size(); ++i) {
            const mge::GltfAnimation& animation = gltf->animations[i];
            data->clipNames.push_back(animation.name.empty() ? "clip" + std::to_string(i) : animation.name);
            float duration = 0.0f;
            for (const mge::GltfAnimationChannel& channel : animation.channels)
                if (!channel.times.empty()) duration = std::max(duration, channel.times.back());
            data->clipDurations.push_back(duration);
        }
        m_models.push_back(data);
        return data;
    }

    mge::Entity PyModels::instantiate(ModelData& model) {
        mge::Registry& registry = m_app->world().registry();
        ModelNodes instance;
        instance.root = registry.create();
        registry.add<mge::Transform>(instance.root, mge::Transform{});
        instance.nodes = mge::instantiateModel(registry, model.model);
        for (const mge::Entity e : instance.nodes.rootEntities)
            if (registry.valid(e)) registry.add<mge::Parent>(e, mge::Parent{instance.root});
        model.instances.push_back(std::move(instance));
        return model.instances.back().root;
    }

    namespace {
        void destroyNodes(mge::Registry& registry, const ModelNodes& instance) {
            for (const mge::Entity e : instance.nodes.entities)
                if (registry.valid(e)) registry.destroy(e);
            if (registry.valid(instance.root)) registry.destroy(instance.root);
        }
    } // namespace

    void PyModels::destroy(ModelData& model) {
        if (model.app != m_app) return;
        for (const ModelNodes& instance : model.instances) destroyNodes(m_app->world().registry(), instance);
        model.instances.clear();
        model.model.clear();
        model.app = nullptr;
        m_models.erase(std::remove_if(m_models.begin(), m_models.end(),
                                      [&](const auto& other) { return other.get() == &model; }),
                       m_models.end());
    }

    // Instances whose root the game destroyed lose their nodes too; models nobody uses are released
    void PyModels::prune() {
        mge::Registry& registry = m_app->world().registry();
        for (std::size_t i = 0; i < m_models.size();) {
            auto& instances = m_models[i]->instances;
            for (std::size_t k = 0; k < instances.size();) {
                if (registry.valid(instances[k].root)) {
                    ++k;
                    continue;
                }
                destroyNodes(registry, instances[k]);
                instances.erase(instances.begin() + std::ptrdiff_t(k));
            }
            if (instances.empty() && m_models[i].use_count() == 1)
                m_models.erase(m_models.begin() + std::ptrdiff_t(i));
            else
                ++i;
        }
    }

    void PyModels::prepare(float dt) {
        if (m_models.empty()) return;
        prune();
        mge::Registry& registry = m_app->world().registry();
        // Animators step here, after the game set their parameters in on_update; their events stay readable
        // until the next frame
        registry.each<mge::Animator>([&](mge::Entity, mge::Animator& animator) { animator.update(dt); });
        const std::size_t skinned = registry.count<mge::SkinnedModelComponent>();
        mge::updateSkinnedModels(registry, dt, skinned > 8 ? m_app->world().engineWorld().jobs() : nullptr);
        mge::TransformSystem::update(registry);
        if (!m_app->gpu()) return;
        if (!m_palette) m_palette = std::make_unique<mge::JointPalette>(m_app->gpu()->device());
        mge::prepareSkinnedModels(registry, *m_palette); // Uploads: before the scene pass opens
    }

    bool PyModels::any() const {
        return std::any_of(m_models.begin(), m_models.end(),
                           [](const auto& model) { return !model->instances.empty(); });
    }

    void PyModels::enqueue(mge::RenderQueue& queue) {
        mge::enqueueModelEntities(m_app->world().registry(), queue);
    }

    void PyModels::drawSkinned(mge::MeshRenderer& renderer) {
        if (m_palette) mge::drawSkinnedModels(m_app->world().registry(), renderer, *m_palette);
    }

    void PyModels::castSkinned(mge::ShadowPass& pass) {
        if (m_palette) mge::drawSkinnedModels(m_app->world().registry(), pass, *m_palette);
    }

    void PyModels::shutdown() {
        for (const auto& model : m_models) {
            model->model.clear(); // GPU buffers go before the device
            model->instances.clear();
            model->app = nullptr;
        }
        m_models.clear();
        m_palette.reset();
    }

    // --- Python classes ---

    namespace {
        PyApplication& appOf(mge::Application* app, const char* what) {
            auto* pyApp = app ? static_cast<PyApplication*>(app) : PyApplication::activeApp();
            if (!pyApp) throw EngineError(std::string(what) + ": no application");
            return *pyApp;
        }

        int findClip(const ModelData& data, const std::string& name) {
            const auto it = std::find(data.clipNames.begin(), data.clipNames.end(), name);
            return it == data.clipNames.end() ? -1 : int(it - data.clipNames.begin());
        }

        using Clip = std::variant<int, std::string>; // An index or a name
        int clipIndex(const ModelData& data, const Clip& clip) {
            if (const auto* name = std::get_if<std::string>(&clip)) {
                const int index = findClip(data, *name);
                if (index < 0) throw nb::key_error(("Unknown clip: " + *name).c_str());
                return index;
            }
            const int index = std::get<int>(clip);
            if (index < 0 || index >= int(data.clipNames.size())) throw nb::index_error("Clip out of range");
            return index;
        }

        class PyModelInstance {
        public:
            PyModelInstance(std::shared_ptr<ModelData> data, mge::Entity root)
                : m_data(std::move(data)), m_root(root) {}

            PyEntity entity() const { return PyEntity(m_root); }
            bool alive() const { return m_data->app && find(); }

            std::optional<PyEntity> findNode(const std::string& name) const {
                const ModelNodes& instance = checked();
                const auto& nodes = m_data->model.nodes;
                for (std::size_t i = 0; i < nodes.size() && i < instance.nodes.entities.size(); ++i)
                    if (nodes[i].name == name) return PyEntity(instance.nodes.entities[i]);
                return std::nullopt;
            }

            void play(const Clip& clip, bool loop, float speed) {
                const int index = clipIndex(*m_data, clip);
                for (const mge::Entity e : animatedEntities()) {
                    registry().remove<mge::Animator>(e); // They don't mix: the Animator would win
                    mge::AnimationPlayer player;
                    player.clip = index;
                    player.loop = loop;
                    player.speed = speed;
                    registry().remove<mge::AnimationPlayer>(e);
                    registry().add<mge::AnimationPlayer>(e, player);
                }
            }

            void stop() {
                if (!alive()) return;
                for (const mge::Entity e : find()->nodes.entities) registry().remove<mge::AnimationPlayer>(e);
            }

            float time() const {
                const auto* player = first<mge::AnimationPlayer>();
                return player ? player->time : 0.0f;
            }

            void attach(const mge::AnimatorController& controller) {
                if (controller.layers[0].states.empty())
                    throw nb::value_error("attach: the controller has no states");
                // A snapshot: later edits of the controller don't reach animators already attached
                const auto shared = std::make_shared<const mge::AnimatorController>(controller);
                for (const mge::Entity e : animatedEntities()) {
                    registry().remove<mge::AnimationPlayer>(e);
                    registry().remove<mge::Animator>(e);
                    registry().add<mge::Animator>(e, mge::Animator(shared));
                }
            }

            // The Animator parameter `name`, checked: the engine ignores unknown ones
            template <typename Fn>
            void setParameter(const std::string& name, mge::AnimatorParameterType type, Fn&& fn) {
                const ModelNodes& instance = checked();
                bool any = false;
                for (const mge::Entity e : instance.nodes.entities) {
                    auto* animator = registry().tryGet<mge::Animator>(e);
                    if (!animator) continue;
                    any = true;
                    const auto& parameters = animator->controller().parameters;
                    if (std::none_of(parameters.begin(), parameters.end(),
                                     [&](const auto& p) { return p.name == name && p.type == type; }))
                        throw nb::key_error(("No animator parameter of that type: " + name).c_str());
                    fn(*animator);
                }
                if (!any) throw EngineError("The model instance has no animator: call attach() first");
            }

            int state() const {
                const auto* animator = first<mge::Animator>();
                return animator ? animator->currentState(0) : -1;
            }
            std::optional<std::string> stateName() const {
                const auto* animator = first<mge::Animator>();
                if (!animator) return std::nullopt;
                return animator->currentStateDesc(0).name;
            }
            float normalizedTime() const {
                const auto* animator = first<mge::Animator>();
                return animator ? animator->normalizedTime(0) : 0.0f;
            }
            std::vector<std::string> events() const {
                std::vector<std::string> names;
                if (const auto* animator = first<mge::Animator>())
                    for (const mge::AnimationEvent& event : animator->events()) names.push_back(event.name);
                return names;
            }

            void destroy() {
                if (alive()) registry().destroy(m_root); // Its nodes go before the next draw
            }

        private:
            mge::Registry& registry() const { return m_data->app->world().registry(); }

            const ModelNodes* find() const {
                if (!registry().valid(m_root)) return nullptr;
                for (const ModelNodes& instance : m_data->instances)
                    if (instance.root == m_root) return &instance;
                return nullptr;
            }

            const ModelNodes& checked() const {
                const ModelNodes* instance = m_data->app ? find() : nullptr;
                if (!instance) throw EngineError("The model instance was destroyed");
                return *instance;
            }

            // The skinned / morphed nodes: the ones animation calls act on
            std::vector<mge::Entity> animatedEntities() const {
                std::vector<mge::Entity> out;
                for (const mge::Entity e : checked().nodes.entities)
                    if (registry().has<mge::SkinnedModelComponent>(e) || registry().has<mge::MorphWeights>(e))
                        out.push_back(e);
                if (out.empty()) throw EngineError("The model has no skinned or morphed nodes to animate");
                return out;
            }

            template <typename T> const T* first() const {
                if (!m_data->app) return nullptr;
                const ModelNodes* instance = find();
                if (!instance) return nullptr;
                for (const mge::Entity e : instance->nodes.entities)
                    if (const T* component = registry().tryGet<T>(e)) return component;
                return nullptr;
            }

            std::shared_ptr<ModelData> m_data;
            mge::Entity m_root;
        };

        struct PyModel {
            std::shared_ptr<ModelData> data;
        };

        // The default layer, which holds the states (as in the C API)
        mge::AnimatorLayer& layerOf(mge::AnimatorController& controller) {
            return controller.layers[0];
        }

        void checkState(const mge::AnimatorController& controller, int state) {
            if (state < 0 || state >= int(controller.layers[0].states.size()))
                throw nb::index_error("Unknown animator state");
        }
    } // namespace

    void initModels(nb::module_& m) {
        nb::class_<PyModelInstance>(m, "ModelInstance",
                                    "One copy of a Model in the world. Its nodes follow the Transform of "
                                    "`entity`; destroying that entity removes the instance.")
            .def_prop_ro("entity", &PyModelInstance::entity, "The root entity: move its Transform.")
            .def_prop_ro("is_alive", &PyModelInstance::alive)
            .def("find_node", &PyModelInstance::findNode, nb::arg("name"),
                 "The entity of a named node, or None.")
            .def("play", &PyModelInstance::play, nb::arg("clip"), nb::arg("loop") = true,
                 nb::arg("speed") = 1.0f,
                 "Plays a clip (index or name) on every skinned or morphed node; replaces an animator.")
            .def("stop", &PyModelInstance::stop, "Stops the clip and keeps the current pose.")
            .def_prop_ro("animation_time", &PyModelInstance::time, "Seconds played by play().")
            .def("attach", &PyModelInstance::attach, nb::arg("controller"),
                 "Runs a copy of the controller on the instance; replaces a playing clip.")
            .def(
                "set_float",
                [](PyModelInstance& self, const std::string& name, float value) {
                    self.setParameter(name, mge::AnimatorParameterType::Float,
                                      [&](mge::Animator& a) { a.setFloat(name, value); });
                },
                nb::arg("name"), nb::arg("value"))
            .def(
                "set_bool",
                [](PyModelInstance& self, const std::string& name, bool value) {
                    self.setParameter(name, mge::AnimatorParameterType::Bool,
                                      [&](mge::Animator& a) { a.setBool(name, value); });
                },
                nb::arg("name"), nb::arg("value"))
            .def(
                "set_trigger",
                [](PyModelInstance& self, const std::string& name) {
                    self.setParameter(name, mge::AnimatorParameterType::Trigger,
                                      [&](mge::Animator& a) { a.setTrigger(name); });
                },
                nb::arg("name"))
            .def_prop_ro("state", &PyModelInstance::state,
                         "Index of the animator's current state, -1 without an animator.")
            .def_prop_ro("state_name", &PyModelInstance::stateName)
            .def_prop_ro("normalized_time", &PyModelInstance::normalizedTime, "0 to 1 within the state.")
            .def_prop_ro("events", &PyModelInstance::events,
                         "Names of the events of the last step (valid until the next frame).")
            .def("destroy", &PyModelInstance::destroy);

        nb::class_<PyModel>(
            m, "Model", "A glTF model. Without a GPU it has its nodes, skins and clips but draws nothing.")
            .def_static(
                "load",
                [](const std::string& path, mge::Application* app) {
                    PyApplication& pyApp = appOf(app, "Model.load");
                    return PyModel{
                        pyApp.models().add(mge::loadGltfFile(std::filesystem::u8path(path)), path)};
                },
                nb::arg("path"), nb::arg("app") = nullptr,
                ".gltf or .glb, relative to the asset root (packs first). Raises EngineError.")
            .def_static(
                "load_memory",
                [](nb::bytes bytes, mge::Application* app) {
                    PyApplication& pyApp = appOf(app, "Model.load_memory");
                    return PyModel{pyApp.models().add(
                        mge::loadGltfFromMemory(reinterpret_cast<const std::uint8_t*>(bytes.c_str()),
                                                bytes.size()),
                        "from memory")};
                },
                nb::arg("data"), nb::arg("app") = nullptr)
            .def_prop_ro("is_alive", [](const PyModel& self) { return self.data->app != nullptr; })
            .def_prop_ro("node_count", [](const PyModel& self) { return self.data->model.nodes.size(); })
            .def_prop_ro("mesh_count", [](const PyModel& self) { return self.data->model.meshes.size(); })
            .def_prop_ro("clip_count", [](const PyModel& self) { return self.data->clipNames.size(); })
            .def_prop_ro(
                "clip_names", [](const PyModel& self) { return self.data->clipNames; },
                "The file's animations, in file order.")
            .def(
                "clip_duration",
                [](const PyModel& self, const Clip& clip) {
                    return self.data->clipDurations[std::size_t(clipIndex(*self.data, clip))];
                },
                nb::arg("clip"), "Seconds of a clip (index or name).")
            .def(
                "find_clip",
                [](const PyModel& self, const std::string& name) { return findClip(*self.data, name); },
                nb::arg("name"), "Index of a clip, -1 if unknown.")
            .def(
                "instantiate",
                [](const PyModel& self) {
                    if (!self.data->app) throw EngineError("Can't instantiate a destroyed model");
                    return PyModelInstance(self.data, self.data->app->models().instantiate(*self.data));
                },
                "Adds the model's entities to the app's world.")
            .def(
                "destroy",
                [](const PyModel& self) {
                    if (self.data->app) self.data->app->models().destroy(*self.data);
                },
                "Releases it and destroys its instances.");

        // --- Animator ---
        nb::enum_<mge::AnimatorParameterType>(m, "AnimatorParameter")
            .value("FLOAT", mge::AnimatorParameterType::Float)
            .value("BOOL", mge::AnimatorParameterType::Bool)
            .value("TRIGGER", mge::AnimatorParameterType::Trigger, "Reset by the transition that uses it.");
        nb::enum_<mge::AnimatorConditionOp>(m, "AnimatorCondition")
            .value("GREATER", mge::AnimatorConditionOp::Greater)
            .value("LESS", mge::AnimatorConditionOp::Less)
            .value("IS_TRUE", mge::AnimatorConditionOp::IsTrue)
            .value("IS_FALSE", mge::AnimatorConditionOp::IsFalse);

        using Controller = mge::AnimatorController;
        nb::class_<Controller>(m, "AnimatorController",
                               "A state machine of clips, built once and attached to model instances.")
            .def("__init__",
                 [](Controller* self) {
                     new (self) Controller();
                     self->addLayer("Base");
                 })
            .def(
                "add_parameter",
                [](Controller& self, const std::string& name, mge::AnimatorParameterType type) {
                    if (name.empty()) throw nb::value_error("The parameter needs a name");
                    for (const auto& p : self.parameters)
                        if (p.name == name) throw nb::value_error(("Duplicate parameter: " + name).c_str());
                    self.addParameter(name, type);
                },
                nb::arg("name"), nb::arg("type") = mge::AnimatorParameterType::Float)
            .def(
                "add_state",
                [](Controller& self, const std::string& name, int clip, float duration, float speed,
                   bool loop) {
                    if (duration <= 0.0f || speed < 0.0f)
                        throw nb::value_error("add_state: duration must be > 0 and speed >= 0");
                    mge::AnimatorState state;
                    state.name = name;
                    state.clip = clip;
                    state.duration = duration;
                    state.speed = speed;
                    state.loop = loop;
                    return layerOf(self).addState(std::move(state));
                },
                nb::arg("name"), nb::arg("clip"), nb::arg("duration"), nb::arg("speed") = 1.0f,
                nb::arg("loop") = true,
                "Returns the state's index (the first is the default). duration: Model.clip_duration(clip).")
            .def(
                "add_event",
                [](Controller& self, int state, float time, const std::string& name) {
                    checkState(self, state);
                    layerOf(self).states[std::size_t(state)].events.push_back({time, name});
                },
                nb::arg("state"), nb::arg("time"), nb::arg("name"),
                "A named event `time` seconds into the state, reported once per crossing.")
            .def(
                "set_default_state",
                [](Controller& self, int state) {
                    checkState(self, state);
                    layerOf(self).defaultState = state;
                },
                nb::arg("state"))
            .def(
                "add_transition",
                [](Controller& self, int from, int to, float duration, float exitTime) {
                    if (from != -1) checkState(self, from);
                    checkState(self, to);
                    if (from == to)
                        throw nb::value_error("add_transition: a state can't transition to itself");
                    mge::AnimatorLayer& layer = layerOf(self);
                    layer.addTransition(from, to, std::max(duration, 0.0f)).exitTime = exitTime;
                    return int(layer.transitions.size()) - 1;
                },
                nb::arg("from_state"), nb::arg("to_state"), nb::arg("duration") = 0.1f,
                nb::arg("exit_time") = -1.0f,
                "from_state -1 = any state; duration = crossfade seconds; exit_time = normalized time to "
                "wait "
                "for (below 0: none). Returns the transition's index.")
            .def(
                "add_condition",
                [](Controller& self, int transition, const std::string& parameter,
                   mge::AnimatorConditionOp op, float threshold) {
                    auto& transitions = layerOf(self).transitions;
                    if (transition < 0 || transition >= int(transitions.size()))
                        throw nb::index_error("Unknown animator transition");
                    if (std::none_of(self.parameters.begin(), self.parameters.end(),
                                     [&](const auto& p) { return p.name == parameter; }))
                        throw nb::key_error(("Unknown animator parameter: " + parameter).c_str());
                    transitions[std::size_t(transition)].conditions.push_back({parameter, op, threshold});
                },
                nb::arg("transition"), nb::arg("parameter"), nb::arg("op") = mge::AnimatorConditionOp::IsTrue,
                nb::arg("threshold") = 0.0f, "Every condition of a transition must hold.");
    }

} // namespace mge::python

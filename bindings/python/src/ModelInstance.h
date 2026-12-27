#pragma once

#include "App.h"

#include <mge/core/anim/Morph.h>

#include <algorithm>
#include <variant>

#include <nanobind/stl/variant.h>

// mge.ModelInstance, for Models.cpp, Acting.cpp and Staging.cpp
namespace mge::python {

    inline int findClip(const ModelData& data, const std::string& name) {
        const auto it = std::find(data.clipNames.begin(), data.clipNames.end(), name);
        return it == data.clipNames.end() ? -1 : int(it - data.clipNames.begin());
    }

    using Clip = std::variant<int, std::string>; // An index or a name
    inline int clipIndex(const ModelData& data, const Clip& clip) {
        if (const auto* name = std::get_if<std::string>(&clip)) {
            const int index = findClip(data, *name);
            if (index < 0) throw nanobind::key_error(("Unknown clip: " + *name).c_str());
            return index;
        }
        const int index = std::get<int>(clip);
        if (index < 0 || index >= int(data.clipNames.size()))
            throw nanobind::index_error("Clip out of range");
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
                throw nanobind::value_error("attach: the controller has no states");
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
                    throw nanobind::key_error(("No animator parameter of that type: " + name).c_str());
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

        mge::Registry& liveRegistry() const { // Raises EngineError once it is gone
            checked();
            return registry();
        }
        mge::Entity root() const { return m_root; }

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

    // Overlays, gestures, faces and mouths (#541-#544)
    void bindActing(nanobind::module_& m, nanobind::class_<PyModelInstance>& instance);
    void bindStaging(nanobind::module_& m, nanobind::class_<PyModelInstance>& instance);

} // namespace mge::python

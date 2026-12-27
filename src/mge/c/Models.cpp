// NOLINTBEGIN(readability-identifier-naming)
#include <mge/c/mge_c_internal.h>

#include <mge/core/Assets.h>
#include <mge/core/anim/Animator.h>
#include <mge/core/anim/Morph.h>
#include <mge/gltf/GltfLoader.h>
#include <mge/graphics/GpuModel.h>
#include <mge/graphics/JointPalette.h>
#include <mge/graphics/RenderQueue.h>

#include <algorithm>
#include <cstring>

// One instantiate() call: a root entity (the handle the game moves) parenting the model's root nodes
struct CModelInstance {
    mge::Entity root;
    mge::ModelInstance nodes;
};

struct mge_model {
    mge_app* app = nullptr; // nullptr once the app shut down (the model is then inert)
    mge::GpuModel model;
    std::vector<std::string> clipNames;
    std::vector<float> clipDurations;
    std::vector<CModelInstance> instances;
};

struct mge_animator_controller {
    mge::AnimatorController controller;
};

namespace {

    using mge::c_impl::setLastError;

    mge::Entity toEngineEntity(mge_entity e) {
        if (e == MGE_NULL_ENTITY || (e & 0xFFFFFFFFu) == 0xFFFFFFFFu) return mge::kNullEntity;
        return mge::Entity{static_cast<std::uint32_t>(e & 0xFFFFFFFFu), static_cast<std::uint32_t>(e >> 32)};
    }

    mge_entity fromEngineEntity(mge::Entity e) {
        if (e.isNull()) return MGE_NULL_ENTITY;
        return (static_cast<uint64_t>(e.generation) << 32) | static_cast<uint64_t>(e.index);
    }

    mge_model* finishLoad(mge_app* app, const std::optional<mge::GltfModel>& gltf, const char* what) {
        if (!gltf) {
            setLastError(std::string("mge_model_load: could not load ") + what);
            return nullptr;
        }
        auto* model = new mge_model();
        model->app = app;
        model->model = app->gpu ? mge::uploadModel(app->gpu->device(), *gltf) : mge::modelStructure(*gltf);
        for (std::size_t i = 0; i < gltf->animations.size(); ++i) {
            const mge::GltfAnimation& animation = gltf->animations[i];
            model->clipNames.push_back(animation.name.empty() ? "clip" + std::to_string(i) : animation.name);
            float duration = 0.0f;
            for (const mge::GltfAnimationChannel& channel : animation.channels)
                if (!channel.times.empty()) duration = std::max(duration, channel.times.back());
            model->clipDurations.push_back(duration);
        }
        app->models.push_back(model);
        return model;
    }

    // The instance whose root is `entity`, if any
    const CModelInstance* instanceOf(mge_app& app, mge::Entity entity) {
        for (const mge_model* model : app.models)
            for (const CModelInstance& instance : model->instances)
                if (instance.root == entity) return &instance;
        return nullptr;
    }

    // The entities an animation call acts on: the skinned / morphed nodes of the instance rooted at `entity`,
    // or `entity` itself (a node of an instance)
    std::vector<mge::Entity> animatedEntities(mge_app& app, mge::Entity entity) {
        mge::Registry& registry = app.world->registry();
        std::vector<mge::Entity> out;
        const auto animated = [&](mge::Entity e) {
            return registry.valid(e) &&
                   (registry.has<mge::SkinnedModelComponent>(e) || registry.has<mge::MorphWeights>(e));
        };
        if (const CModelInstance* instance = instanceOf(app, entity)) {
            for (const mge::Entity e : instance->nodes.entities)
                if (animated(e)) out.push_back(e);
        } else if (animated(entity)) {
            out.push_back(entity);
        }
        return out;
    }

    // The first Animator of the entity (or of its instance)
    mge::Animator* firstAnimator(mge_app* app, mge_entity entity) {
        if (!app || !app->world) return nullptr;
        mge::Registry& registry = app->world->registry();
        for (const mge::Entity e : animatedEntities(*app, toEngineEntity(entity)))
            if (mge::Animator* animator = registry.tryGet<mge::Animator>(e)) return animator;
        return nullptr;
    }

    template <typename Fn> bool forEachAnimator(mge_app* app, mge_entity entity, Fn&& fn) {
        if (!app || !app->world) return false;
        mge::Registry& registry = app->world->registry();
        bool any = false;
        for (const mge::Entity e : animatedEntities(*app, toEngineEntity(entity)))
            if (mge::Animator* animator = registry.tryGet<mge::Animator>(e)) {
                fn(*animator);
                any = true;
            }
        return any;
    }

    void destroyInstance(mge::Registry& registry, const CModelInstance& instance) {
        for (const mge::Entity e : instance.nodes.entities)
            if (registry.valid(e)) registry.destroy(e);
        if (registry.valid(instance.root)) registry.destroy(instance.root);
    }

    void destroyInstances(mge_model& model) {
        if (!model.app || !model.app->world) return;
        for (const CModelInstance& instance : model.instances)
            destroyInstance(model.app->world->registry(), instance);
        model.instances.clear();
    }

    // Instances whose root the game destroyed lose their nodes too (they would stay drawn at the origin)
    void pruneInstances(mge_app& app) {
        mge::Registry& registry = app.world->registry();
        for (mge_model* model : app.models) {
            auto& instances = model->instances;
            for (std::size_t i = 0; i < instances.size();) {
                if (registry.valid(instances[i].root)) {
                    ++i;
                    continue;
                }
                destroyInstance(registry, instances[i]);
                instances.erase(instances.begin() + std::ptrdiff_t(i));
            }
        }
    }

    bool anyModelEntity(mge::Registry& registry) {
        bool any = false;
        registry.each<mge::ModelMeshComponent>([&](mge::Entity, mge::ModelMeshComponent&) { any = true; });
        registry.each<mge::SkinnedModelComponent>(
            [&](mge::Entity, mge::SkinnedModelComponent&) { any = true; });
        return any;
    }

} // namespace

namespace mge::c_impl {

    void prepareModels(mge_app& app, float dt) {
        if (app.models.empty() || !app.world) return; // Nobody to act, either
        Registry& registry = app.world->registry();
        pruneInstances(app);
        // Animators step here, after the game set their parameters in on_update; their events stay readable
        // until the next frame
        registry.each<Animator>([&](Entity, Animator& animator) { animator.update(dt); });
        updateActing(app, dt);
        const std::size_t skinned = registry.count<SkinnedModelComponent>();
        updateSkinnedModels(registry, dt, skinned > 8 ? app.world->jobs() : nullptr);
        TransformSystem::update(registry);
        if (!app.gpu) return;
        if (!app.palette) app.palette = std::make_unique<JointPalette>(app.gpu->device());
        prepareSkinnedModels(registry, *app.palette); // Uploads: before the scene pass opens
    }

    bool anyModels(const mge_app& app) {
        return !app.models.empty() && app.world && anyModelEntity(app.world->registry());
    }

    void enqueueModels(mge_app& app, RenderQueue& queue) {
        if (anyModels(app)) enqueueModelEntities(app.world->registry(), queue);
    }

    void drawModels(mge_app& app, MeshRenderer& renderer, RenderQueue& queue, const CameraMatrices& camera) {
        if (!anyModels(app)) return;
        queue.sort(camera.position, -glm::vec3(glm::inverse(camera.view)[2]));
        renderer.submit(queue);
        if (app.palette) drawSkinnedModels(app.world->registry(), renderer, *app.palette);
    }

    void shutdownModels(mge_app& app) {
        for (mge_model* model : app.models) {
            model->model.clear(); // GPU buffers go before the device
            model->instances.clear();
            model->app = nullptr;
        }
        app.models.clear();
        app.palette.reset();
    }

} // namespace mge::c_impl

extern "C" {

/* --- Models --- */

MGE_C_API mge_model* mge_model_load(mge_app* app, const char* path) {
    if (!app || !path || !*path) {
        setLastError("mge_model_load: app and path are required");
        return nullptr;
    }
    return finishLoad(app, mge::loadGltfFile(std::filesystem::u8path(path)), path);
}

MGE_C_API mge_model* mge_model_load_memory(mge_app* app, const void* data, size_t size) {
    if (!app || !data || size == 0) {
        setLastError("mge_model_load_memory: app, data and size are required");
        return nullptr;
    }
    return finishLoad(app, mge::loadGltfFromMemory(static_cast<const std::uint8_t*>(data), size),
                      "the glTF data");
}

MGE_C_API void mge_model_destroy(mge_model* model) {
    if (!model) return;
    if (model->app) {
        destroyInstances(*model);
        auto& models = model->app->models;
        models.erase(std::remove(models.begin(), models.end(), model), models.end());
    }
    delete model;
}

MGE_C_API size_t mge_model_node_count(const mge_model* model) {
    return model ? model->model.nodes.size() : 0;
}

MGE_C_API size_t mge_model_mesh_count(const mge_model* model) {
    return model ? model->model.meshes.size() : 0;
}

MGE_C_API int32_t mge_model_clip_count(const mge_model* model) {
    return model ? static_cast<int32_t>(model->clipNames.size()) : 0;
}

MGE_C_API const char* mge_model_clip_name(const mge_model* model, int32_t clip) {
    if (!model || clip < 0 || static_cast<std::size_t>(clip) >= model->clipNames.size()) return nullptr;
    return model->clipNames[static_cast<std::size_t>(clip)].c_str();
}

MGE_C_API float mge_model_clip_duration(const mge_model* model, int32_t clip) {
    if (!model || clip < 0 || static_cast<std::size_t>(clip) >= model->clipDurations.size()) return 0.0f;
    return model->clipDurations[static_cast<std::size_t>(clip)];
}

MGE_C_API int32_t mge_model_find_clip(const mge_model* model, const char* name) {
    if (!model || !name) return -1;
    for (std::size_t i = 0; i < model->clipNames.size(); ++i)
        if (model->clipNames[i] == name) return static_cast<int32_t>(i);
    return -1;
}

MGE_C_API mge_entity mge_model_instantiate(mge_app* app, mge_model* model) {
    if (!app || !app->world || !model || model->app != app) {
        setLastError("mge_model_instantiate: invalid app or model");
        return MGE_NULL_ENTITY;
    }
    mge::Registry& registry = app->world->registry();
    CModelInstance instance;
    instance.root = registry.create();
    registry.add<mge::Transform>(instance.root, mge::Transform{});
    instance.nodes = mge::instantiateModel(registry, model->model);
    for (const mge::Entity e : instance.nodes.rootEntities)
        if (registry.valid(e)) registry.add<mge::Parent>(e, mge::Parent{instance.root});
    model->instances.push_back(std::move(instance));
    return fromEngineEntity(model->instances.back().root);
}

MGE_C_API mge_entity mge_model_find_node(mge_app* app, mge_entity root, const char* name) {
    if (!app || !name) return MGE_NULL_ENTITY;
    const mge::Entity rootEntity = toEngineEntity(root);
    for (const mge_model* model : app->models)
        for (const CModelInstance& instance : model->instances) {
            if (instance.root != rootEntity) continue;
            for (std::size_t i = 0; i < model->model.nodes.size() && i < instance.nodes.entities.size(); ++i)
                if (model->model.nodes[i].name == name) return fromEngineEntity(instance.nodes.entities[i]);
            return MGE_NULL_ENTITY;
        }
    return MGE_NULL_ENTITY;
}

/* --- Animation --- */

MGE_C_API mge_result mge_animation_play(mge_app* app, mge_entity entity, int32_t clip, bool loop,
                                        float speed) {
    if (!app || !app->world) return MGE_ERROR_INVALID_HANDLE;
    if (clip < 0) return MGE_ERROR_INVALID_ARGUMENT;
    const std::vector<mge::Entity> targets = animatedEntities(*app, toEngineEntity(entity));
    if (targets.empty()) {
        setLastError("mge_animation_play: the entity has no skinned or morphed model nodes");
        return MGE_ERROR_NOT_FOUND;
    }
    mge::Registry& registry = app->world->registry();
    for (const mge::Entity e : targets) {
        registry.remove<mge::Animator>(e); // A player and an Animator don't mix: the Animator would win
        mge::AnimationPlayer player;
        player.clip = clip;
        player.loop = loop;
        player.speed = speed;
        if (registry.has<mge::AnimationPlayer>(e))
            registry.get<mge::AnimationPlayer>(e) = player;
        else
            registry.add<mge::AnimationPlayer>(e, player);
    }
    return MGE_OK;
}

MGE_C_API void mge_animation_stop(mge_app* app, mge_entity entity) {
    if (!app || !app->world) return;
    for (const mge::Entity e : animatedEntities(*app, toEngineEntity(entity)))
        app->world->registry().remove<mge::AnimationPlayer>(e);
}

MGE_C_API float mge_animation_time(mge_app* app, mge_entity entity) {
    if (!app || !app->world) return 0.0f;
    mge::Registry& registry = app->world->registry();
    for (const mge::Entity e : animatedEntities(*app, toEngineEntity(entity)))
        if (const auto* player = registry.tryGet<mge::AnimationPlayer>(e)) return player->time;
    return 0.0f;
}

/* --- Animator --- */

MGE_C_API mge_animator_controller* mge_animator_controller_create(void) {
    auto* controller = new mge_animator_controller();
    controller->controller.addLayer("Base");
    return controller;
}

MGE_C_API void mge_animator_controller_destroy(mge_animator_controller* controller) {
    delete controller;
}

MGE_C_API mge_result mge_animator_add_parameter(mge_animator_controller* controller, const char* name,
                                                mge_animator_parameter_type type) {
    if (!controller || !name || !*name) return MGE_ERROR_INVALID_ARGUMENT;
    mge::AnimatorParameterType engineType = mge::AnimatorParameterType::Float;
    switch (type) {
    case MGE_ANIMATOR_FLOAT: engineType = mge::AnimatorParameterType::Float; break;
    case MGE_ANIMATOR_BOOL: engineType = mge::AnimatorParameterType::Bool; break;
    case MGE_ANIMATOR_TRIGGER: engineType = mge::AnimatorParameterType::Trigger; break;
    default: return MGE_ERROR_INVALID_ARGUMENT;
    }
    for (const auto& p : controller->controller.parameters)
        if (p.name == name) return MGE_ERROR_INVALID_ARGUMENT;
    controller->controller.addParameter(name, engineType);
    return MGE_OK;
}

MGE_C_API int32_t mge_animator_add_state(mge_animator_controller* controller, const char* name, int32_t clip,
                                         float duration, float speed, bool loop) {
    if (!controller || !name || duration <= 0.0f || speed < 0.0f) {
        setLastError("mge_animator_add_state: needs a name, duration > 0 and speed >= 0");
        return -1;
    }
    mge::AnimatorState state;
    state.name = name;
    state.clip = clip;
    state.duration = duration;
    state.speed = speed;
    state.loop = loop;
    return controller->controller.layers[0].addState(std::move(state));
}

MGE_C_API mge_result mge_animator_add_event(mge_animator_controller* controller, int32_t state, float time,
                                            const char* name) {
    if (!controller || !name) return MGE_ERROR_INVALID_ARGUMENT;
    auto& states = controller->controller.layers[0].states;
    if (state < 0 || static_cast<std::size_t>(state) >= states.size()) return MGE_ERROR_INVALID_ARGUMENT;
    states[static_cast<std::size_t>(state)].events.push_back({time, name});
    return MGE_OK;
}

MGE_C_API mge_result mge_animator_set_default_state(mge_animator_controller* controller, int32_t state) {
    if (!controller) return MGE_ERROR_INVALID_ARGUMENT;
    auto& layer = controller->controller.layers[0];
    if (state < 0 || static_cast<std::size_t>(state) >= layer.states.size())
        return MGE_ERROR_INVALID_ARGUMENT;
    layer.defaultState = state;
    return MGE_OK;
}

MGE_C_API int32_t mge_animator_add_transition(mge_animator_controller* controller, int32_t from, int32_t to,
                                              float duration, float exit_time) {
    if (!controller) return -1;
    auto& layer = controller->controller.layers[0];
    const auto count = static_cast<int32_t>(layer.states.size());
    if (from < -1 || from >= count || to < 0 || to >= count || from == to) {
        setLastError("mge_animator_add_transition: unknown state (from -1 = any state, never to itself)");
        return -1;
    }
    mge::AnimatorTransition& transition = layer.addTransition(from, to, std::max(duration, 0.0f));
    transition.exitTime = exit_time;
    return static_cast<int32_t>(layer.transitions.size()) - 1;
}

MGE_C_API mge_result mge_animator_add_condition(mge_animator_controller* controller, int32_t transition,
                                                const char* parameter, mge_animator_condition op,
                                                float threshold) {
    if (!controller || !parameter) return MGE_ERROR_INVALID_ARGUMENT;
    auto& transitions = controller->controller.layers[0].transitions;
    if (transition < 0 || static_cast<std::size_t>(transition) >= transitions.size())
        return MGE_ERROR_INVALID_ARGUMENT;
    const auto& params = controller->controller.parameters;
    if (std::none_of(params.begin(), params.end(), [&](const auto& p) { return p.name == parameter; })) {
        setLastError(std::string("mge_animator_add_condition: unknown parameter ") + parameter);
        return MGE_ERROR_NOT_FOUND;
    }
    mge::AnimatorCondition condition;
    condition.parameter = parameter;
    condition.threshold = threshold;
    switch (op) {
    case MGE_ANIMATOR_GREATER: condition.op = mge::AnimatorConditionOp::Greater; break;
    case MGE_ANIMATOR_LESS: condition.op = mge::AnimatorConditionOp::Less; break;
    case MGE_ANIMATOR_IS_TRUE: condition.op = mge::AnimatorConditionOp::IsTrue; break;
    case MGE_ANIMATOR_IS_FALSE: condition.op = mge::AnimatorConditionOp::IsFalse; break;
    default: return MGE_ERROR_INVALID_ARGUMENT;
    }
    transitions[static_cast<std::size_t>(transition)].conditions.push_back(std::move(condition));
    return MGE_OK;
}

MGE_C_API mge_result mge_animator_attach(mge_app* app, mge_entity entity,
                                         const mge_animator_controller* controller) {
    if (!app || !app->world || !controller) return MGE_ERROR_INVALID_ARGUMENT;
    if (controller->controller.layers[0].states.empty()) {
        setLastError("mge_animator_attach: the controller has no states");
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    const std::vector<mge::Entity> targets = animatedEntities(*app, toEngineEntity(entity));
    if (targets.empty()) {
        setLastError("mge_animator_attach: the entity has no skinned or morphed model nodes");
        return MGE_ERROR_NOT_FOUND;
    }
    // A snapshot: later edits of the controller don't reach animators already attached
    const auto shared = std::make_shared<const mge::AnimatorController>(controller->controller);
    mge::Registry& registry = app->world->registry();
    for (const mge::Entity e : targets) {
        registry.remove<mge::AnimationPlayer>(e);
        if (registry.has<mge::Animator>(e))
            registry.get<mge::Animator>(e) = mge::Animator(shared);
        else
            registry.add<mge::Animator>(e, mge::Animator(shared));
    }
    return MGE_OK;
}

MGE_C_API void mge_animator_set_float(mge_app* app, mge_entity entity, const char* name, float value) {
    if (name) forEachAnimator(app, entity, [&](mge::Animator& a) { a.setFloat(name, value); });
}

MGE_C_API void mge_animator_set_bool(mge_app* app, mge_entity entity, const char* name, bool value) {
    if (name) forEachAnimator(app, entity, [&](mge::Animator& a) { a.setBool(name, value); });
}

MGE_C_API void mge_animator_set_trigger(mge_app* app, mge_entity entity, const char* name) {
    if (name) forEachAnimator(app, entity, [&](mge::Animator& a) { a.setTrigger(name); });
}

MGE_C_API int32_t mge_animator_current_state(mge_app* app, mge_entity entity) {
    const mge::Animator* animator = firstAnimator(app, entity);
    return animator ? animator->currentState(0) : -1;
}

MGE_C_API const char* mge_animator_current_state_name(mge_app* app, mge_entity entity) {
    const mge::Animator* animator = firstAnimator(app, entity);
    return animator ? animator->currentStateDesc(0).name.c_str() : nullptr;
}

MGE_C_API float mge_animator_normalized_time(mge_app* app, mge_entity entity) {
    const mge::Animator* animator = firstAnimator(app, entity);
    return animator ? animator->normalizedTime(0) : 0.0f;
}

MGE_C_API size_t mge_animator_event_count(mge_app* app, mge_entity entity) {
    const mge::Animator* animator = firstAnimator(app, entity);
    return animator ? animator->events().size() : 0;
}

MGE_C_API const char* mge_animator_event_name(mge_app* app, mge_entity entity, size_t index) {
    const mge::Animator* animator = firstAnimator(app, entity);
    if (!animator || index >= animator->events().size()) return nullptr;
    return animator->events()[index].name.c_str();
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)

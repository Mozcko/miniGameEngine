// NOLINTBEGIN(readability-identifier-naming)
#include <mge/c/mge_c_internal.h>

#include <mge/core/Camera2D.h>
#include <mge/core/EventBus.h>
#include <mge/core/Particles.h>
#include <mge/core/Sequence.h>
#include <mge/core/ChaseCamera.h>
#include <mge/core/ThirdPersonCamera.h>
#include <mge/core/Tween.h>
#include <mge/graphics/GpuParticles.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cstring>
#include <memory>
#include <variant>

struct mge_particle_emitter {
    mge_app* app = nullptr; // nullptr once the app shut down
    std::variant<mge::ParticleEmitter, mge::GpuParticleEmitter> emitter;
    glm::vec3 position{0.0f};
    mge_entity attached = MGE_NULL_ENTITY;
};

struct mge_sequence {
    mge_app* app = nullptr;
    mge::Sequence sequence;
    bool playing = false;
};

struct mge_third_person_camera {
    mge::ThirdPersonCamera camera;
};

struct mge_chase_camera {
    mge::ChaseCamera camera;
};

struct mge_camera2d {
    mge::Camera2D camera;
};

namespace {

    // The payload of an integer-typed C event
    struct CEvent {
        std::uint32_t type = 0;
        std::vector<std::uint8_t> bytes;
    };

    mge::Entity toEngineEntity(mge_entity e) {
        if (e == MGE_NULL_ENTITY || (e & 0xFFFFFFFFu) == 0xFFFFFFFFu) return mge::kNullEntity;
        return mge::Entity{static_cast<std::uint32_t>(e & 0xFFFFFFFFu), static_cast<std::uint32_t>(e >> 32)};
    }

    glm::vec3 vec3Of(const float* v) {
        return {v[0], v[1], v[2]};
    }
    glm::vec4 vec4Of(const float* v) {
        return {v[0], v[1], v[2], v[3]};
    }
    void store(const glm::vec3& v, float* out) {
        out[0] = v.x;
        out[1] = v.y;
        out[2] = v.z;
    }

    template <typename T> bool readStruct(const T* in, T& out, const char* name) {
        if (!in) return true;
        if (in->struct_size < sizeof(size_t)) {
            mge::c_impl::setLastError(std::string("Invalid ") + name + ".struct_size: set it to sizeof(" +
                                      name + ")");
            return false;
        }
        std::memcpy(&out, in, std::min(in->struct_size, sizeof(T)));
        out.struct_size = sizeof(T);
        return true;
    }

    // --- Camera rigs ---

    glm::quat quatOf(const float q[4]) {
        const glm::quat rotation(q[3], q[0], q[1], q[2]);
        const float length = glm::length(rotation);
        return length > 1e-6f ? rotation / length : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    }

    template <typename Rig> glm::mat4 viewOf(const Rig& rig) {
        mge::Transform transform;
        rig.apply(transform);
        return glm::inverse(glm::translate(glm::mat4(1.0f), transform.position) *
                            glm::mat4_cast(transform.rotation));
    }

    float aspectOf(const mge_app& app) {
        const mge::GpuFrame* frame = app.gpu ? app.gpu->frame() : nullptr;
        return frame && frame->height > 0 ? float(frame->width) / float(frame->height) : 16.0f / 9.0f;
    }

    // Writes the entity's Transform, if there's one to write
    template <typename Rig> void applyTo(const Rig& rig, const mge_app& app, mge_entity entity) {
        if (entity == MGE_NULL_ENTITY || !app.world) return;
        const mge::Entity e = toEngineEntity(entity);
        mge::Registry& registry = app.world->registry();
        if (!registry.valid(e)) return;
        if (!registry.has<mge::Transform>(e)) registry.add<mge::Transform>(e);
        rig.apply(registry.get<mge::Transform>(e));
    }

    mge::ParticleEmitterDesc presetDesc(mge_particle_preset preset) {
        switch (preset) {
        case MGE_PARTICLES_SPARKS: return mge::particles::sparks();
        case MGE_PARTICLES_FIRE: return mge::particles::fire();
        case MGE_PARTICLES_SMOKE: return mge::particles::smoke();
        case MGE_PARTICLES_EXPLOSION: return mge::particles::explosion();
        case MGE_PARTICLES_RAIN: return mge::particles::rain();
        }
        return {};
    }

    void toParams(const mge::ParticleEmitterDesc& d, mge_particle_params& p) {
        std::memset(&p, 0, sizeof(p));
        p.struct_size = sizeof(p);
        p.capacity = d.capacity;
        p.rate = d.rate;
        p.burst_count = d.burstCount;
        p.burst_interval = d.burstInterval;
        p.duration = d.duration;
        p.loop = d.loop;
        p.shape = static_cast<mge_particle_shape>(d.shape);
        store(d.direction, p.direction);
        p.cone_angle = d.coneAngle;
        p.radius = d.radius;
        store(d.boxHalfExtents, p.box_half_extents);
        p.life_min = d.lifeMin;
        p.life_max = d.lifeMax;
        p.speed_min = d.speedMin;
        p.speed_max = d.speedMax;
        p.size_min = d.sizeMin;
        p.size_max = d.sizeMax;
        store(d.gravity, p.gravity);
        p.drag = d.drag;
        const glm::vec4 start = d.colorOverLife.evaluate(0.0f), end = d.colorOverLife.evaluate(1.0f);
        std::memcpy(p.color_start, &start, sizeof(p.color_start));
        std::memcpy(p.color_end, &end, sizeof(p.color_end));
        p.size_end = d.sizeOverLife.evaluate(1.0f) / std::max(d.sizeOverLife.evaluate(0.0f), 1e-6f);
        p.additive = d.blend == mge::ParticleBlend::Additive;
        p.seed = d.seed;
        const mge::ParticleCollision collision;
        p.collide_bounce = collision.bounce;
        p.collide_friction = collision.friction;
        p.collide_thickness = collision.thickness;
    }

    // Params → desc, keeping the preset's multi-key curves when the params still describe them
    mge::ParticleEmitterDesc fromParams(const mge_particle_params& p, mge::ParticleEmitterDesc d) {
        d.capacity = std::max<std::uint32_t>(p.capacity, 1u);
        d.rate = p.rate;
        d.burstCount = p.burst_count;
        d.burstInterval = p.burst_interval;
        d.duration = p.duration;
        d.loop = p.loop;
        d.shape = static_cast<mge::EmitterShape>(std::clamp(static_cast<int>(p.shape), 0, 3));
        d.direction = vec3Of(p.direction);
        d.coneAngle = p.cone_angle;
        d.radius = p.radius;
        d.boxHalfExtents = vec3Of(p.box_half_extents);
        d.lifeMin = p.life_min;
        d.lifeMax = p.life_max;
        d.speedMin = p.speed_min;
        d.speedMax = p.speed_max;
        d.sizeMin = p.size_min;
        d.sizeMax = p.size_max;
        d.gravity = vec3Of(p.gravity);
        d.drag = p.drag;
        mge_particle_params current;
        toParams(d, current);
        if (std::memcmp(current.color_start, p.color_start, sizeof(p.color_start)) != 0 ||
            std::memcmp(current.color_end, p.color_end, sizeof(p.color_end)) != 0)
            d.colorOverLife = mge::ParticleGradient::fade(vec4Of(p.color_start), vec4Of(p.color_end));
        if (current.size_end != p.size_end) d.sizeOverLife = mge::ParticleCurve::linear(1.0f, p.size_end);
        d.blend = p.additive ? mge::ParticleBlend::Additive : mge::ParticleBlend::Alpha;
        d.seed = p.seed;
        return d;
    }

    // params: null for a preset, which is on the CPU
    mge_particle_emitter* createEmitter(mge_app* app, const mge::ParticleEmitterDesc& desc,
                                        const mge_particle_params* params = nullptr) {
        if (!app) {
            mge::c_impl::setLastError("mge_particles_create: app is NULL");
            return nullptr;
        }
        auto* emitter = new mge_particle_emitter{app, mge::ParticleEmitter{}};
        if (params && params->gpu && app->gpu) {
            mge::GpuParticleEmitter gpu(app->gpu->device(), desc);
            gpu.collision = {params->collide, params->collide_bounce, params->collide_friction,
                             params->collide_thickness, params->collide_dies};
            if (gpu.valid()) emitter->emitter = std::move(gpu); // Else on the CPU
        }
        if (auto* cpu = std::get_if<mge::ParticleEmitter>(&emitter->emitter))
            *cpu = mge::ParticleEmitter(desc);
        app->emitters.push_back(emitter);
        return emitter;
    }

    // Living particles, at most
    std::size_t aliveIn(const mge_particle_emitter& e) {
        if (const auto* gpu = std::get_if<mge::GpuParticleEmitter>(&e.emitter)) return gpu->aliveAtMost();
        return std::get<mge::ParticleEmitter>(e.emitter).aliveCount();
    }

    // The emitter's pose this frame: its entity's Transform when attached (and still alive)
    glm::vec3 emitterOrigin(mge_particle_emitter& e, glm::quat& rotation) {
        rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        if (e.attached == MGE_NULL_ENTITY || !e.app || !e.app->world) return e.position;
        glm::vec3 position = e.position;
        mge::worldPose(e.app->world->registry(), toEngineEntity(e.attached), position, rotation);
        return position;
    }

    template <typename T> void removeFrom(std::vector<T*>& list, T* item) {
        list.erase(std::remove(list.begin(), list.end(), item), list.end());
    }

} // namespace

namespace mge::c_impl {

    void updateEffects(mge_app& app, float dt) {
        for (mge_particle_emitter* e : app.emitters) {
            glm::quat rotation;
            const glm::vec3 origin = emitterOrigin(*e, rotation);
            std::visit([&](auto& emitter) { emitter.update(dt, origin, rotation); }, e->emitter);
        }
        // Copy: a step may destroy or create sequences
        const std::vector<mge_sequence*> sequences = app.sequences;
        for (mge_sequence* s : sequences)
            if (std::find(app.sequences.begin(), app.sequences.end(), s) != app.sequences.end() && s->playing)
                s->playing = s->sequence.update(dt);
    }

    bool anyEffects(const mge_app& app) {
        return std::any_of(app.emitters.begin(), app.emitters.end(),
                           [](const mge_particle_emitter* e) { return aliveIn(*e) > 0; });
    }

    void simulateEffects(mge_app& app, CommandBuffer& cmd) {
        for (mge_particle_emitter* e : app.emitters) {
            auto* gpu = std::get_if<GpuParticleEmitter>(&e->emitter);
            if (!gpu) continue;
            if (!app.gpuParticleRenderer)
                app.gpuParticleRenderer =
                    std::make_unique<GpuParticleRenderer>(app.gpu->device(), sceneFormat(app));
            app.gpuParticleRenderer->simulate(cmd, *gpu, &app.meshRenderer->sceneDepth());
        }
    }

    void drawEffects(mge_app& app, MeshRenderer& renderer, const CameraMatrices& camera) {
        if (!anyEffects(app)) return;
        if (!app.particleRenderer)
            app.particleRenderer = std::make_unique<ParticleRenderer>(app.gpu->device(), sceneFormat(app));
        const glm::mat4 invView = glm::inverse(camera.view);
        const glm::vec3 right(invView[0]), up(invView[1]);
        for (const mge_particle_emitter* e : app.emitters)
            if (const auto* cpu = std::get_if<ParticleEmitter>(&e->emitter))
                app.particleRenderer->add(*cpu, camera.position, right, up);
        app.particleRenderer->flush(renderer);
        if (!app.gpuParticleRenderer) return;
        for (mge_particle_emitter* e : app.emitters)
            if (auto* gpu = std::get_if<GpuParticleEmitter>(&e->emitter))
                app.gpuParticleRenderer->draw(renderer, *gpu, camera);
    }

    void shutdownEffects(mge_app& app) {
        for (mge_particle_emitter* e : app.emitters) {
            e->app = nullptr;
            if (std::holds_alternative<GpuParticleEmitter>(e->emitter)) e->emitter = ParticleEmitter{};
        }
        for (mge_sequence* s : app.sequences) s->app = nullptr;
        app.emitters.clear();
        app.sequences.clear();
        app.particleRenderer.reset();
        app.gpuParticleRenderer.reset();
    }

} // namespace mge::c_impl

extern "C" {

/* --- Particles --- */

MGE_C_API void mge_particle_params_preset(mge_particle_params* params, mge_particle_preset preset) {
    if (params) toParams(presetDesc(preset), *params);
}

MGE_C_API mge_particle_emitter* mge_particles_create(mge_app* app, const mge_particle_params* params) {
    mge_particle_params local;
    toParams(mge::ParticleEmitterDesc{}, local);
    if (!readStruct(params, local, "mge_particle_params")) return nullptr;
    return createEmitter(app, fromParams(local, mge::ParticleEmitterDesc{}), &local);
}

MGE_C_API mge_particle_emitter* mge_particles_create_preset(mge_app* app, mge_particle_preset preset) {
    return createEmitter(app, presetDesc(preset));
}

MGE_C_API void mge_particles_destroy(mge_particle_emitter* emitter) {
    if (!emitter) return;
    if (emitter->app) removeFrom(emitter->app->emitters, emitter);
    delete emitter;
}

MGE_C_API void mge_particles_set_position(mge_particle_emitter* emitter, const float position[3]) {
    if (!emitter || !position) return;
    emitter->position = vec3Of(position);
    emitter->attached = MGE_NULL_ENTITY;
}

MGE_C_API void mge_particles_attach(mge_particle_emitter* emitter, mge_entity entity) {
    if (emitter) emitter->attached = entity;
}

MGE_C_API void mge_particles_burst(mge_particle_emitter* emitter, int32_t count) {
    if (!emitter || count <= 0) return;
    glm::quat rotation;
    const glm::vec3 origin = emitterOrigin(*emitter, rotation);
    std::visit([&](auto& e) { e.burst(count, origin, rotation); }, emitter->emitter);
}

MGE_C_API void mge_particles_play(mge_particle_emitter* emitter) {
    if (emitter) std::visit([](auto& e) { e.play(); }, emitter->emitter);
}

MGE_C_API void mge_particles_stop(mge_particle_emitter* emitter) {
    if (emitter) std::visit([](auto& e) { e.stop(); }, emitter->emitter);
}

MGE_C_API size_t mge_particles_alive(const mge_particle_emitter* emitter) {
    return emitter ? aliveIn(*emitter) : 0;
}

MGE_C_API bool mge_particles_finished(const mge_particle_emitter* emitter) {
    return !emitter || std::visit([](const auto& e) { return e.finished(); }, emitter->emitter);
}

/* --- Tweens --- */

MGE_C_API float mge_ease_apply(mge_ease ease, float t) {
    const int curve = std::clamp(static_cast<int>(ease), 0, static_cast<int>(mge::ease::Ease::Count) - 1);
    return mge::ease::apply(static_cast<mge::ease::Ease>(curve), t);
}

MGE_C_API mge_tween_id mge_tween_play(mge_app* app, const mge_tween_desc* desc) {
    if (!app || !app->app || !desc) {
        mge::c_impl::setLastError("mge_tween_play: app and desc are required");
        return MGE_INVALID_TWEEN;
    }
    mge_tween_desc d{};
    d.struct_size = sizeof(d);
    if (!readStruct(desc, d, "mge_tween_desc")) return MGE_INVALID_TWEEN;
    const int curve = std::clamp(static_cast<int>(d.ease), 0, static_cast<int>(mge::ease::Ease::Count) - 1);
    mge::Tween<float> tween(d.from, d.to, d.duration, static_cast<mge::ease::Ease>(curve));
    tween.setDelay(d.delay);
    tween.setLoops(d.plays == 0 ? 1 : d.plays, d.yoyo ? mge::TweenLoop::Yoyo : mge::TweenLoop::Restart);
    void* userData = d.user_data;
    // on_complete runs after the final on_update (the core calls onComplete inside update(), before the value
    // is applied): bindings release their callbacks in on_complete, which used to drop the final value
    auto completed = std::make_shared<bool>(false);
    if (d.on_complete) tween.onComplete([completed] { *completed = true; });
    std::function<void(const float&)> apply;
    if (d.on_update || d.on_complete) {
        auto* onUpdate = d.on_update;
        auto* onComplete = d.on_complete;
        apply = [onUpdate, onComplete, userData, completed](const float& value) {
            if (onUpdate) onUpdate(value, userData);
            if (onComplete && *completed) {
                *completed = false;
                onComplete(userData);
            }
        };
    }
    return app->app->tweens().play(std::move(tween), std::move(apply),
                                   d.unscaled ? mge::TimeChannel::Unscaled : mge::TimeChannel::Scaled);
}

MGE_C_API bool mge_tween_cancel(mge_app* app, mge_tween_id tween) {
    return app && app->app && app->app->tweens().cancel(tween);
}

MGE_C_API bool mge_tween_is_active(mge_app* app, mge_tween_id tween) {
    return app && app->app && app->app->tweens().isActive(tween);
}

MGE_C_API size_t mge_tween_count(mge_app* app) {
    return app && app->app ? app->app->tweens().count() : 0;
}

/* --- Sequences --- */

MGE_C_API mge_sequence* mge_sequence_create(mge_app* app) {
    if (!app) return nullptr;
    auto* sequence = new mge_sequence{app, {}, false};
    app->sequences.push_back(sequence);
    return sequence;
}

MGE_C_API void mge_sequence_destroy(mge_sequence* sequence) {
    if (!sequence) return;
    if (sequence->app) removeFrom(sequence->app->sequences, sequence);
    delete sequence;
}

MGE_C_API void mge_sequence_wait(mge_sequence* sequence, float seconds) {
    if (sequence) sequence->sequence.wait(seconds);
}

MGE_C_API void mge_sequence_call(mge_sequence* sequence, void (*fn)(void* user_data), void* user_data) {
    if (sequence && fn) sequence->sequence.call([fn, user_data] { fn(user_data); });
}

MGE_C_API void mge_sequence_during(mge_sequence* sequence, float seconds,
                                   void (*fn)(float t, void* user_data), void* user_data) {
    if (sequence && fn) sequence->sequence.during(seconds, [fn, user_data](float t) { fn(t, user_data); });
}

MGE_C_API void mge_sequence_wait_until(mge_sequence* sequence, bool (*condition)(void* user_data),
                                       void* user_data) {
    if (sequence && condition)
        sequence->sequence.waitUntil([condition, user_data] { return condition(user_data); });
}

MGE_C_API void mge_sequence_set_loop(mge_sequence* sequence, bool loop) {
    if (sequence) sequence->sequence.setLoop(loop);
}

MGE_C_API void mge_sequence_play(mge_sequence* sequence) {
    if (!sequence) return;
    sequence->sequence.restart();
    sequence->playing = true;
}

MGE_C_API void mge_sequence_stop(mge_sequence* sequence) {
    if (!sequence) return;
    sequence->sequence.stop();
    sequence->playing = false;
}

MGE_C_API bool mge_sequence_finished(const mge_sequence* sequence) {
    return !sequence || sequence->sequence.finished();
}

/* --- Events --- */

MGE_C_API mge_subscription mge_event_subscribe(mge_app* app, uint32_t type, mge_event_fn fn,
                                               void* user_data) {
    if (!app || !app->app || !fn) return 0;
    return app->app->events().subscribe<CEvent>([type, fn, user_data](const CEvent& event) {
        if (event.type == type) fn(event.type, event.bytes.data(), event.bytes.size(), user_data);
    });
}

MGE_C_API bool mge_event_unsubscribe(mge_app* app, mge_subscription subscription) {
    return app && app->app && app->app->events().unsubscribe(subscription);
}

MGE_C_API void mge_event_emit(mge_app* app, uint32_t type, const void* payload, size_t size) {
    if (!app || !app->app) return;
    const auto* bytes = static_cast<const std::uint8_t*>(payload);
    app->app->events().emit(
        CEvent{type, bytes ? std::vector<std::uint8_t>(bytes, bytes + size) : std::vector<std::uint8_t>()});
}

MGE_C_API void mge_event_publish(mge_app* app, uint32_t type, const void* payload, size_t size) {
    if (!app || !app->app) return;
    const auto* bytes = static_cast<const std::uint8_t*>(payload);
    app->app->events().publish(
        CEvent{type, bytes ? std::vector<std::uint8_t>(bytes, bytes + size) : std::vector<std::uint8_t>()});
}

/* --- Third-person camera --- */

MGE_C_API void mge_third_person_config_default(mge_third_person_config* config) {
    if (!config) return;
    const mge::ThirdPersonCameraConfig d;
    std::memset(config, 0, sizeof(*config));
    config->struct_size = sizeof(*config);
    store(d.pivotOffset, config->pivot_offset);
    config->distance = d.distance;
    config->min_distance = d.minDistance;
    config->max_distance = d.maxDistance;
    config->min_pitch = d.minPitch;
    config->max_pitch = d.maxPitch;
    config->sensitivity = d.sensitivity;
    config->follow_smoothing = d.followSmoothing;
    config->rotation_smoothing = d.rotationSmoothing;
    config->invert_y = d.invertY;
}

MGE_C_API mge_third_person_camera* mge_third_person_camera_create(const mge_third_person_config* config,
                                                                  float yaw_degrees, float pitch_degrees) {
    mge_third_person_config c;
    mge_third_person_config_default(&c);
    if (!readStruct(config, c, "mge_third_person_config")) return nullptr;
    mge::ThirdPersonCameraConfig d;
    d.pivotOffset = vec3Of(c.pivot_offset);
    d.distance = c.distance;
    d.minDistance = c.min_distance;
    d.maxDistance = c.max_distance;
    d.minPitch = c.min_pitch;
    d.maxPitch = c.max_pitch;
    d.sensitivity = c.sensitivity;
    d.followSmoothing = c.follow_smoothing;
    d.rotationSmoothing = c.rotation_smoothing;
    d.invertY = c.invert_y;
    return new mge_third_person_camera{mge::ThirdPersonCamera(d, yaw_degrees, pitch_degrees)};
}

MGE_C_API void mge_third_person_camera_destroy(mge_third_person_camera* camera) {
    delete camera;
}

MGE_C_API void mge_third_person_camera_update(mge_third_person_camera* camera, float dt,
                                              const float target[3], float look_x, float look_y, float zoom) {
    if (!camera || !target) return;
    camera->camera.update(dt, vec3Of(target), mge::ThirdPersonCameraInput{look_x, look_y, zoom});
}

MGE_C_API void mge_third_person_camera_snap(mge_third_person_camera* camera, const float target[3]) {
    if (camera && target) camera->camera.snap(vec3Of(target));
}

MGE_C_API void mge_third_person_camera_position(const mge_third_person_camera* camera,
                                                float out_position[3]) {
    if (camera && out_position) store(camera->camera.position(), out_position);
}

MGE_C_API void mge_third_person_camera_flat_forward(const mge_third_person_camera* camera, float out[3]) {
    if (camera && out) store(camera->camera.flatForward(), out);
}

MGE_C_API void mge_third_person_camera_right(const mge_third_person_camera* camera, float out[3]) {
    if (camera && out) store(camera->camera.right(), out);
}

MGE_C_API void mge_third_person_camera_view(const mge_third_person_camera* camera, float out_view[16]) {
    if (!camera || !out_view) return;
    std::memcpy(out_view, glm::value_ptr(viewOf(camera->camera)), sizeof(float) * 16);
}

MGE_C_API void mge_third_person_camera_apply(const mge_third_person_camera* camera, mge_app* app,
                                             mge_entity entity) {
    if (!camera || !app) return;
    app->viewMatrix = viewOf(camera->camera);
    if (app->projMatrix == glm::mat4(1.0f)) {
        app->projMatrix = glm::perspectiveRH_ZO(glm::radians(60.0f), aspectOf(*app), 0.1f, 500.0f);
    }
    app->customCamera = true;
    applyTo(camera->camera, *app, entity);
}

/* --- Chase camera (#511) --- */

MGE_C_API void mge_chase_config_default(mge_chase_config* config) {
    if (!config) return;
    const mge::ChaseCameraConfig d;
    std::memset(config, 0, sizeof(*config));
    config->struct_size = sizeof(*config);
    config->distance = d.distance;
    config->height = d.height;
    config->look_height = d.lookHeight;
    config->look_ahead = d.lookAhead;
    config->turn_smoothing = d.turnSmoothing;
    config->height_smoothing = d.heightSmoothing;
    config->follow_velocity = d.followVelocity;
    config->slope = d.slope;
    config->fov = d.fov;
    config->fast_fov = d.fastFov;
    config->fast_distance = d.fastDistance;
    config->fast_speed = d.fastSpeed;
    config->speed_smoothing = d.speedSmoothing;
}

MGE_C_API mge_chase_camera* mge_chase_camera_create(const mge_chase_config* config) {
    mge_chase_config c;
    mge_chase_config_default(&c);
    if (!readStruct(config, c, "mge_chase_config")) return nullptr;
    mge::ChaseCameraConfig d;
    d.distance = c.distance;
    d.height = c.height;
    d.lookHeight = c.look_height;
    d.lookAhead = c.look_ahead;
    d.turnSmoothing = c.turn_smoothing;
    d.heightSmoothing = c.height_smoothing;
    d.followVelocity = c.follow_velocity;
    d.slope = c.slope;
    d.fov = c.fov;
    d.fastFov = c.fast_fov;
    d.fastDistance = c.fast_distance;
    d.fastSpeed = c.fast_speed;
    d.speedSmoothing = c.speed_smoothing;
    return new mge_chase_camera{mge::ChaseCamera(d)};
}

MGE_C_API void mge_chase_camera_destroy(mge_chase_camera* camera) {
    delete camera;
}

MGE_C_API void mge_chase_camera_update(mge_chase_camera* camera, float dt, const float position[3],
                                       const float rotation[4], const float velocity[3]) {
    if (!camera || !position || !rotation) return;
    camera->camera.update(dt, vec3Of(position), quatOf(rotation),
                          velocity ? vec3Of(velocity) : glm::vec3(0.0f));
}

MGE_C_API void mge_chase_camera_snap(mge_chase_camera* camera, const float position[3],
                                     const float rotation[4]) {
    if (camera && position && rotation) camera->camera.snap(vec3Of(position), quatOf(rotation));
}

MGE_C_API void mge_chase_camera_set_look_back(mge_chase_camera* camera, bool look_back) {
    if (camera) camera->camera.setLookBack(look_back);
}

MGE_C_API void mge_chase_camera_position(const mge_chase_camera* camera, float out_position[3]) {
    if (camera && out_position) store(camera->camera.position(), out_position);
}

MGE_C_API void mge_chase_camera_view(const mge_chase_camera* camera, float out_view[16]) {
    if (!camera || !out_view) return;
    std::memcpy(out_view, glm::value_ptr(viewOf(camera->camera)), sizeof(float) * 16);
}

MGE_C_API float mge_chase_camera_fov(const mge_chase_camera* camera) {
    return camera ? camera->camera.fov() : 0.0f;
}

MGE_C_API void mge_chase_camera_apply(const mge_chase_camera* camera, mge_app* app, mge_entity entity) {
    if (!camera || !app) return;
    app->viewMatrix = viewOf(camera->camera);
    app->projMatrix =
        glm::perspectiveRH_ZO(glm::radians(camera->camera.fov()), aspectOf(*app), 0.1f, 1000.0f);
    app->customCamera = true;
    applyTo(camera->camera, *app, entity);
}

/* --- Camera2D --- */

MGE_C_API mge_camera2d* mge_camera2d_create(float viewport_width, float viewport_height) {
    auto* camera = new mge_camera2d();
    if (viewport_width > 0.0f && viewport_height > 0.0f)
        camera->camera.viewport = glm::vec2(viewport_width, viewport_height);
    return camera;
}

MGE_C_API void mge_camera2d_destroy(mge_camera2d* camera) {
    delete camera;
}

MGE_C_API void mge_camera2d_set_viewport(mge_camera2d* camera, float width, float height) {
    if (camera && width > 0.0f && height > 0.0f) camera->camera.viewport = glm::vec2(width, height);
}

MGE_C_API void mge_camera2d_set_position(mge_camera2d* camera, float x, float y) {
    if (camera) camera->camera.position = glm::vec2(x, y);
}

MGE_C_API void mge_camera2d_get_position(const mge_camera2d* camera, float* x, float* y) {
    if (!camera) return;
    if (x) *x = camera->camera.position.x;
    if (y) *y = camera->camera.position.y;
}

MGE_C_API void mge_camera2d_set_zoom(mge_camera2d* camera, float zoom) {
    if (camera && zoom > 0.0f) camera->camera.zoom = zoom;
}

MGE_C_API void mge_camera2d_set_follow(mge_camera2d* camera, float deadzone_half_width,
                                       float deadzone_half_height, float half_life) {
    if (!camera) return;
    camera->camera.deadzoneHalfSize =
        glm::max(glm::vec2(deadzone_half_width, deadzone_half_height), glm::vec2(0.0f));
    camera->camera.followHalfLife = std::max(half_life, 0.0f);
}

MGE_C_API void mge_camera2d_set_bounds(mge_camera2d* camera, bool enabled, float min_x, float min_y,
                                       float max_x, float max_y) {
    if (!camera) return;
    camera->camera.clampToBounds = enabled;
    camera->camera.bounds.min = glm::vec2(min_x, min_y);
    camera->camera.bounds.max = glm::vec2(max_x, max_y);
}

MGE_C_API void mge_camera2d_follow(mge_camera2d* camera, float target_x, float target_y, float dt) {
    if (camera) camera->camera.follow(glm::vec2(target_x, target_y), dt);
}

MGE_C_API void mge_camera2d_shake(mge_camera2d* camera, float intensity, float duration, uint32_t seed) {
    if (camera) camera->camera.shake(intensity, duration, seed);
}

MGE_C_API void mge_camera2d_update(mge_camera2d* camera, float dt) {
    if (camera) camera->camera.update(dt);
}

MGE_C_API void mge_camera2d_world_to_screen(const mge_camera2d* camera, float x, float y, float* out_x,
                                            float* out_y) {
    const glm::vec2 p = camera ? camera->camera.worldToScreen(glm::vec2(x, y)) : glm::vec2(x, y);
    if (out_x) *out_x = p.x;
    if (out_y) *out_y = p.y;
}

MGE_C_API void mge_camera2d_screen_to_world(const mge_camera2d* camera, float x, float y, float* out_x,
                                            float* out_y) {
    const glm::vec2 p = camera ? camera->camera.screenToWorld(glm::vec2(x, y)) : glm::vec2(x, y);
    if (out_x) *out_x = p.x;
    if (out_y) *out_y = p.y;
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)

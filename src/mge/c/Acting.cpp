// NOLINTBEGIN(readability-identifier-naming)
// Faces, gestures, mouths and overlays of characters (#541-#550)
#include <mge/c/mge_c_internal.h>
#include <mge/c/mge_c_structs.h>

#include <mge/core/anim/Attention.h>
#include <mge/core/anim/BodyGesture.h>
#include <mge/core/anim/Face.h>
#include <mge/core/anim/LipSync.h>
#include <mge/core/anim/SpringBones.h>
#include <mge/core/anim/Staging.h>
#include <mge/graphics/GpuModel.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <utility>

struct mge_viseme_track {
    std::shared_ptr<const mge::VisemeTrack> track;
};

namespace {
    using mge::c_impl::setLastError;
    using mge::c_impl::text;

    mge::Entity toEntity(mge_entity e) {
        if (e == MGE_NULL_ENTITY) return mge::kNullEntity;
        return mge::Entity{static_cast<std::uint32_t>(e & 0xFFFFFFFFu), static_cast<std::uint32_t>(e >> 32)};
    }

    bool isThere(mge_app* app, mge_entity entity) {
        return app && app->world && app->world->registry().valid(toEntity(entity));
    }

    // Null: the entity is gone, or has none
    template <typename T> T* find(mge_app* app, mge_entity entity) {
        return isThere(app, entity) ? app->world->registry().tryGet<T>(toEntity(entity)) : nullptr;
    }
    // Null, and an error: the entity is gone
    template <typename T> T* obtain(mge_app* app, mge_entity entity, const char* function) {
        if (!isThere(app, entity)) {
            setLastError(std::string(function) + ": invalid app or entity");
            return nullptr;
        }
        T* component = find<T>(app, entity);
        return component ? component : &app->world->registry().add<T>(toEntity(entity));
    }

    mge_result fail(mge_result code, const std::string& message) {
        setLastError(message);
        return code;
    }

    mge_result addGestures(mge_app* app, mge_entity entity, std::optional<mge::GestureLibrary> library,
                           const char* function, const std::string& error) {
        if (!library) return fail(MGE_ERROR_INVALID_ARGUMENT, std::string(function) + ": " + error);
        auto* gestures = obtain<mge::BodyGestures>(app, entity, function);
        if (!gestures) return MGE_ERROR_INVALID_HANDLE;
        if (const auto* clips = mge::clipsBelow(app->world->registry(), toEntity(entity)))
            library->useClips(*clips);
        for (auto& [name, gesture] : library->gestures) gestures->library.gestures[name] = std::move(gesture);
        return MGE_OK;
    }

    mge_result setFace(mge_app* app, mge_entity entity, std::optional<mge::FaceRig> rig, const char* function,
                       const std::string& error) {
        if (!rig) return fail(MGE_ERROR_INVALID_ARGUMENT, std::string(function) + ": " + error);
        auto* lips = obtain<mge::LipSync>(app, entity, function);
        if (!lips) return MGE_ERROR_INVALID_HANDLE;
        lips->shapes = rig->visemes;
        obtain<mge::Face>(app, entity, function)->rig = std::move(*rig);
        return MGE_OK;
    }

    mge_viseme_track* wrap(std::optional<mge::VisemeTrack> track, const std::string& error) {
        if (!track) {
            setLastError(error);
            return nullptr;
        }
        return new mge_viseme_track{std::make_shared<const mge::VisemeTrack>(std::move(*track))};
    }

    // NULL: the default
    bool readChain(const mge_spring_chain* in, mge::SpringChain& out, const char* function) {
        if (!in) return true;
        mge_spring_chain s;
        mge_spring_chain_default(&s);
        if (!mge::c_impl::readStruct(*in, s, "mge_spring_chain")) return false;
        for (const float value : {s.stiffness, s.damping, s.gravity, s.air, s.radius, s.max_degrees})
            if (!std::isfinite(value)) {
                fail(MGE_ERROR_INVALID_ARGUMENT, std::string(function) + ": a value isn't a number");
                return false;
            }
        out.stiffness = s.stiffness;
        out.damping = s.damping;
        out.gravity = s.gravity;
        out.air = s.air;
        out.radius = s.radius;
        out.maxDegrees = s.max_degrees;
        return true;
    }

    mge_attention_settings settingsOf(const mge::Attention& a) {
        return {sizeof(mge_attention_settings),
                {a.from.x, a.from.y, a.from.z},
                {a.reach.x, a.reach.y},
                {a.eyesLimit.x, a.eyesLimit.y},
                a.headSeconds,
                a.eyesSeconds,
                a.strength};
    }

    bool finite(float value) {
        return std::isfinite(value);
    }
} // namespace

namespace mge::c_impl {

    void updateActing(mge_app& app, float dt) {
        Registry& registry = app.world->registry();
        updateStaging(registry, dt);
        updateBodyGestures(registry, dt);
        updateAttention(registry, dt);
        updateFaces(registry, dt);
        updateLipSync(registry, dt);
    }

} // namespace mge::c_impl

extern "C" {

/* --- Overlay --- */

void mge_overlay_clear(mge_app* app, mge_entity entity) {
    if (auto* overlay = find<mge::AnimationOverlay>(app, entity)) overlay->clear(mge::OverlaySource::Game);
}

mge_result mge_overlay_play(mge_app* app, mge_entity entity, const char* clip, float time, bool loop,
                            float weight, const char* joint, mge_layer_blend blend) {
    const int how = mge::c_impl::enumValue(blend);
    if (!clip || !finite(time) || !finite(weight) || how < 0 || how > MGE_BLEND_ADDITIVE_FROM_REST)
        return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_overlay_play: invalid argument");
    if (!isThere(app, entity))
        return fail(MGE_ERROR_INVALID_HANDLE, "mge_overlay_play: invalid app or entity");
    const auto* clips = mge::clipsBelow(app->world->registry(), toEntity(entity));
    if (!clips || std::none_of(clips->begin(), clips->end(),
                               [&](const mge::AnimationClip& known) { return known.name == clip; }))
        return fail(MGE_ERROR_NOT_FOUND, std::string("mge_overlay_play: the model has no clip ") + clip);
    obtain<mge::AnimationOverlay>(app, entity, "mge_overlay_play")
        ->play({clip, time, loop, weight, text(joint), mge::OverlaySource::Game,
                static_cast<mge::LayerBlend>(how)});
    return MGE_OK;
}

mge_result mge_overlay_set_morph(mge_app* app, mge_entity entity, const char* target, float value,
                                 float weight) {
    if (!target || !finite(value) || !finite(weight))
        return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_overlay_set_morph: invalid argument");
    auto* overlay = obtain<mge::AnimationOverlay>(app, entity, "mge_overlay_set_morph");
    if (!overlay) return MGE_ERROR_INVALID_HANDLE;
    overlay->set(target, value, weight, mge::OverlaySource::Game);
    return MGE_OK;
}

mge_result mge_overlay_turn_joint(mge_app* app, mge_entity entity, const char* joint,
                                  const float degrees[3]) {
    if (!joint || !degrees || !finite(degrees[0]) || !finite(degrees[1]) || !finite(degrees[2]))
        return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_overlay_turn_joint: invalid argument");
    auto* overlay = obtain<mge::AnimationOverlay>(app, entity, "mge_overlay_turn_joint");
    if (!overlay) return MGE_ERROR_INVALID_HANDLE;
    overlay->turn(joint, mge::turnFromDegrees({degrees[0], degrees[1], degrees[2]}), 1.0f,
                  mge::OverlaySource::Game, true);
    return MGE_OK;
}

/* --- Gestures --- */

mge_result mge_gestures_load(mge_app* app, mge_entity entity, const char* path) {
    if (!path) return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_gestures_load: invalid argument");
    auto library = mge::GestureLibrary::load(path);
    if (!library) return fail(MGE_ERROR_NOT_FOUND, std::string("mge_gestures_load: can't read ") + path);
    return addGestures(app, entity, std::move(library), "mge_gestures_load", {});
}

mge_result mge_gestures_parse(mge_app* app, mge_entity entity, const char* json) {
    if (!json) return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_gestures_parse: invalid argument");
    std::string error;
    auto library = mge::GestureLibrary::parse(json, &error);
    return addGestures(app, entity, std::move(library), "mge_gestures_parse", error);
}

mge_result mge_gestures_basic(mge_app* app, mge_entity entity, const char* head, const char* shoulder_left,
                              const char* shoulder_right) {
    return addGestures(app, entity,
                       mge::GestureLibrary::basic(text(head), text(shoulder_left), text(shoulder_right)),
                       "mge_gestures_basic", {});
}

mge_result mge_gesture_play(mge_app* app, mge_entity entity, const char* name, float weight, float from) {
    if (!name || !finite(weight) || !finite(from))
        return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_gesture_play: invalid argument");
    if (!isThere(app, entity))
        return fail(MGE_ERROR_INVALID_HANDLE, "mge_gesture_play: invalid app or entity");
    auto* gestures = find<mge::BodyGestures>(app, entity);
    const mge::BodyGesture* gesture = gestures ? gestures->library.find(name) : nullptr;
    if (!gesture || !gestures->play(name, weight, from))
        return fail(MGE_ERROR_NOT_FOUND, std::string("mge_gesture_play: unknown gesture ") + name);
    return MGE_OK;
}

void mge_gesture_stop(mge_app* app, mge_entity entity, const char* name) {
    if (auto* gestures = find<mge::BodyGestures>(app, entity)) gestures->stop(text(name));
}

bool mge_gesture_playing(mge_app* app, mge_entity entity, const char* name) {
    const auto* gestures = find<mge::BodyGestures>(app, entity);
    return gestures && gestures->playing(text(name));
}

/* --- Faces --- */

mge_result mge_face_load(mge_app* app, mge_entity entity, const char* path) {
    if (!path) return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_face_load: invalid argument");
    auto rig = mge::FaceRig::load(path);
    if (!rig) return fail(MGE_ERROR_NOT_FOUND, std::string("mge_face_load: can't read ") + path);
    return setFace(app, entity, std::move(rig), "mge_face_load", {});
}

mge_result mge_face_parse(mge_app* app, mge_entity entity, const char* json) {
    if (!json) return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_face_parse: invalid argument");
    std::string error;
    auto rig = mge::FaceRig::parse(json, &error);
    return setFace(app, entity, std::move(rig), "mge_face_parse", error);
}

mge_result mge_face_from_model(mge_app* app, mge_entity entity) {
    if (!isThere(app, entity))
        return fail(MGE_ERROR_INVALID_HANDLE, "mge_face_from_model: invalid app or entity");
    mge::FaceRig rig =
        mge::FaceRig::forTargets(mge::morphTargetsBelow(app->world->registry(), toEntity(entity)));
    if (rig.emotions.empty() && rig.visemes.empty())
        return fail(MGE_ERROR_NOT_FOUND,
                    "mge_face_from_model: the model doesn't have the morph targets of ARKit or Oculus");
    return setFace(app, entity, std::move(rig), "mge_face_from_model", {});
}

mge_result mge_face_feel(mge_app* app, mge_entity entity, const char* emotion, float intensity,
                         float seconds) {
    if (!finite(intensity) || !finite(seconds))
        return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_face_feel: invalid argument");
    auto* face = obtain<mge::Face>(app, entity, "mge_face_feel");
    if (!face) return MGE_ERROR_INVALID_HANDLE;
    if (!face->feel(text(emotion), intensity, seconds))
        return fail(MGE_ERROR_NOT_FOUND, "mge_face_feel: unknown emotion " + text(emotion));
    return MGE_OK;
}

float mge_face_emotion(mge_app* app, mge_entity entity, const char* emotion) {
    if (const auto* face = find<mge::Face>(app, entity))
        for (const mge::EmotionWeight& item : face->mix())
            if (item.emotion == text(emotion)) return item.weight;
    return 0.0f;
}

void mge_face_blink(mge_app* app, mge_entity entity) {
    if (auto* face = find<mge::Face>(app, entity)) face->blink();
}

float mge_face_lids(mge_app* app, mge_entity entity) {
    const auto* face = find<mge::Face>(app, entity);
    return face ? face->lids() : 0.0f;
}

void mge_face_look(mge_app* app, mge_entity entity, float left, float up) {
    if (auto* face = find<mge::Face>(app, entity); face && finite(left) && finite(up))
        face->gaze = {left, up};
}

void mge_face_set_idle(mge_app* app, mge_entity entity, float blink_every, float glance_every,
                       float glance_degrees, uint32_t seed) {
    auto* face = find<mge::Face>(app, entity);
    if (!face || !finite(blink_every) || !finite(glance_every) || !finite(glance_degrees)) return;
    face->blinkEvery = blink_every;
    face->glanceEvery = glance_every;
    face->glanceDegrees = glance_degrees;
    face->seed = seed;
}

/* --- Attention --- */

mge_result mge_attention_setup(mge_app* app, mge_entity entity, const char* head) {
    if (!isThere(app, entity))
        return fail(MGE_ERROR_INVALID_HANDLE, "mge_attention_setup: invalid app or entity");
    const mge::Skeleton* skeleton = mge::skeletonBelow(app->world->registry(), toEntity(entity));
    if (head && (!skeleton || skeleton->find(head) < 0))
        return fail(MGE_ERROR_NOT_FOUND, std::string("mge_attention_setup: the model has no joint ") + head);
    mge::Attention attention;
    if (skeleton) attention = mge::Attention::forSkeleton(*skeleton, text(head));
    *obtain<mge::Attention>(app, entity, "mge_attention_setup") = std::move(attention);
    return MGE_OK;
}

mge_result mge_attention_look(mge_app* app, mge_entity entity, const char* name, mge_entity target,
                              const float point[3], float priority, float weight) {
    if (!name || !*name || (!point && target == MGE_NULL_ENTITY) || target == entity || !finite(priority) ||
        !finite(weight) || (point && (!finite(point[0]) || !finite(point[1]) || !finite(point[2]))))
        return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_attention_look: invalid argument");
    if (!isThere(app, entity) || (target != MGE_NULL_ENTITY && !isThere(app, target)))
        return fail(MGE_ERROR_INVALID_HANDLE, "mge_attention_look: invalid app or entity");
    mge::AttentionTarget wanted{name, toEntity(target), {}, priority, weight};
    if (point) wanted.point = glm::vec3(point[0], point[1], point[2]);
    obtain<mge::Attention>(app, entity, "mge_attention_look")->look(std::move(wanted));
    return MGE_OK;
}

void mge_attention_forget(mge_app* app, mge_entity entity, const char* name) {
    if (auto* attention = find<mge::Attention>(app, entity)) attention->forget(text(name));
}

const char* mge_attention_target(mge_app* app, mge_entity entity) {
    const auto* attention = find<mge::Attention>(app, entity);
    const mge::AttentionTarget* target = attention ? attention->target() : nullptr;
    return target ? target->name.c_str() : nullptr;
}

float mge_attention_gaze(mge_app* app, mge_entity entity, float head[2], float eyes[2]) {
    const auto* attention = find<mge::Attention>(app, entity);
    const mge::Gaze none;
    const mge::Gaze& headNow = attention ? attention->headGaze() : none;
    const mge::Gaze& eyesNow = attention ? attention->eyesGaze() : none;
    for (int i = 0; i < 2; ++i) {
        if (head) head[i] = headNow.degrees[i];
        if (eyes) eyes[i] = eyesNow.degrees[i];
    }
    return headNow.weight;
}

mge_result mge_attention_set_joint(mge_app* app, mge_entity entity, const char* joint, float share,
                                   float sides, float up) {
    if (!joint || !finite(share) || !finite(sides) || !finite(up) || share < 0 || sides < 0 || up < 0)
        return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_attention_set_joint: invalid argument");
    auto* attention = find<mge::Attention>(app, entity);
    if (!attention)
        return fail(MGE_ERROR_INVALID_HANDLE, "mge_attention_set_joint: the entity has no attention");
    for (mge::Attention::Part& part : attention->parts)
        if (part.joint == joint) {
            part.share = share;
            part.limit = {sides, up};
            return MGE_OK;
        }
    return fail(MGE_ERROR_NOT_FOUND, std::string("mge_attention_set_joint: it doesn't turn ") + joint);
}

mge_result mge_attention_get_settings(mge_app* app, mge_entity entity, mge_attention_settings* settings) {
    if (!settings) return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_attention_get_settings: invalid argument");
    const auto* attention = find<mge::Attention>(app, entity);
    if (!attention)
        return fail(MGE_ERROR_INVALID_HANDLE, "mge_attention_get_settings: the entity has no attention");
    mge_attention_settings now = settingsOf(*attention);
    return mge::c_impl::writeStruct(now, settings, "mge_attention_settings");
}

mge_result mge_attention_set_settings(mge_app* app, mge_entity entity,
                                      const mge_attention_settings* settings) {
    if (!settings) return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_attention_set_settings: invalid argument");
    auto* attention = find<mge::Attention>(app, entity);
    if (!attention)
        return fail(MGE_ERROR_INVALID_HANDLE, "mge_attention_set_settings: the entity has no attention");
    mge_attention_settings s = settingsOf(*attention);
    if (!mge::c_impl::readStruct(*settings, s, "mge_attention_settings")) return MGE_ERROR_INVALID_ARGUMENT;
    for (const float value : {s.eyes[0], s.eyes[1], s.eyes[2], s.reach[0], s.reach[1], s.eyes_limit[0],
                              s.eyes_limit[1], s.head_seconds, s.eyes_seconds, s.strength})
        if (!finite(value))
            return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_attention_set_settings: a value isn't a number");
    if (s.reach[0] < 0 || s.reach[1] < 0 || s.eyes_limit[0] < 0 || s.eyes_limit[1] < 0)
        return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_attention_set_settings: a limit is negative");
    attention->from = {s.eyes[0], s.eyes[1], s.eyes[2]};
    attention->reach = {s.reach[0], s.reach[1]};
    attention->eyesLimit = {s.eyes_limit[0], s.eyes_limit[1]};
    attention->headSeconds = s.head_seconds;
    attention->eyesSeconds = s.eyes_seconds;
    attention->strength = s.strength;
    return MGE_OK;
}

/* --- Springs --- */

void mge_spring_chain_default(mge_spring_chain* chain) {
    if (!chain) return;
    const mge::SpringChain d;
    *chain = {sizeof(mge_spring_chain), d.stiffness, d.damping, d.gravity, d.air, d.radius, d.maxDegrees};
}

mge_result mge_springs_add_chain(mge_app* app, mge_entity entity, const char* joint,
                                 const mge_spring_chain* chain) {
    mge::SpringChain wanted;
    if (!joint) return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_springs_add_chain: invalid argument");
    if (!readChain(chain, wanted, "mge_springs_add_chain")) return MGE_ERROR_INVALID_ARGUMENT;
    if (!isThere(app, entity))
        return fail(MGE_ERROR_INVALID_HANDLE, "mge_springs_add_chain: invalid app or entity");
    const mge::Skeleton* skeleton = mge::skeletonBelow(app->world->registry(), toEntity(entity));
    if (!skeleton || skeleton->find(joint) < 0)
        return fail(MGE_ERROR_NOT_FOUND,
                    std::string("mge_springs_add_chain: the model has no joint ") + joint);
    wanted.joint = joint;
    obtain<mge::SpringBones>(app, entity, "mge_springs_add_chain")->setChain(std::move(wanted));
    return MGE_OK;
}

int32_t mge_springs_add_chains(mge_app* app, mge_entity entity, const char* name,
                               const mge_spring_chain* chain) {
    mge::SpringChain like;
    if (!name || !*name) {
        fail(MGE_ERROR_INVALID_ARGUMENT, "mge_springs_add_chains: invalid argument");
        return 0;
    }
    if (!readChain(chain, like, "mge_springs_add_chains")) return 0;
    if (!isThere(app, entity)) {
        fail(MGE_ERROR_INVALID_HANDLE, "mge_springs_add_chains: invalid app or entity");
        return 0;
    }
    const mge::Skeleton* skeleton = mge::skeletonBelow(app->world->registry(), toEntity(entity));
    if (!skeleton) return 0;
    return obtain<mge::SpringBones>(app, entity, "mge_springs_add_chains")->addChains(*skeleton, name, like);
}

mge_result mge_springs_add_collider(mge_app* app, mge_entity entity, const char* joint, const float a[3],
                                    const float b[3], float radius) {
    if (!a) return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_springs_add_collider: invalid argument");
    if (!b) b = a;
    if (!finite(radius) || radius < 0.0f || !finite(a[0] + a[1] + a[2]) || !finite(b[0] + b[1] + b[2]))
        return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_springs_add_collider: invalid argument");
    if (!isThere(app, entity))
        return fail(MGE_ERROR_INVALID_HANDLE, "mge_springs_add_collider: invalid app or entity");
    if (joint) {
        const mge::Skeleton* skeleton = mge::skeletonBelow(app->world->registry(), toEntity(entity));
        if (!skeleton || skeleton->find(joint) < 0)
            return fail(MGE_ERROR_NOT_FOUND,
                        std::string("mge_springs_add_collider: the model has no joint ") + joint);
    }
    obtain<mge::SpringBones>(app, entity, "mge_springs_add_collider")
        ->colliders.push_back({text(joint), {a[0], a[1], a[2]}, {b[0], b[1], b[2]}, radius});
    return MGE_OK;
}

mge_result mge_springs_add_bone_collider(mge_app* app, mge_entity entity, const char* from, const char* to,
                                         float radius) {
    if (!from || !to || !finite(radius) || radius < 0.0f)
        return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_springs_add_bone_collider: invalid argument");
    if (!isThere(app, entity))
        return fail(MGE_ERROR_INVALID_HANDLE, "mge_springs_add_bone_collider: invalid app or entity");
    const mge::Skeleton* skeleton = mge::skeletonBelow(app->world->registry(), toEntity(entity));
    for (const char* joint : {from, to})
        if (!skeleton || skeleton->find(joint) < 0)
            return fail(MGE_ERROR_NOT_FOUND,
                        std::string("mge_springs_add_bone_collider: the model has no joint ") + joint);
    obtain<mge::SpringBones>(app, entity, "mge_springs_add_bone_collider")
        ->colliders.push_back(mge::SpringCollider::between(*skeleton, from, to, radius));
    return MGE_OK;
}

mge_result mge_springs_set(mge_app* app, mge_entity entity, const float wind[3], float strength) {
    if (!finite(strength) || (wind && !finite(wind[0] + wind[1] + wind[2])))
        return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_springs_set: invalid argument");
    auto* springs = find<mge::SpringBones>(app, entity);
    if (!springs) return fail(MGE_ERROR_INVALID_HANDLE, "mge_springs_set: the entity has no springs");
    springs->wind = wind ? glm::vec3(wind[0], wind[1], wind[2]) : glm::vec3(0.0f);
    springs->strength = std::clamp(strength, 0.0f, 1.0f);
    return MGE_OK;
}

void mge_springs_reset(mge_app* app, mge_entity entity) {
    if (auto* springs = find<mge::SpringBones>(app, entity)) springs->reset();
}

void mge_springs_clear(mge_app* app, mge_entity entity) {
    if (find<mge::SpringBones>(app, entity))
        app->world->registry().remove<mge::SpringBones>(toEntity(entity));
}

bool mge_model_joint(mge_app* app, mge_entity entity, const char* joint, mge_transform* place) {
    if (!joint || !place || !isThere(app, entity)) return false;
    const auto found = mge::jointPlace(app->world->registry(), toEntity(entity), joint);
    if (!found) return false;
    const glm::vec3& p = found->position;
    const glm::quat& r = found->rotation;
    const glm::vec3& s = found->scale;
    *place = {{p.x, p.y, p.z}, {r.x, r.y, r.z, r.w}, {s.x, s.y, s.z}};
    return true;
}

/* --- Mouths --- */

mge_viseme_track* mge_viseme_track_load(const char* path) {
    if (!path) return wrap(std::nullopt, "mge_viseme_track_load: invalid argument");
    return wrap(mge::VisemeTrack::load(path), std::string("mge_viseme_track_load: can't read ") + path);
}

mge_viseme_track* mge_viseme_track_parse(const char* content) {
    if (!content) return wrap(std::nullopt, "mge_viseme_track_parse: invalid argument");
    std::string error;
    auto track = mge::VisemeTrack::parse(content, &error);
    return wrap(std::move(track), "mge_viseme_track_parse: " + error);
}

mge_viseme_track* mge_viseme_track_from_text(const char* content, float seconds, const char* language) {
    if (!content || !finite(seconds))
        return wrap(std::nullopt, "mge_viseme_track_from_text: invalid argument");
    return wrap(mge::visemesFromText(content, seconds, language ? language : "en"), {});
}

void mge_viseme_track_destroy(mge_viseme_track* track) {
    delete track;
}

float mge_viseme_track_duration(const mge_viseme_track* track) {
    return track ? track->track->duration : 0.0f;
}

int mge_viseme_track_key_count(const mge_viseme_track* track) {
    return track ? static_cast<int>(track->track->keys.size()) : 0;
}

const char* mge_viseme_track_key(const mge_viseme_track* track, int index, float* time, float* weight) {
    if (!track || index < 0 || static_cast<std::size_t>(index) >= track->track->keys.size()) return nullptr;
    const mge::VisemeKey& key = track->track->keys[static_cast<std::size_t>(index)];
    if (time) *time = key.time;
    if (weight) *weight = key.weight;
    return mge::visemeName(key.viseme);
}

mge_result mge_lip_sync_speak(mge_app* app, mge_entity entity, const mge_viseme_track* track, float offset) {
    if (!track || !finite(offset))
        return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_lip_sync_speak: invalid argument");
    auto* lips = obtain<mge::LipSync>(app, entity, "mge_lip_sync_speak");
    if (!lips) return MGE_ERROR_INVALID_HANDLE;
    if (lips->shapes.empty())
        lips->shapes =
            mge::VisemeSet::forTargets(mge::morphTargetsBelow(app->world->registry(), toEntity(entity)));
    lips->speak(track->track, offset);
    return MGE_OK;
}

void mge_lip_sync_follow(mge_app* app, mge_entity entity, float seconds) {
    if (auto* lips = find<mge::LipSync>(app, entity); lips && finite(seconds)) lips->follow(seconds);
}

void mge_lip_sync_set_level(mge_app* app, mge_entity entity, float level) {
    if (!isThere(app, entity) || !finite(level)) return;
    obtain<mge::LipSync>(app, entity, "mge_lip_sync_set_level")->setLevel(level);
}

void mge_lip_sync_stop(mge_app* app, mge_entity entity) {
    if (auto* lips = find<mge::LipSync>(app, entity)) lips->stop();
}

bool mge_lip_sync_speaking(mge_app* app, mge_entity entity) {
    const auto* lips = find<mge::LipSync>(app, entity);
    return lips && lips->speaking();
}

float mge_lip_sync_viseme(mge_app* app, mge_entity entity, const char* viseme) {
    const auto* lips = find<mge::LipSync>(app, entity);
    const std::optional<mge::Viseme> which = viseme ? mge::findViseme(viseme) : std::nullopt;
    return lips && which ? lips->weights()[*which] : 0.0f;
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)

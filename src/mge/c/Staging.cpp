// NOLINTBEGIN(readability-identifier-naming)
// Characters that go to their marks (#546)
#include <mge/c/mge_c_internal.h>

#include <mge/core/anim/Staging.h>
#include <mge/graphics/GpuModel.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <utility>

struct mge_stage {
    mge::StageSet set;
};

namespace {
    using mge::c_impl::setLastError;

    std::string text(const char* s) {
        return s ? s : "";
    }

    mge::Entity toEntity(mge_entity e) {
        if (e == MGE_NULL_ENTITY) return mge::kNullEntity;
        return mge::Entity{static_cast<std::uint32_t>(e & 0xFFFFFFFFu), static_cast<std::uint32_t>(e >> 32)};
    }

    bool isThere(mge_app* app, mge_entity entity) {
        return app && app->world && app->world->registry().valid(toEntity(entity));
    }

    // Null: the entity is gone, or has none
    mge::Staging* find(mge_app* app, mge_entity entity) {
        return isThere(app, entity) ? app->world->registry().tryGet<mge::Staging>(toEntity(entity)) : nullptr;
    }

    mge_result fail(mge_result code, const std::string& message) {
        setLastError(message);
        return code;
    }

    bool finite(const float* values, int count) {
        return std::all_of(values, values + count, [](float value) { return std::isfinite(value); });
    }

    struct Actor {
        mge::Staging* staging = nullptr;
        const mge::Transform* at = nullptr;
    };
    Actor actorOf(mge_app* app, mge_entity entity, const char* function) {
        Actor actor{find(app, entity)};
        if (actor.staging) actor.at = app->world->registry().tryGet<mge::Transform>(toEntity(entity));
        if (!actor.at) {
            actor.staging = nullptr;
            setLastError(std::string(function) + ": the entity has no staging: call mge_staging_setup");
        }
        return actor;
    }

    // Null is fine: none
    bool hasClip(mge_app* app, mge_entity entity, const char* name) {
        if (!name || !*name) return true;
        const auto* clips = mge::clipsBelow(app->world->registry(), toEntity(entity));
        return clips && std::any_of(clips->begin(), clips->end(),
                                    [&](const mge::AnimationClip& clip) { return clip.name == name; });
    }

    // What it knows, and something else
    template <typename Change>
    void learn(mge_app* app, mge_entity entity, mge::Staging& staging, Change change) {
        auto moves = staging.moves ? std::make_shared<mge::StageMoves>(*staging.moves)
                                   : std::make_shared<mge::StageMoves>();
        change(*moves);
        mge::Registry& registry = app->world->registry();
        const auto* clips = mge::clipsBelow(registry, toEntity(entity));
        const mge::Skeleton* skeleton = mge::skeletonBelow(registry, toEntity(entity));
        const mge::Transform* place = registry.tryGet<mge::Transform>(toEntity(entity));
        if (clips && skeleton) moves->useClips(*clips, *skeleton, place ? place->scale.z : 1.0f);
        staging.moves = std::move(moves);
    }

    template <typename Walk>
    mge_result go(const Actor& actor, const char* gait, float seconds, float shortOf, const char* function,
                  Walk walk) {
        mge::Staging::Walk how;
        if (gait && *gait) how.gait = gait;
        how.seconds = seconds;
        how.shortOf = shortOf;
        const auto& known = actor.staging->moves->gaits;
        if (known.find(how.gait) == known.end())
            return fail(MGE_ERROR_NOT_FOUND,
                        std::string(function) + ": unknown gait " + std::string(how.gait));
        if (!walk(how)) return fail(MGE_ERROR, std::string(function) + ": there is no way to it");
        return MGE_OK;
    }
} // namespace

/* --- The stage --- */

mge_stage* mge_stage_create(void) {
    return new mge_stage;
}

void mge_stage_destroy(mge_stage* stage) {
    delete stage;
}

mge_result mge_stage_set_mark(mge_stage* stage, const char* name, const float position[3], float yaw,
                              const char* pose) {
    if (!stage) return fail(MGE_ERROR_INVALID_HANDLE, "mge_stage_set_mark: invalid stage");
    if (!name || !*name || !position || !finite(position, 3) || !std::isfinite(yaw))
        return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_stage_set_mark: invalid argument");
    stage->set.marks[name] = {{position[0], position[1], position[2]}, mge::facing(yaw), text(pose)};
    return MGE_OK;
}

mge_result mge_stage_set_floor(mge_stage* stage, const mge_navmesh* floor) {
    if (!stage) return fail(MGE_ERROR_INVALID_HANDLE, "mge_stage_set_floor: invalid stage");
    stage->set.floor = floor ? std::make_shared<const mge::NavMesh>(mge::c_impl::navMeshOf(*floor)) : nullptr;
    return MGE_OK;
}

/* --- What a character knows --- */

mge_result mge_staging_setup(mge_app* app, mge_entity entity, const char* idle, const char* root) {
    if (!isThere(app, entity))
        return fail(MGE_ERROR_INVALID_HANDLE, "mge_staging_setup: invalid app or entity");
    mge::Registry& registry = app->world->registry();
    const mge::Skeleton* skeleton = mge::skeletonBelow(registry, toEntity(entity));
    if (root && *root && (!skeleton || skeleton->find(root) < 0))
        return fail(MGE_ERROR_NOT_FOUND, std::string("mge_staging_setup: the model has no joint ") + root);
    if (!hasClip(app, entity, idle))
        return fail(MGE_ERROR_NOT_FOUND, std::string("mge_staging_setup: the model has no clip ") + idle);
    mge::Staging* staging = find(app, entity);
    if (!staging) staging = &registry.add<mge::Staging>(toEntity(entity));
    *staging = {};
    learn(app, entity, *staging, [&](mge::StageMoves& moves) {
        moves.idle = text(idle);
        moves.root = text(root);
    });
    return MGE_OK;
}

mge_result mge_staging_set_gait(mge_app* app, mge_entity entity, const char* name, const char* clip,
                                float speed) {
    if (!name || !*name || !std::isfinite(speed) || speed < 0.0f)
        return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_staging_set_gait: invalid argument");
    const Actor actor = actorOf(app, entity, "mge_staging_set_gait");
    if (!actor.staging) return MGE_ERROR_INVALID_HANDLE;
    if (!hasClip(app, entity, clip))
        return fail(MGE_ERROR_NOT_FOUND, std::string("mge_staging_set_gait: the model has no clip ") + clip);
    learn(app, entity, *actor.staging, [&](mge::StageMoves& moves) {
        mge::StageGait gait;
        gait.clip = text(clip);
        gait.speed = speed;
        moves.gaits[name] = std::move(gait);
    });
    return MGE_OK;
}

mge_result mge_staging_set_pose(mge_app* app, mge_entity entity, const char* name, const char* enter,
                                const char* loop, const char* exit, float approach) {
    if (!name || !*name || !std::isfinite(approach))
        return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_staging_set_pose: invalid argument");
    const Actor actor = actorOf(app, entity, "mge_staging_set_pose");
    if (!actor.staging) return MGE_ERROR_INVALID_HANDLE;
    for (const char* clip : {enter, loop, exit})
        if (!hasClip(app, entity, clip))
            return fail(MGE_ERROR_NOT_FOUND,
                        std::string("mge_staging_set_pose: the model has no clip ") + clip);
    learn(app, entity, *actor.staging, [&](mge::StageMoves& moves) {
        mge::StagePose pose;
        pose.enter = text(enter);
        pose.loop = text(loop);
        pose.exit = text(exit);
        pose.approach = approach;
        moves.poses[name] = std::move(pose);
    });
    return MGE_OK;
}

/* --- What it does --- */

mge_result mge_staging_walk(mge_app* app, mge_entity entity, const mge_stage* stage, const char* mark,
                            const char* gait, float seconds) {
    const Actor actor = actorOf(app, entity, "mge_staging_walk");
    if (!actor.staging) return MGE_ERROR_INVALID_HANDLE;
    if (!stage || !mark || !std::isfinite(seconds) || seconds < 0.0f)
        return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_staging_walk: invalid argument");
    if (!stage->set.find(mark))
        return fail(MGE_ERROR_NOT_FOUND, std::string("mge_staging_walk: unknown mark ") + mark);
    return go(actor, gait, seconds, 0.0f, "mge_staging_walk", [&](const mge::Staging::Walk& how) {
        return actor.staging->walk(stage->set, *actor.at, mark, how);
    });
}

mge_result mge_staging_walk_to(mge_app* app, mge_entity entity, const mge_stage* stage, const float point[3],
                               const float* yaw, float short_of, const char* gait, float seconds) {
    static const mge::StageSet kEverywhere;
    const Actor actor = actorOf(app, entity, "mge_staging_walk_to");
    if (!actor.staging) return MGE_ERROR_INVALID_HANDLE;
    if (!point || !finite(point, 3) || (yaw && !std::isfinite(*yaw)) || !std::isfinite(short_of) ||
        short_of < 0.0f || !std::isfinite(seconds) || seconds < 0.0f)
        return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_staging_walk_to: invalid argument");
    return go(actor, gait, seconds, short_of, "mge_staging_walk_to", [&](const mge::Staging::Walk& how) {
        return actor.staging->walk(stage ? stage->set : kEverywhere, *actor.at,
                                   glm::vec3(point[0], point[1], point[2]),
                                   yaw ? std::optional<float>(*yaw) : std::nullopt, how);
    });
}

mge_result mge_staging_turn(mge_app* app, mge_entity entity, const float point[3], float seconds) {
    const Actor actor = actorOf(app, entity, "mge_staging_turn");
    if (!actor.staging) return MGE_ERROR_INVALID_HANDLE;
    if (!point || !finite(point, 3) || !std::isfinite(seconds) || seconds < 0.0f)
        return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_staging_turn: invalid argument");
    actor.staging->turn(*actor.at, glm::vec3(point[0], point[1], point[2]), seconds);
    return MGE_OK;
}

mge_result mge_staging_stand(mge_app* app, mge_entity entity) {
    const Actor actor = actorOf(app, entity, "mge_staging_stand");
    if (!actor.staging) return MGE_ERROR_INVALID_HANDLE;
    actor.staging->stand(*actor.at);
    return MGE_OK;
}

mge_result mge_staging_place(mge_app* app, mge_entity entity, const mge_stage* stage, const char* mark) {
    const Actor actor = actorOf(app, entity, "mge_staging_place");
    if (!actor.staging) return MGE_ERROR_INVALID_HANDLE;
    if (!stage || !mark) return fail(MGE_ERROR_INVALID_ARGUMENT, "mge_staging_place: invalid argument");
    const mge::StageMark* to = stage->set.find(mark);
    if (!to) return fail(MGE_ERROR_NOT_FOUND, std::string("mge_staging_place: unknown mark ") + mark);
    actor.staging->place(*to);
    return MGE_OK;
}

void mge_staging_finish(mge_app* app, mge_entity entity) {
    if (mge::Staging* staging = find(app, entity)) staging->finish();
}

void mge_staging_stop(mge_app* app, mge_entity entity) {
    if (mge::Staging* staging = find(app, entity)) staging->stop();
}

float mge_staging_seconds_left(mge_app* app, mge_entity entity) {
    const mge::Staging* staging = find(app, entity);
    return staging ? staging->secondsLeft() : 0.0f;
}

const char* mge_staging_pose(mge_app* app, mge_entity entity) {
    const mge::Staging* staging = find(app, entity);
    return staging && !staging->pose().empty() ? staging->pose().c_str() : nullptr;
}
// NOLINTEND(readability-identifier-naming)

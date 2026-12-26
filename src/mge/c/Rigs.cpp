// NOLINTBEGIN(readability-identifier-naming)
// C API: 2D characters on skeletons (#534)
#include <mge/c/mge_c_internal.h>
#include <mge/c/mge_c_structs.h>

#include <mge/core/2d/DragonBones.h>

#ifdef MGE_HAS_GRAPHICS
#include <mge/graphics/Renderer2D.h>
#include <mge/graphics/RigDraw.h>
#endif

#include <cstring>
#include <memory>

#include <glm/gtc/type_ptr.hpp>

struct mge_rig {
    std::shared_ptr<const mge::Rig2D> rig;
};

struct mge_rig_player {
    mge::RigPlayer2D player;
};

namespace {
    using mge::c_impl::readStruct;
    using mge::c_impl::setLastError;

    mge_rig* wrap(std::optional<mge::Rig2D> rig, const std::string& error) {
        if (!rig) {
            setLastError(error);
            return nullptr;
        }
        return new mge_rig{std::make_shared<const mge::Rig2D>(std::move(*rig))};
    }

    template <typename T>
    const T* itemAt(const mge_rig* rig, const std::vector<T> mge::Rig2D::* list, int index) {
        if (!rig || index < 0) return nullptr;
        const std::vector<T>& items = (*rig->rig).*list;
        return static_cast<std::size_t>(index) < items.size() ? &items[static_cast<std::size_t>(index)]
                                                              : nullptr;
    }

    mge_result notFound(const char* what, const char* name) {
        setLastError(std::string("the rig has no ") + what + " '" + name + "'");
        return MGE_ERROR_NOT_FOUND;
    }

    glm::mat3x2 matrixOf(const mge_rig_place& place) {
        return mge::affine2D(glm::make_vec2(place.position), place.rotation, glm::make_vec2(place.scale));
    }
} // namespace

extern "C" {

mge_rig* mge_rig_load(const char* path, const char* armature) {
    if (!path) {
        setLastError("mge_rig_load: invalid argument");
        return nullptr;
    }
    return wrap(mge::loadRig2D(path, mge::c_impl::text(armature)),
                std::string("mge_rig_load: can't read ") + path);
}

mge_rig* mge_rig_parse(const char* skeleton, const char* atlas, const char* armature) {
    if (!skeleton) {
        setLastError("mge_rig_parse: invalid argument");
        return nullptr;
    }
    std::string error;
    std::optional<mge::Rig2D> rig =
        mge::parseDragonBones(skeleton, mge::c_impl::text(atlas), mge::c_impl::text(armature), &error);
    return wrap(std::move(rig), "mge_rig_parse: " + error);
}

void mge_rig_destroy(mge_rig* rig) {
    delete rig;
}

const char* mge_rig_texture(const mge_rig* rig) {
    return rig ? rig->rig->texture.c_str() : "";
}

int mge_rig_clip_count(const mge_rig* rig) {
    return rig ? static_cast<int>(rig->rig->clips.size()) : 0;
}

const char* mge_rig_clip_name(const mge_rig* rig, int clip) {
    const mge::AnimationClip* found = itemAt(rig, &mge::Rig2D::clips, clip);
    return found ? found->name.c_str() : nullptr;
}

float mge_rig_clip_duration(const mge_rig* rig, int clip) {
    const mge::AnimationClip* found = itemAt(rig, &mge::Rig2D::clips, clip);
    return found ? found->duration : 0.0f;
}

int mge_rig_skin_count(const mge_rig* rig) {
    return rig ? static_cast<int>(rig->rig->skins.size()) : 0;
}

const char* mge_rig_skin_name(const mge_rig* rig, int skin) {
    const mge::RigSkin2D* found = itemAt(rig, &mge::Rig2D::skins, skin);
    return found ? found->name.c_str() : nullptr;
}

void mge_rig_play_params_default(mge_rig_play_params* params) {
    if (!params) return;
    std::memset(params, 0, sizeof(*params));
    params->struct_size = sizeof(*params);
    params->fade = -1.0f;
    params->speed = 1.0f;
    params->loop = -1;
}

void mge_rig_goal_default(mge_rig_goal* goal) {
    if (!goal) return;
    const mge::RigGoal2D d;
    std::memset(goal, 0, sizeof(*goal));
    goal->struct_size = sizeof(*goal);
    goal->bend_positive = d.bendPositive;
    goal->weight = d.weight;
    goal->max_turn = d.maxTurn;
}

void mge_rig_place_default(mge_rig_place* place) {
    if (!place) return;
    std::memset(place, 0, sizeof(*place));
    place->struct_size = sizeof(*place);
    place->scale[0] = place->scale[1] = 1.0f;
    for (float& channel : place->tint) channel = 1.0f;
}

mge_rig_player* mge_rig_player_create(const mge_rig* rig) {
    if (!rig) {
        setLastError("mge_rig_player_create: invalid argument");
        return nullptr;
    }
    return new mge_rig_player{mge::RigPlayer2D(rig->rig)};
}

void mge_rig_player_destroy(mge_rig_player* player) {
    delete player;
}

void mge_rig_player_update(mge_rig_player* player, float dt) {
    if (player) player->player.update(dt);
}

mge_result mge_rig_player_play(mge_rig_player* player, const char* clip, const mge_rig_play_params* params) {
    if (!player || !clip) return MGE_ERROR_INVALID_ARGUMENT;
    mge_rig_play_params p;
    mge_rig_play_params_default(&p);
    if (params && !readStruct(*params, p, "mge_rig_play_params")) return MGE_ERROR_INVALID_ARGUMENT;
    if (player->player.rig().findClip(clip) < 0) return notFound("clip", clip);
    if (p.joint && *p.joint && player->player.rig().skeleton.find(p.joint) < 0)
        return notFound("joint", p.joint);
    mge::RigPlay2D options;
    options.layer = p.layer;
    options.fade = p.fade;
    options.speed = p.speed;
    options.loop = p.loop;
    options.restart = p.restart;
    if (p.joint) options.joint = p.joint;
    return player->player.play(clip, options) ? MGE_OK : MGE_ERROR_INVALID_ARGUMENT;
}

void mge_rig_player_stop(mge_rig_player* player, int layer, float fade) {
    if (player) player->player.stop(layer, fade);
}

void mge_rig_player_set_speed(mge_rig_player* player, float speed, int layer) {
    if (player) player->player.setSpeed(speed, layer);
}

void mge_rig_player_set_time(mge_rig_player* player, float seconds, int layer) {
    if (player) player->player.setTime(seconds, layer);
}

const char* mge_rig_player_clip(const mge_rig_player* player, int layer) {
    const int clip = player ? player->player.clip(layer) : -1;
    return clip < 0 ? nullptr : player->player.rig().clips[static_cast<std::size_t>(clip)].name.c_str();
}

float mge_rig_player_time(const mge_rig_player* player, int layer) {
    return player ? player->player.time(layer) : 0.0f;
}

bool mge_rig_player_finished(const mge_rig_player* player, int layer) {
    return !player || player->player.finished(layer);
}

mge_result mge_rig_player_set_skin(mge_rig_player* player, const char* skin) {
    if (!player || !skin) return MGE_ERROR_INVALID_ARGUMENT;
    return player->player.setSkin(skin) ? MGE_OK : notFound("skin", skin);
}

mge_result mge_rig_player_set_piece(mge_rig_player* player, const char* slot, const char* piece) {
    if (!player || !slot) return MGE_ERROR_INVALID_ARGUMENT;
    if (player->player.rig().findSlot(slot) < 0) return notFound("slot", slot);
    if (!piece) {
        player->player.clearPiece(slot);
        return MGE_OK;
    }
    return player->player.setPiece(slot, piece) ? MGE_OK : notFound("piece", piece);
}

mge_result mge_rig_player_set_color(mge_rig_player* player, const char* slot, const float color[4]) {
    if (!player || !slot || !color) return MGE_ERROR_INVALID_ARGUMENT;
    return player->player.setColor(slot, glm::make_vec4(color)) ? MGE_OK : notFound("slot", slot);
}

mge_result mge_rig_player_set_goal(mge_rig_player* player, const char* joint, const mge_rig_goal* goal) {
    if (!player || !joint) return MGE_ERROR_INVALID_ARGUMENT;
    if (player->player.rig().skeleton.find(joint) < 0) return notFound("joint", joint);
    if (!goal) {
        player->player.clearGoal(joint);
        return MGE_OK;
    }
    mge_rig_goal g;
    mge_rig_goal_default(&g);
    if (!readStruct(*goal, g, "mge_rig_goal")) return MGE_ERROR_INVALID_ARGUMENT;
    mge::RigGoal2D wanted;
    wanted.target = glm::make_vec2(g.target);
    wanted.twoBones = g.two_bones;
    wanted.bendPositive = g.bend_positive;
    wanted.weight = g.weight;
    wanted.facing = g.facing;
    wanted.maxTurn = g.max_turn;
    player->player.setGoal(joint, wanted);
    return MGE_OK;
}

int mge_rig_player_event_count(const mge_rig_player* player) {
    return player ? static_cast<int>(player->player.events().size()) : 0;
}

const char* mge_rig_player_event(const mge_rig_player* player, int index) {
    if (index < 0 || index >= mge_rig_player_event_count(player)) return nullptr;
    return player->player.events()[static_cast<std::size_t>(index)].c_str();
}

bool mge_rig_player_fired(const mge_rig_player* player, const char* event) {
    return player && event && player->player.fired(event);
}

bool mge_rig_player_joint(const mge_rig_player* player, const char* joint, const mge_rig_place* place,
                          float out_position[2], float out_tip[2]) {
    if (!player || !joint || player->player.rig().skeleton.find(joint) < 0) return false;
    mge_rig_place where;
    mge_rig_place_default(&where);
    if (place && !readStruct(*place, where, "mge_rig_place")) return false;
    const glm::mat3x2 matrix = matrixOf(where);
    const auto write = [&](const glm::vec2& point, float* out) {
        if (!out) return;
        const glm::vec2 there = mge::transformPoint2D(matrix, point);
        out[0] = there.x;
        out[1] = there.y;
    };
    write(player->player.jointMatrix(joint)[2], out_position);
    write(player->player.jointTip(joint), out_tip);
    return true;
}

void mge_rig_to_local(const mge_rig_place* place, float x, float y, float* out_x, float* out_y) {
    mge_rig_place where;
    mge_rig_place_default(&where);
    if (place && !readStruct(*place, where, "mge_rig_place")) return;
    const glm::vec2 point = mge::transformPoint2D(mge::inverse2D(matrixOf(where)), {x, y});
    if (out_x) *out_x = point.x;
    if (out_y) *out_y = point.y;
}

mge_result mge_ui_rig(mge_app* app, mge_texture* texture, const mge_rig_player* player,
                      const mge_rig_place* place) {
    if (!app || !texture || !player) return MGE_ERROR_INVALID_ARGUMENT;
    mge_rig_place where;
    mge_rig_place_default(&where);
    if (place && !readStruct(*place, where, "mge_rig_place")) return MGE_ERROR_INVALID_ARGUMENT;
    if (!app->uiRenderer || !texture->alive) return MGE_OK; // Headless, or still loading
    mge::RigDraw draw;
    draw.position = glm::make_vec2(where.position);
    draw.rotation = where.rotation;
    draw.scale = glm::make_vec2(where.scale);
    draw.tint = glm::make_vec4(where.tint);
    draw.nearest = where.nearest;
    if (where.normal_map && where.normal_map->alive) draw.normalMap = &where.normal_map->gpu();
    mge::drawRig2D(*app->uiRenderer, &texture->gpu(), player->player, draw);
    return MGE_OK;
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)

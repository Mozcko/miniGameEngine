// NOLINTBEGIN(readability-identifier-naming)
// C API: ropes and cloths (#512)
#include <mge/c/mge_c_internal.h>

#include <mge/physics/SoftBody.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <utility>

namespace {

    glm::vec3 toVec3(const float v[3]) {
        return {v[0], v[1], v[2]};
    }

    // What the caller's struct has, over the defaults that `out` comes with
    template <typename T> bool readStruct(const T* in, T& out, const char* name) {
        if (!in) return true;
        if (in->struct_size < sizeof(size_t)) {
            mge::c_impl::setLastError(std::string("Invalid ") + name + ".struct_size: set it to sizeof(" +
                                      name + ")");
            return false;
        }
        std::memcpy(&out, in, std::min(in->struct_size, sizeof(T)));
        return true;
    }

    bool readDesc(const mge_soft_body_desc* in, mge_soft_body_desc& out) {
        mge_soft_body_desc_default(&out);
        return readStruct(in, out, "mge_soft_body_desc");
    }

    void setUp(mge::SoftBody& soft, const mge_soft_body_desc& desc) {
        soft.radius = desc.radius;
        soft.mass = desc.mass;
        soft.friction = desc.friction;
        soft.gravityScale = desc.gravity_scale;
        soft.damping = desc.damping;
        soft.drag = desc.drag;
        soft.stretch = desc.stretch;
        soft.shear = desc.shear;
        soft.stiffness = desc.stiffness;
        soft.canSleep = desc.can_sleep;
        soft.wake();
    }

    // Far more than it can move in real time
    bool sensible(int64_t particles) {
        if (particles <= 1000000) return true;
        mge::c_impl::setLastError("Soft body: too many particles");
        return false;
    }

    mge::SoftBody* softOf(mge_app* app, mge_entity entity) {
        return app && app->world
                   ? app->world->registry().tryGet<mge::SoftBody>(mge::c_impl::toEngineEntity(entity))
                   : nullptr;
    }

    mge_result put(mge_app* app, mge_entity entity, mge::SoftBody soft, const mge_soft_body_desc& desc) {
        mge::Registry& registry = app->world->registry();
        const mge::Entity e = mge::c_impl::toEngineEntity(entity);
        if (!registry.valid(e)) return MGE_ERROR_INVALID_HANDLE;
        setUp(soft, desc);
        registry.add<mge::SoftBody>(e, std::move(soft));
        return MGE_OK;
    }

} // namespace

extern "C" {

void mge_soft_body_desc_default(mge_soft_body_desc* desc) {
    if (!desc) return;
    const mge::SoftBody soft;
    std::memset(desc, 0, sizeof(*desc));
    desc->struct_size = sizeof(*desc);
    desc->radius = soft.radius;
    desc->mass = soft.mass;
    desc->friction = soft.friction;
    desc->gravity_scale = soft.gravityScale;
    desc->damping = soft.damping;
    desc->drag = soft.drag;
    desc->stretch = soft.stretch;
    desc->shear = soft.shear;
    desc->stiffness = soft.stiffness;
    desc->can_sleep = soft.canSleep;
}

mge_result mge_soft_body_set_rope(mge_app* app, mge_entity entity, const float from[3], const float to[3],
                                  int32_t particles, float length, const mge_soft_body_desc* desc) {
    mge_soft_body_desc full;
    if (!app || !app->world || !from || !to || particles < 2 || !sensible(particles) || !(length >= 0.0f) ||
        !readDesc(desc, full)) {
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    return put(app, entity, mge::SoftBody::rope(toVec3(from), toVec3(to), particles, length), full);
}

mge_result mge_soft_body_set_cloth(mge_app* app, mge_entity entity, const float corner[3],
                                   const float right[3], const float down[3], int32_t columns, int32_t rows,
                                   const mge_soft_body_desc* desc) {
    mge_soft_body_desc full;
    if (!app || !app->world || !corner || !right || !down || columns < 2 || rows < 2 ||
        !sensible(int64_t{columns} * rows) || !readDesc(desc, full)) {
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    return put(app, entity, mge::SoftBody::cloth(toVec3(corner), toVec3(right), toVec3(down), columns, rows),
               full);
}

mge_result mge_soft_body_set_desc(mge_app* app, mge_entity entity, const mge_soft_body_desc* desc) {
    mge_soft_body_desc full;
    if (!app || !desc || !readDesc(desc, full)) return MGE_ERROR_INVALID_ARGUMENT;
    mge::SoftBody* soft = softOf(app, entity);
    if (!soft) return MGE_ERROR_NOT_FOUND;
    setUp(*soft, full);
    return MGE_OK;
}

bool mge_soft_body_has(mge_app* app, mge_entity entity) {
    return softOf(app, entity) != nullptr;
}

void mge_soft_body_remove(mge_app* app, mge_entity entity) {
    if (softOf(app, entity)) {
        app->world->registry().remove<mge::SoftBody>(mge::c_impl::toEngineEntity(entity));
    }
}

mge_result mge_soft_body_pin(mge_app* app, mge_entity entity, uint32_t particle, mge_entity to) {
    if (!app) return MGE_ERROR_INVALID_ARGUMENT;
    mge::SoftBody* soft = softOf(app, entity);
    if (!soft) return MGE_ERROR_NOT_FOUND;
    if (particle >= soft->positions.size()) return MGE_ERROR_INVALID_ARGUMENT;
    if (to == MGE_NULL_ENTITY) {
        soft->pin(particle);
        return MGE_OK;
    }
    mge::Registry& registry = app->world->registry();
    const mge::Entity target = mge::c_impl::toEngineEntity(to);
    if (!registry.valid(target) || !registry.has<mge::Transform>(target)) {
        mge::c_impl::setLastError("mge_soft_body_pin: the entity to pin to needs a Transform");
        return MGE_ERROR_INVALID_HANDLE;
    }
    soft->pin(particle, registry, target);
    return MGE_OK;
}

mge_result mge_soft_body_unpin(mge_app* app, mge_entity entity, uint32_t particle) {
    if (!app) return MGE_ERROR_INVALID_ARGUMENT;
    mge::SoftBody* soft = softOf(app, entity);
    if (!soft || !soft->pinned(particle)) return MGE_ERROR_NOT_FOUND;
    soft->unpin(particle);
    return MGE_OK;
}

mge_result mge_soft_body_wake(mge_app* app, mge_entity entity) {
    if (!app) return MGE_ERROR_INVALID_ARGUMENT;
    mge::SoftBody* soft = softOf(app, entity);
    if (!soft) return MGE_ERROR_NOT_FOUND;
    soft->wake();
    return MGE_OK;
}

mge_result mge_soft_body_shift(mge_app* app, mge_entity entity, const float offset[3]) {
    if (!app || !offset) return MGE_ERROR_INVALID_ARGUMENT;
    mge::SoftBody* soft = softOf(app, entity);
    if (!soft) return MGE_ERROR_NOT_FOUND;
    soft->shift(toVec3(offset));
    soft->wake();
    return MGE_OK;
}

mge_result mge_soft_body_get_state(mge_app* app, mge_entity entity, mge_soft_body_state* out_state) {
    if (!app || !out_state || out_state->struct_size < sizeof(size_t)) return MGE_ERROR_INVALID_ARGUMENT;
    const mge::SoftBody* soft = softOf(app, entity);
    if (!soft) return MGE_ERROR_NOT_FOUND;
    mge_soft_body_state full;
    std::memset(&full, 0, sizeof(full));
    full.struct_size = std::min(out_state->struct_size, sizeof(full));
    full.columns = soft->columns;
    full.rows = soft->rows;
    full.pins = static_cast<int32_t>(soft->pins.size());
    full.sleeping = soft->sleeping;
    std::memcpy(out_state, &full, full.struct_size);
    return MGE_OK;
}

int32_t mge_soft_body_positions(mge_app* app, mge_entity entity, float* out_positions,
                                int32_t max_particles) {
    const mge::SoftBody* soft = softOf(app, entity);
    if (!soft) return 0;
    const auto count = static_cast<int32_t>(soft->positions.size());
    static_assert(sizeof(glm::vec3) == 3 * sizeof(float));
    if (out_positions && max_particles > 0 && count > 0) {
        std::memcpy(out_positions, soft->positions.data(),
                    static_cast<size_t>(std::min(count, max_particles)) * sizeof(glm::vec3));
    }
    return count;
}

void mge_soft_mesh_options_default(mge_soft_mesh_options* options) {
    if (!options) return;
    const mge::SoftMeshOptions defaults;
    std::memset(options, 0, sizeof(*options));
    options->struct_size = sizeof(*options);
    options->sides = defaults.sides;
    options->smoothing = defaults.smoothing;
    for (int i = 0; i < 4; ++i) options->color[i] = defaults.color[i];
    for (int i = 0; i < 2; ++i) options->uv_scale[i] = defaults.uvScale[i];
}

mge_result mge_soft_body_update_mesh(mge_app* app, mge_entity entity, mge_mesh* mesh, float alpha,
                                     const mge_soft_mesh_options* options) {
    mge_soft_mesh_options full;
    mge_soft_mesh_options_default(&full);
    if (!app || !mesh || !readStruct(options, full, "mge_soft_mesh_options")) {
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    if (!mesh->dynamic) {
        mge::c_impl::setLastError("mge_soft_body_update_mesh: the mesh isn't from mge_mesh_create_dynamic");
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    const mge::SoftBody* soft = softOf(app, entity);
    if (!soft) return MGE_ERROR_NOT_FOUND;
    mge::SoftMeshOptions meshOptions;
    meshOptions.sides = full.sides;
    meshOptions.smoothing = full.smoothing;
    meshOptions.color = {full.color[0], full.color[1], full.color[2], full.color[3]};
    meshOptions.uvScale = {full.uv_scale[0], full.uv_scale[1]};
    mge::buildSoftBodyMesh(*soft, std::clamp(alpha, 0.0f, 1.0f), mesh->cpuMesh, meshOptions);
    if (mesh->alive && !mesh->dynamicMesh.update(app->gpu->device(), mesh->cpuMesh)) {
        return MGE_ERROR_GPU;
    }
    return MGE_OK;
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)

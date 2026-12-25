// NOLINTBEGIN(readability-identifier-naming)
// C API: rigid bodies on the engine's own solver (#507)
#include <mge/c/mge_c_internal.h>

#include <mge/physics/MeshCollider.h>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <memory>
#include <vector>

struct mge_physics_world {
    mge::PhysicsWorld world;
};

struct mge_collision_mesh {
    std::shared_ptr<const mge::MeshCollider> mesh;
};

namespace {

    glm::vec3 toVec3(const float v[3]) {
        return glm::vec3(v[0], v[1], v[2]);
    }

    void store(const glm::vec3& v, float out[3]) {
        out[0] = v.x;
        out[1] = v.y;
        out[2] = v.z;
    }

    // C lets any value into an enum, but C++ may not even read one that it doesn't have
    template <typename Enum> int enumValue(const Enum& value) {
        int number = 0;
        static_assert(sizeof(number) == sizeof(value), "C enums are ints");
        std::memcpy(&number, &value, sizeof(number));
        return number;
    }

    void jointDefaults(mge_joint_desc& desc, int type) {
        std::memset(&desc, 0, sizeof(desc));
        desc.struct_size = sizeof(desc);
        std::memcpy(&desc.type, &type, sizeof(type));
        desc.axis[1] = 1.0f;
        switch (type) {
        case MGE_JOINT_HINGE: {
            const mge::HingeJointDesc joint;
            store(joint.axis, desc.axis);
            desc.min_limit = joint.minAngle;
            desc.max_limit = joint.maxAngle;
            desc.max_motor_force = joint.maxMotorTorque;
            break;
        }
        case MGE_JOINT_SLIDER: {
            const mge::SliderJointDesc joint;
            store(joint.axis, desc.axis);
            desc.min_limit = joint.minDistance;
            desc.max_limit = joint.maxDistance;
            desc.max_motor_force = joint.maxMotorForce;
            break;
        }
        case MGE_JOINT_DISTANCE: {
            const mge::DistanceJointDesc joint;
            desc.min_limit = joint.minDistance;
            desc.max_limit = joint.maxDistance;
            break;
        }
        case MGE_JOINT_CONE: {
            const mge::ConeJointDesc joint;
            store(joint.twistAxis, desc.axis);
            desc.min_limit = joint.twistMin;
            desc.max_limit = joint.twistMax;
            desc.cone_angle = joint.coneAngle;
            break;
        }
        default: break;
        }
    }

    mge::RigidBody* bodyOf(mge_app* app, mge_entity entity) {
        return app && app->world
                   ? app->world->registry().tryGet<mge::RigidBody>(mge::c_impl::toEngineEntity(entity))
                   : nullptr;
    }

    // Loads the chunks that a body or a ray gets to, like mge_voxel_world_get_block
    mge::SolidQuery solidIn(mge_voxel_world* voxels) {
        if (!voxels || !voxels->world) return {};
        return [voxels](const glm::ivec3& p) {
            return voxels->registry->isSolid(mge_voxel_world_get_block(voxels, p.x, p.y, p.z));
        };
    }

} // namespace

extern "C" {

void mge_rigid_body_desc_default(mge_rigid_body_desc* desc, mge_body_shape shape) {
    if (!desc) return;
    const mge::RigidBody body;
    std::memset(desc, 0, sizeof(*desc));
    desc->struct_size = sizeof(*desc);
    desc->shape = shape;
    store(body.halfExtents, desc->half_extents);
    desc->radius = body.radius;
    desc->height = body.height;
    desc->mass = shape == MGE_BODY_MESH ? 0.0f : body.mass;
    desc->friction = body.friction;
    desc->restitution = body.restitution;
    desc->gravity_scale = body.gravityScale;
    desc->linear_damping = body.linearDamping;
    desc->angular_damping = body.angularDamping;
    desc->rotates = true;
    desc->can_sleep = body.canSleep;
}

mge_result mge_rigid_body_set_desc(mge_app* app, mge_entity entity, const mge_rigid_body_desc* desc) {
    if (!app || !app->world || !desc) return MGE_ERROR_INVALID_ARGUMENT;
    if (desc->struct_size < sizeof(size_t)) {
        mge::c_impl::setLastError(
            "Invalid mge_rigid_body_desc.struct_size: set it to sizeof(mge_rigid_body_desc)");
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    const mge::Entity e = mge::c_impl::toEngineEntity(entity);
    if (!app->world->registry().valid(e)) return MGE_ERROR_INVALID_HANDLE;

    mge_rigid_body_desc full;
    mge_rigid_body_desc_default(&full, MGE_BODY_BOX);
    std::memcpy(&full, desc, std::min(desc->struct_size, sizeof(full)));

    mge::RigidBody body;
    switch (enumValue(full.shape)) {
    case MGE_BODY_BOX: body.shape = mge::ShapeType::Box; break;
    case MGE_BODY_SPHERE: body.shape = mge::ShapeType::Sphere; break;
    case MGE_BODY_CAPSULE: body.shape = mge::ShapeType::Capsule; break;
    case MGE_BODY_MESH: body.shape = mge::ShapeType::Mesh; break;
    default:
        mge::c_impl::setLastError("Invalid mge_rigid_body_desc.shape");
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    body.halfExtents = toVec3(full.half_extents);
    body.radius = full.radius;
    body.height = full.height;
    if (full.mesh) {
        body.mesh = full.mesh->mesh;
    }
    body.mass = full.mass;
    body.friction = full.friction;
    body.restitution = full.restitution;
    body.gravityScale = full.gravity_scale;
    body.linearDamping = full.linear_damping;
    body.angularDamping = full.angular_damping;
    body.rotates = full.rotates;
    body.canSleep = full.can_sleep;
    body.velocity = toVec3(full.velocity);
    body.angularVelocity = toVec3(full.angular_velocity);
    app->world->registry().add<mge::RigidBody>(e, body);
    return MGE_OK;
}

mge_result mge_rigid_body_get_desc(mge_app* app, mge_entity entity, mge_rigid_body_desc* out_desc) {
    if (!app || !out_desc || out_desc->struct_size < sizeof(size_t)) return MGE_ERROR_INVALID_ARGUMENT;
    const mge::RigidBody* body = bodyOf(app, entity);
    if (!body) return MGE_ERROR_NOT_FOUND;

    mge_rigid_body_desc full;
    std::memset(&full, 0, sizeof(full));
    full.struct_size = std::min(out_desc->struct_size, sizeof(full));
    full.shape = body->shape == mge::ShapeType::Sphere    ? MGE_BODY_SPHERE
                 : body->shape == mge::ShapeType::Capsule ? MGE_BODY_CAPSULE
                 : body->shape == mge::ShapeType::Mesh    ? MGE_BODY_MESH
                                                          : MGE_BODY_BOX;
    store(body->halfExtents, full.half_extents);
    full.radius = body->radius;
    full.height = body->height;
    full.mass = body->mass;
    full.friction = body->friction;
    full.restitution = body->restitution;
    full.gravity_scale = body->gravityScale;
    full.linear_damping = body->linearDamping;
    full.angular_damping = body->angularDamping;
    full.rotates = body->rotates;
    store(body->velocity, full.velocity);
    store(body->angularVelocity, full.angular_velocity);
    full.grounded = body->grounded;
    full.can_sleep = body->canSleep;
    full.sleeping = body->sleeping;
    std::memcpy(out_desc, &full, full.struct_size);
    return MGE_OK;
}

mge_result mge_rigid_body_set_velocity(mge_app* app, mge_entity entity, const float linear[3],
                                       const float angular[3]) {
    if (!app) return MGE_ERROR_INVALID_ARGUMENT;
    mge::RigidBody* body = bodyOf(app, entity);
    if (!body) return MGE_ERROR_NOT_FOUND;
    if (linear) body->velocity = toVec3(linear);
    if (angular) body->angularVelocity = toVec3(angular);
    return MGE_OK;
}

mge_result mge_rigid_body_apply_impulse(mge_app* app, mge_entity entity, const float impulse[3],
                                        const float point[3]) {
    if (!app || !impulse) return MGE_ERROR_INVALID_ARGUMENT;
    mge::RigidBody* body = bodyOf(app, entity);
    if (!body) return MGE_ERROR_NOT_FOUND;
    if (!point) {
        body->applyImpulse(toVec3(impulse));
        return MGE_OK;
    }
    const mge::Transform* transform =
        app->world->registry().tryGet<mge::Transform>(mge::c_impl::toEngineEntity(entity));
    if (!transform) return MGE_ERROR_NOT_FOUND;
    body->applyImpulse(toVec3(impulse), toVec3(point) - transform->position, transform->rotation);
    return MGE_OK;
}

mge_result mge_rigid_body_add_force(mge_app* app, mge_entity entity, const float force[3],
                                    const float point[3]) {
    if (!app || !force) return MGE_ERROR_INVALID_ARGUMENT;
    mge::RigidBody* body = bodyOf(app, entity);
    if (!body) return MGE_ERROR_NOT_FOUND;
    if (!point) {
        body->addForce(toVec3(force));
        return MGE_OK;
    }
    const mge::Transform* transform =
        app->world->registry().tryGet<mge::Transform>(mge::c_impl::toEngineEntity(entity));
    if (!transform) return MGE_ERROR_NOT_FOUND;
    body->addForce(toVec3(force), toVec3(point) - transform->position);
    return MGE_OK;
}

mge_result mge_rigid_body_wake(mge_app* app, mge_entity entity) {
    if (!app) return MGE_ERROR_INVALID_ARGUMENT;
    mge::RigidBody* body = bodyOf(app, entity);
    if (!body) return MGE_ERROR_NOT_FOUND;
    body->wake();
    return MGE_OK;
}

mge_collision_mesh* mge_collision_mesh_create(const float* positions, size_t vertex_count,
                                              const uint32_t* indices, size_t index_count) {
    if (!positions || !indices) {
        mge::c_impl::setLastError("mge_collision_mesh_create: positions and indices are needed");
        return nullptr;
    }
    auto collider = std::make_shared<mge::MeshCollider>();
    for (size_t i = 0; i + 2 < index_count; i += 3) {
        if (indices[i] < vertex_count && indices[i + 1] < vertex_count && indices[i + 2] < vertex_count) {
            collider->addTriangle(toVec3(positions + indices[i] * size_t{3}),
                                  toVec3(positions + indices[i + 1] * size_t{3}),
                                  toVec3(positions + indices[i + 2] * size_t{3}));
        }
    }
    if (collider->empty()) {
        mge::c_impl::setLastError("mge_collision_mesh_create: no triangle with an area");
        return nullptr;
    }
    collider->build();
    return new mge_collision_mesh{std::move(collider)};
}

void mge_collision_mesh_destroy(mge_collision_mesh* mesh) {
    delete mesh;
}

mge_physics_world* mge_physics_world_create(const float gravity[3]) {
    auto* world = new mge_physics_world();
    if (gravity) {
        world->world.settings().gravity = toVec3(gravity);
    }
    return world;
}

void mge_physics_world_destroy(mge_physics_world* world) {
    delete world;
}

mge_result mge_physics_world_set_substeps(mge_physics_world* world, int32_t substeps) {
    if (!world || substeps < 1) return MGE_ERROR_INVALID_ARGUMENT;
    world->world.settings().substeps = substeps;
    return MGE_OK;
}

mge_result mge_physics_world_set_sleep(mge_physics_world* world, float velocity, float delay) {
    if (!world || !(velocity >= 0.0f) || !(delay >= 0.0f)) return MGE_ERROR_INVALID_ARGUMENT;
    world->world.settings().sleepVelocity = velocity;
    world->world.settings().sleepDelay = delay;
    return MGE_OK;
}

int32_t mge_physics_world_sleeping_count(const mge_physics_world* world) {
    return world ? static_cast<int32_t>(world->world.sleepingCount()) : 0;
}

mge_result mge_physics_world_set_wind(mge_physics_world* world, const float wind[3]) {
    if (!world || !wind) return MGE_ERROR_INVALID_ARGUMENT;
    world->world.settings().wind = toVec3(wind);
    return MGE_OK;
}

mge_result mge_physics_world_set_soft_substeps(mge_physics_world* world, int32_t substeps) {
    if (!world || substeps < 1) return MGE_ERROR_INVALID_ARGUMENT;
    world->world.settings().softSubsteps = substeps;
    return MGE_OK;
}

mge_result mge_physics_world_step(mge_physics_world* world, mge_app* app, mge_voxel_world* voxels, float dt) {
    if (!world || !app || !app->world || !(dt >= 0.0f)) return MGE_ERROR_INVALID_ARGUMENT;
    world->world.setVoxels(solidIn(voxels));
    world->world.step(app->world->registry(), dt);
    world->world.setVoxels({}); // Nothing keeps `voxels` after the call
    return MGE_OK;
}

bool mge_physics_world_raycast(mge_physics_world* world, mge_app* app, mge_voxel_world* voxels,
                               const float origin[3], const float direction[3], float max_distance,
                               mge_entity ignore, mge_body_raycast_hit* out_hit) {
    if (!world || !app || !app->world || !origin || !direction) return false;
    const glm::vec3 towards = toVec3(direction);
    const float length = glm::length(towards);
    if (!(length > 0.0f) || !(max_distance >= 0.0f)) return false;
    world->world.setVoxels(solidIn(voxels));
    const auto hit = world->world.raycast(
        app->world->registry(), mge::Ray{toVec3(origin), towards / length}, max_distance,
        ignore == MGE_NULL_ENTITY ? mge::kNullEntity : mge::c_impl::toEngineEntity(ignore));
    world->world.setVoxels({});
    if (!hit) return false;
    if (out_hit) {
        out_hit->entity =
            hit->entity == mge::kNullEntity ? MGE_NULL_ENTITY : mge::c_impl::fromEngineEntity(hit->entity);
        out_hit->distance = hit->distance;
        store(hit->point, out_hit->point);
        store(hit->normal, out_hit->normal);
    }
    return true;
}

void mge_joint_desc_default(mge_joint_desc* desc, mge_joint_type type) {
    if (desc) jointDefaults(*desc, enumValue(type));
}

mge_joint mge_joint_add(mge_physics_world* world, mge_app* app, mge_entity a, mge_entity b,
                        const mge_joint_desc* desc) {
    if (!world || !app || !app->world || !desc || desc->struct_size < sizeof(size_t)) {
        mge::c_impl::setLastError(
            "mge_joint_add: a world, an app and a desc with its struct_size are needed");
        return MGE_JOINT_INVALID;
    }
    // The type comes right after the size: without it, the first one
    int type = MGE_JOINT_FIXED;
    if (desc->struct_size >= offsetof(mge_joint_desc, type) + sizeof(type)) {
        std::memcpy(&type, &desc->type, sizeof(type));
    }
    mge_joint_desc full;
    jointDefaults(full, type);
    std::memcpy(&full, desc, std::min(desc->struct_size, sizeof(full)));

    mge::Registry& registry = app->world->registry();
    const mge::Entity bodyA = mge::c_impl::toEngineEntity(a);
    const mge::Entity bodyB = b == MGE_NULL_ENTITY ? mge::kNullEntity : mge::c_impl::toEngineEntity(b);
    const auto common = [&](auto joint) {
        joint.breakForce = full.break_force;
        joint.collideConnected = full.collide_connected;
        return joint;
    };
    mge::JointId id;
    switch (type) {
    case MGE_JOINT_FIXED:
        id = world->world.addFixedJoint(registry, bodyA, bodyB, common(mge::FixedJointDesc{}));
        break;
    case MGE_JOINT_HINGE: {
        auto joint = common(mge::HingeJointDesc{});
        joint.anchor = toVec3(full.anchor);
        joint.axis = toVec3(full.axis);
        joint.minAngle = full.min_limit;
        joint.maxAngle = full.max_limit;
        joint.motor = full.motor;
        joint.motorSpeed = full.motor_speed;
        joint.maxMotorTorque = full.max_motor_force;
        id = world->world.addHingeJoint(registry, bodyA, bodyB, joint);
        break;
    }
    case MGE_JOINT_SLIDER: {
        auto joint = common(mge::SliderJointDesc{});
        joint.anchor = toVec3(full.anchor);
        joint.axis = toVec3(full.axis);
        joint.minDistance = full.min_limit;
        joint.maxDistance = full.max_limit;
        joint.motor = full.motor;
        joint.motorSpeed = full.motor_speed;
        joint.maxMotorForce = full.max_motor_force;
        id = world->world.addSliderJoint(registry, bodyA, bodyB, joint);
        break;
    }
    case MGE_JOINT_BALL: {
        auto joint = common(mge::BallJointDesc{});
        joint.anchor = toVec3(full.anchor);
        id = world->world.addBallJoint(registry, bodyA, bodyB, joint);
        break;
    }
    case MGE_JOINT_DISTANCE: {
        auto joint = common(mge::DistanceJointDesc{});
        joint.anchorA = toVec3(full.anchor);
        joint.anchorB = toVec3(full.anchor_b);
        joint.minDistance = full.min_limit;
        joint.maxDistance = full.max_limit;
        joint.frequency = full.frequency;
        joint.damping = full.damping;
        id = world->world.addDistanceJoint(registry, bodyA, bodyB, joint);
        break;
    }
    case MGE_JOINT_CONE: {
        auto joint = common(mge::ConeJointDesc{});
        joint.anchor = toVec3(full.anchor);
        joint.twistAxis = toVec3(full.axis);
        joint.coneAngle = full.cone_angle;
        joint.twistMin = full.min_limit;
        joint.twistMax = full.max_limit;
        id = world->world.addConeJoint(registry, bodyA, bodyB, joint);
        break;
    }
    default: mge::c_impl::setLastError("Invalid mge_joint_desc.type"); return MGE_JOINT_INVALID;
    }
    if (!id.valid()) {
        mge::c_impl::setLastError(
            "mge_joint_add: needs two different entities with a Transform and a rigid body, and an axis");
    }
    return id.value;
}

void mge_joint_remove(mge_physics_world* world, mge_joint joint) {
    if (world) world->world.removeJoint(mge::JointId{joint});
}

bool mge_joint_exists(const mge_physics_world* world, mge_joint joint) {
    return world && world->world.contains(mge::JointId{joint});
}

mge_result mge_joint_set_motor(mge_physics_world* world, mge_joint joint, bool enabled, float speed) {
    if (!world) return MGE_ERROR_INVALID_ARGUMENT;
    if (!mge_joint_exists(world, joint)) return MGE_ERROR_NOT_FOUND;
    world->world.setMotor(mge::JointId{joint}, enabled, speed);
    return MGE_OK;
}

float mge_joint_position(const mge_physics_world* world, mge_joint joint) {
    // The one that it isn't gives 0
    return world ? world->world.hingeAngle(mge::JointId{joint}) +
                       world->world.sliderPosition(mge::JointId{joint})
                 : 0.0f;
}

int32_t mge_physics_world_broken_joints(const mge_physics_world* world, mge_joint* out_joints,
                                        int32_t capacity) {
    if (!world) return 0;
    const std::vector<mge::JointId>& broken = world->world.brokenJoints();
    for (std::size_t i = 0; out_joints && i < broken.size() && static_cast<int32_t>(i) < capacity; ++i) {
        out_joints[i] = broken[i].value;
    }
    return static_cast<int32_t>(broken.size());
}

void mge_physics_world_shift_origin(mge_physics_world* world, const float shift[3]) {
    if (world && shift) world->world.shiftOrigin(toVec3(shift));
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)

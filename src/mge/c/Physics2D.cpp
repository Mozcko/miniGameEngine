// NOLINTBEGIN(readability-identifier-naming)
// C API: 2D rigid bodies (#510)
#include <mge/c/mge_c_internal.h>

#include <mge/physics/PhysicsWorld2D.h>
#include <mge/physics/TileCollision2D.h>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <iterator>
#include <optional>
#include <vector>

struct mge_physics2d_world {
    mge::CollisionWorld2D colliders;
    mge::PhysicsWorld2D physics;
    mge::TileCollisionMap ground; // Its shape() reads `tiles`
    std::vector<mge::TileShape> tiles;
    glm::ivec2 size{0};
    std::vector<mge_trigger2d_event> events;
};

namespace {

    glm::vec2 toVec2(const float v[2]) {
        return glm::vec2(v[0], v[1]);
    }

    void store(const glm::vec2& v, float out[2]) {
        out[0] = v.x;
        out[1] = v.y;
    }

    // C lets any value into an enum, but C++ may not even read one that it doesn't have
    template <typename Enum> int enumValue(const Enum& value) {
        int number = 0;
        static_assert(sizeof(number) == sizeof(value), "C enums are ints");
        std::memcpy(&number, &value, sizeof(number));
        return number;
    }

    void bodyDefaults(mge_body2d_desc& desc, int shape) {
        const mge::Collider2D collider;
        const mge::RigidBody2D body;
        std::memset(&desc, 0, sizeof(desc));
        desc.struct_size = sizeof(desc);
        std::memcpy(&desc.shape, &shape, sizeof(shape));
        store(collider.halfExtents, desc.half_extents);
        desc.radius = collider.radius;
        desc.height = shape == MGE_SHAPE2D_CAPSULE ? 4.0f * collider.radius : collider.height;
        desc.layer = collider.layer;
        desc.mask = collider.mask;
        desc.rotates = true;
        desc.mass = body.mass;
        desc.friction = body.friction;
        desc.restitution = body.restitution;
        desc.gravity_scale = body.gravityScale;
        desc.linear_damping = body.linearDamping;
        desc.angular_damping = body.angularDamping;
        desc.can_sleep = body.canSleep;
    }

    void jointDefaults(mge_joint2d_desc& desc, int type) {
        std::memset(&desc, 0, sizeof(desc));
        desc.struct_size = sizeof(desc);
        std::memcpy(&desc.type, &type, sizeof(type));
        const mge::RevoluteJoint2DDesc revolute;
        const mge::DistanceJoint2DDesc distance;
        desc.max_motor_torque = revolute.maxMotorTorque;
        if (type == MGE_JOINT2D_REVOLUTE) {
            desc.min_limit = revolute.minAngle;
            desc.max_limit = revolute.maxAngle;
        } else if (type == MGE_JOINT2D_DISTANCE) {
            desc.min_limit = distance.minDistance;
            desc.max_limit = distance.maxDistance;
        }
    }

    // Fills in the shape of the collider. False if it has none.
    bool readShape(const mge_body2d_desc& desc, mge::Collider2D& collider) {
        switch (enumValue(desc.shape)) {
        case MGE_SHAPE2D_BOX: collider = mge::Collider2D::box(toVec2(desc.half_extents)); return true;
        case MGE_SHAPE2D_CIRCLE: collider = mge::Collider2D::circle(desc.radius); return true;
        case MGE_SHAPE2D_CAPSULE: collider = mge::Collider2D::capsule(desc.radius, desc.height); return true;
        case MGE_SHAPE2D_POLYGON: {
            std::vector<glm::vec2> corners;
            for (int32_t i = 0; i < std::min(desc.corner_count, MGE_POLYGON2D_MAX_CORNERS); ++i) {
                corners.push_back(toVec2(desc.corners + i * std::ptrdiff_t{2}));
            }
            collider = mge::Collider2D::polygon(corners);
            return collider.corners.valid();
        }
        default: return false;
        }
    }

    // By mge_tile2d
    const mge::TileShape kTiles[] = {
        mge::TileShape::empty(),
        mge::TileShape::solid(),
        mge::TileShape::oneWay(),
        mge::TileShape::slopeUp45(),
        mge::TileShape::slopeDown45(),
        mge::TileShape::slopeUpShallowLow(),
        mge::TileShape::slopeUpShallowHigh(),
        mge::TileShape::slopeDownShallowHigh(),
        mge::TileShape::slopeDownShallowLow(),
    };

    struct Parts {
        mge::RigidBody2D* body = nullptr;
        mge::Collider2D* collider = nullptr;
    };

    std::optional<Parts> partsOf(mge_app* app, mge_entity entity) {
        if (!app || !app->world) return std::nullopt;
        const mge::Entity e = mge::c_impl::toEngineEntity(entity);
        const Parts parts{app->world->registry().tryGet<mge::RigidBody2D>(e),
                          app->world->registry().tryGet<mge::Collider2D>(e)};
        return parts.body && parts.collider ? std::optional<Parts>(parts) : std::nullopt;
    }

} // namespace

extern "C" {

void mge_body2d_desc_default(mge_body2d_desc* desc, mge_shape2d shape) {
    if (desc) bodyDefaults(*desc, enumValue(shape));
}

mge_result mge_body2d_set_desc(mge_app* app, mge_entity entity, const mge_body2d_desc* desc) {
    if (!app || !app->world || !desc) return MGE_ERROR_INVALID_ARGUMENT;
    if (desc->struct_size < sizeof(size_t)) {
        mge::c_impl::setLastError("Invalid mge_body2d_desc.struct_size: set it to sizeof(mge_body2d_desc)");
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    mge::Registry& registry = app->world->registry();
    const mge::Entity e = mge::c_impl::toEngineEntity(entity);
    if (!registry.valid(e)) return MGE_ERROR_INVALID_HANDLE;

    mge_body2d_desc full;
    bodyDefaults(full, MGE_SHAPE2D_BOX);
    std::memcpy(&full, desc, std::min(desc->struct_size, sizeof(full)));

    mge::Collider2D collider;
    if (!readShape(full, collider)) {
        mge::c_impl::setLastError(
            "Invalid mge_body2d_desc: unknown shape, or a polygon without 3 to 8 corners and an area");
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    collider.offset = toVec2(full.offset);
    collider.layer = full.layer;
    collider.mask = full.mask;
    collider.isTrigger = full.is_trigger;
    collider.oneWay = full.one_way;
    collider.rotates = full.rotates;

    mge::RigidBody2D body;
    body.mass = full.mass;
    body.friction = full.friction;
    body.restitution = full.restitution;
    body.gravityScale = full.gravity_scale;
    body.linearDamping = full.linear_damping;
    body.angularDamping = full.angular_damping;
    body.velocity = toVec2(full.velocity);
    body.angularVelocity = full.angular_velocity;
    body.canSleep = full.can_sleep;
    registry.add<mge::Collider2D>(e, collider);
    registry.add<mge::RigidBody2D>(e, body);
    return MGE_OK;
}

mge_result mge_body2d_get_desc(mge_app* app, mge_entity entity, mge_body2d_desc* out_desc) {
    if (!app || !out_desc || out_desc->struct_size < sizeof(size_t)) return MGE_ERROR_INVALID_ARGUMENT;
    const auto parts = partsOf(app, entity);
    if (!parts) return MGE_ERROR_NOT_FOUND;
    const mge::Collider2D& collider = *parts->collider;
    const mge::RigidBody2D& body = *parts->body;

    mge_body2d_desc full;
    std::memset(&full, 0, sizeof(full));
    full.struct_size = std::min(out_desc->struct_size, sizeof(full));
    full.shape = collider.shape == mge::Shape2DType::Circle    ? MGE_SHAPE2D_CIRCLE
                 : collider.shape == mge::Shape2DType::Capsule ? MGE_SHAPE2D_CAPSULE
                 : collider.shape == mge::Shape2DType::Polygon ? MGE_SHAPE2D_POLYGON
                                                               : MGE_SHAPE2D_BOX;
    store(collider.halfExtents, full.half_extents);
    full.radius = collider.radius;
    full.height = collider.height;
    full.corner_count = static_cast<int32_t>(collider.corners.count);
    for (std::uint32_t i = 0; i < collider.corners.count; ++i) {
        store(collider.corners.points[i], full.corners + i * std::size_t{2});
    }
    store(collider.offset, full.offset);
    full.layer = collider.layer;
    full.mask = collider.mask;
    full.is_trigger = collider.isTrigger;
    full.one_way = collider.oneWay;
    full.rotates = collider.rotates;
    full.mass = body.mass;
    full.friction = body.friction;
    full.restitution = body.restitution;
    full.gravity_scale = body.gravityScale;
    full.linear_damping = body.linearDamping;
    full.angular_damping = body.angularDamping;
    store(body.velocity, full.velocity);
    full.angular_velocity = body.angularVelocity;
    full.grounded = body.grounded;
    full.can_sleep = body.canSleep;
    full.sleeping = body.sleeping;
    std::memcpy(out_desc, &full, full.struct_size);
    return MGE_OK;
}

void mge_body2d_remove(mge_app* app, mge_entity entity) {
    if (!partsOf(app, entity)) return;
    const mge::Entity e = mge::c_impl::toEngineEntity(entity);
    app->world->registry().remove<mge::RigidBody2D>(e);
    app->world->registry().remove<mge::Collider2D>(e);
}

mge_result mge_body2d_set_velocity(mge_app* app, mge_entity entity, const float linear[2],
                                   const float* angular) {
    if (!app) return MGE_ERROR_INVALID_ARGUMENT;
    const auto parts = partsOf(app, entity);
    if (!parts) return MGE_ERROR_NOT_FOUND;
    if (linear) parts->body->velocity = toVec2(linear);
    if (angular) parts->body->angularVelocity = *angular;
    return MGE_OK;
}

mge_result mge_body2d_apply_impulse(mge_app* app, mge_entity entity, const float impulse[2],
                                    const float point[2]) {
    if (!app || !impulse) return MGE_ERROR_INVALID_ARGUMENT;
    const auto parts = partsOf(app, entity);
    if (!parts) return MGE_ERROR_NOT_FOUND;
    if (!point) {
        parts->body->applyImpulse(toVec2(impulse));
        return MGE_OK;
    }
    const mge::Transform* transform =
        app->world->registry().tryGet<mge::Transform>(mge::c_impl::toEngineEntity(entity));
    if (!transform) return MGE_ERROR_NOT_FOUND;
    parts->body->applyImpulse(toVec2(impulse), toVec2(point), *parts->collider, *transform);
    return MGE_OK;
}

mge_result mge_body2d_wake(mge_app* app, mge_entity entity) {
    if (!app) return MGE_ERROR_INVALID_ARGUMENT;
    const auto parts = partsOf(app, entity);
    if (!parts) return MGE_ERROR_NOT_FOUND;
    parts->body->wake();
    return MGE_OK;
}

mge_physics2d_world* mge_physics2d_world_create(const float gravity[2]) {
    auto* world = new mge_physics2d_world();
    if (gravity) world->physics.settings.gravity = toVec2(gravity);
    world->ground.shape = [world](const glm::ivec2& tile) {
        const bool inside = tile.x >= 0 && tile.y >= 0 && tile.x < world->size.x && tile.y < world->size.y;
        return inside
                   ? world->tiles[static_cast<std::size_t>(tile.y) * static_cast<std::size_t>(world->size.x) +
                                  static_cast<std::size_t>(tile.x)]
                   : mge::TileShape::empty();
    };
    return world;
}

void mge_physics2d_world_destroy(mge_physics2d_world* world) {
    delete world;
}

mge_result mge_physics2d_world_set_substeps(mge_physics2d_world* world, int32_t substeps) {
    if (!world || substeps < 1) return MGE_ERROR_INVALID_ARGUMENT;
    world->physics.settings.substeps = substeps;
    return MGE_OK;
}

mge_result mge_physics2d_world_set_unit(mge_physics2d_world* world, float unit) {
    if (!world || !(unit > 0.0f)) return MGE_ERROR_INVALID_ARGUMENT;
    const mge::Physics2DSettings defaults;
    world->physics.settings.unit = unit;
    world->physics.settings.maxSpeed = defaults.maxSpeed * unit;
    world->physics.settings.restingSpeed = defaults.restingSpeed * unit;
    return MGE_OK;
}

mge_result mge_physics2d_world_set_sleep(mge_physics2d_world* world, float velocity, float delay) {
    if (!world || !(velocity >= 0.0f) || !(delay >= 0.0f)) return MGE_ERROR_INVALID_ARGUMENT;
    world->physics.settings.sleepVelocity = velocity;
    world->physics.settings.sleepDelay = delay;
    return MGE_OK;
}

int32_t mge_physics2d_world_sleeping_count(const mge_physics2d_world* world) {
    return world ? static_cast<int32_t>(world->physics.sleepingCount()) : 0;
}

mge_result mge_physics2d_world_set_tiles(mge_physics2d_world* world, const uint8_t* tiles, int32_t width,
                                         int32_t height, const float tile_size[2]) {
    if (!world) return MGE_ERROR_INVALID_ARGUMENT;
    if (!tiles) {
        world->tiles.clear();
        world->size = glm::ivec2(0);
        return MGE_OK;
    }
    if (width < 1 || height < 1 || !tile_size || !(tile_size[0] > 0.0f) || !(tile_size[1] > 0.0f)) {
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    const std::size_t count = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    const uint8_t* end = tiles + count;
    if (std::any_of(tiles, end, [](uint8_t tile) { return tile >= std::size(kTiles); })) {
        mge::c_impl::setLastError("mge_physics2d_world_set_tiles: a value that isn't an mge_tile2d");
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    world->tiles.resize(count);
    std::transform(tiles, end, world->tiles.begin(), [](uint8_t tile) { return kTiles[tile]; });
    world->size = {width, height};
    world->ground.tileSize = toVec2(tile_size);
    return MGE_OK;
}

mge_result mge_physics2d_world_step(mge_physics2d_world* world, mge_app* app, float dt) {
    if (!world || !app || !app->world || !(dt >= 0.0f)) return MGE_ERROR_INVALID_ARGUMENT;
    world->colliders.syncFromRegistry(app->world->registry());
    world->physics.step(app->world->registry(), world->colliders, &world->ground, dt);
    world->events.clear();
    for (const mge::TriggerEvent2D& event : world->colliders.stepTriggers()) {
        if (event.type != mge::TriggerEvent2DType::Stay) {
            world->events.push_back({mge::c_impl::fromEngineEntity(event.trigger),
                                     mge::c_impl::fromEngineEntity(event.other),
                                     event.type == mge::TriggerEvent2DType::Enter});
        }
    }
    return MGE_OK;
}

bool mge_physics2d_world_raycast(const mge_physics2d_world* world, const float origin[2],
                                 const float direction[2], float max_distance, uint32_t mask,
                                 mge_raycast2d_hit* out_hit) {
    if (!world || !origin || !direction) return false;
    const mge::Collision2DScene scene{&world->ground, &world->colliders, mask, mge::kNullEntity};
    const auto hit = mge::raycast2D(scene, toVec2(origin), toVec2(direction), max_distance);
    if (!hit) return false;
    if (out_hit) {
        out_hit->entity = hit->hitTile ? MGE_NULL_ENTITY : mge::c_impl::fromEngineEntity(hit->entity);
        store(hit->point, out_hit->point);
        store(hit->normal, out_hit->normal);
        out_hit->distance = hit->distance;
    }
    return true;
}

int32_t mge_physics2d_world_trigger_events(const mge_physics2d_world* world, mge_trigger2d_event* out_events,
                                           int32_t capacity) {
    if (!world) return 0;
    const auto count = static_cast<int32_t>(world->events.size());
    if (out_events && capacity > 0) {
        std::copy_n(world->events.begin(), std::min(count, capacity), out_events);
    }
    return count;
}

void mge_joint2d_desc_default(mge_joint2d_desc* desc, mge_joint2d_type type) {
    if (desc) jointDefaults(*desc, enumValue(type));
}

mge_joint mge_joint2d_add(mge_physics2d_world* world, mge_app* app, mge_entity a, mge_entity b,
                          const mge_joint2d_desc* desc) {
    if (!world || !app || !app->world || !desc || desc->struct_size < sizeof(size_t)) {
        mge::c_impl::setLastError(
            "mge_joint2d_add: a world, an app and a desc with its struct_size are needed");
        return MGE_JOINT_INVALID;
    }
    // The type comes right after the size: without it, the first one
    int type = MGE_JOINT2D_WELD;
    if (desc->struct_size >= offsetof(mge_joint2d_desc, type) + sizeof(type)) {
        std::memcpy(&type, &desc->type, sizeof(type));
    }
    mge_joint2d_desc full;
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
    case MGE_JOINT2D_WELD:
        id = world->physics.addWeldJoint(registry, bodyA, bodyB, common(mge::WeldJoint2DDesc{}));
        break;
    case MGE_JOINT2D_REVOLUTE: {
        auto joint = common(mge::RevoluteJoint2DDesc{});
        joint.anchor = toVec2(full.anchor);
        joint.minAngle = full.min_limit;
        joint.maxAngle = full.max_limit;
        joint.motor = full.motor;
        joint.motorSpeed = full.motor_speed;
        joint.maxMotorTorque = full.max_motor_torque;
        id = world->physics.addRevoluteJoint(registry, bodyA, bodyB, joint);
        break;
    }
    case MGE_JOINT2D_DISTANCE: {
        auto joint = common(mge::DistanceJoint2DDesc{});
        joint.anchorA = toVec2(full.anchor);
        joint.anchorB = toVec2(full.anchor_b);
        joint.minDistance = full.min_limit;
        joint.maxDistance = full.max_limit;
        joint.frequency = full.frequency;
        joint.damping = full.damping;
        id = world->physics.addDistanceJoint(registry, bodyA, bodyB, joint);
        break;
    }
    default: mge::c_impl::setLastError("Invalid mge_joint2d_desc.type"); return MGE_JOINT_INVALID;
    }
    if (!id.valid()) {
        mge::c_impl::setLastError("mge_joint2d_add: needs two different entities with a Transform and a 2D "
                                  "body that isn't a trigger");
    }
    return id.value;
}

void mge_joint2d_remove(mge_physics2d_world* world, mge_joint joint) {
    if (world) world->physics.removeJoint(mge::JointId{joint});
}

bool mge_joint2d_exists(const mge_physics2d_world* world, mge_joint joint) {
    return world && world->physics.contains(mge::JointId{joint});
}

mge_result mge_joint2d_set_motor(mge_physics2d_world* world, mge_joint joint, bool enabled, float speed) {
    if (!world) return MGE_ERROR_INVALID_ARGUMENT;
    if (!mge_joint2d_exists(world, joint)) return MGE_ERROR_NOT_FOUND;
    world->physics.setMotor(mge::JointId{joint}, enabled, speed);
    return MGE_OK;
}

float mge_joint2d_angle(const mge_physics2d_world* world, mge_joint joint) {
    return world ? world->physics.jointAngle(mge::JointId{joint}) : 0.0f;
}

int32_t mge_physics2d_world_broken_joints(const mge_physics2d_world* world, mge_joint* out_joints,
                                          int32_t capacity) {
    if (!world) return 0;
    const std::vector<mge::JointId>& broken = world->physics.brokenJoints();
    for (std::size_t i = 0; out_joints && i < broken.size() && static_cast<int32_t>(i) < capacity; ++i) {
        out_joints[i] = broken[i].value;
    }
    return static_cast<int32_t>(broken.size());
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)

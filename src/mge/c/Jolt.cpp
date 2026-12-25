// NOLINTBEGIN(readability-identifier-naming)
// C API: Jolt physics (#382). Optional: without MGE_C_HAS_JOLT (mge_jolt not built) every call reports
// MGE_ERROR_UNSUPPORTED.
// Not mge_c_internal.h: it pulls in mge_physics, whose mge::ShapeType clashes with Jolt's
#include <mge/c/mge_c.h>
#include <mge/core/ecs/Registry.h>

#include <string>

#include <algorithm>
#include <cstring>
#include <map>
#include <set>

#if MGE_C_HAS_JOLT
#include <mge/jolt/JoltBody.h>
#include <mge/jolt/JoltWorld.h>
#endif

namespace mge::c_impl {
    void setLastError(std::string message);
    mge::Entity toEngineEntity(mge_entity e);
    mge::Registry* appRegistry(mge_app* app); // nullptr without an app / world
} // namespace mge::c_impl

struct mge_jolt_world {
#if MGE_C_HAS_JOLT
    mge::JoltWorld world;
    std::set<std::uint32_t> broken;             // Joints broken by any step so far
    std::map<std::uint32_t, bool> sliderJoints; // Joint → true for sliders (position in metres)

    explicit mge_jolt_world(const mge::JoltSettings& settings) : world(settings) {}
    void noteBroken() {
        for (const mge::JointId j : world.brokenJoints()) broken.insert(j.value);
    }
#endif
};

namespace {

#if MGE_C_HAS_JOLT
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

    glm::vec3 vec3Of(const float* v, const glm::vec3& fallback = glm::vec3(0.0f)) {
        return v ? glm::vec3(v[0], v[1], v[2]) : fallback;
    }
    glm::quat quatOf(const float* q) {
        return q ? glm::quat(q[3], q[0], q[1], q[2]) : glm::quat(1, 0, 0, 0);
    }
    void store(const glm::vec3& v, float* out) {
        if (!out) return;
        out[0] = v.x;
        out[1] = v.y;
        out[2] = v.z;
    }
    void store(const glm::quat& q, float* out) {
        if (!out) return;
        out[0] = q.x;
        out[1] = q.y;
        out[2] = q.z;
        out[3] = q.w;
    }

    mge::BodyDesc toDesc(const mge_jolt_body_desc& d) {
        mge::BodyDesc b;
        b.shape = d.shape == MGE_JOLT_SPHERE     ? mge::ShapeType::Sphere
                  : d.shape == MGE_JOLT_CAPSULE  ? mge::ShapeType::Capsule
                  : d.shape == MGE_JOLT_CYLINDER ? mge::ShapeType::Cylinder
                                                 : mge::ShapeType::Box;
        b.motion = d.motion == MGE_JOLT_STATIC      ? mge::MotionType::Static
                   : d.motion == MGE_JOLT_KINEMATIC ? mge::MotionType::Kinematic
                                                    : mge::MotionType::Dynamic;
        b.halfExtents = vec3Of(d.half_extents);
        b.radius = d.radius;
        b.halfHeight = d.half_height;
        b.mass = d.mass;
        b.friction = d.friction;
        b.restitution = d.restitution;
        b.linearDamping = d.linear_damping;
        b.angularDamping = d.angular_damping;
        b.gravityFactor = d.gravity_factor;
        b.sensor = d.sensor;
        b.continuous = d.continuous;
        b.userData = d.user_data;
        b.collisionGroup = d.collision_group;
        return b;
    }

    bool validBody(const mge_jolt_world* w, mge_jolt_body body) {
        return w && body != MGE_JOLT_INVALID && w->world.contains(mge::BodyId{body});
    }
#endif

#if !MGE_C_HAS_JOLT
    mge_result unsupported() {
        mge::c_impl::setLastError("Jolt physics is not built in (configure with -DMGE_WITH_JOLT=ON)");
        return MGE_ERROR_UNSUPPORTED;
    }
#endif

} // namespace

extern "C" {

bool mge_jolt_available(void) {
    return MGE_C_HAS_JOLT != 0;
}

void mge_jolt_body_desc_default(mge_jolt_body_desc* desc) {
    if (!desc) return;
    std::memset(desc, 0, sizeof(*desc));
    desc->struct_size = sizeof(*desc);
    desc->shape = MGE_JOLT_BOX;
    desc->motion = MGE_JOLT_DYNAMIC;
    desc->half_extents[0] = desc->half_extents[1] = desc->half_extents[2] = 0.5f;
    desc->radius = 0.5f;
    desc->half_height = 0.5f;
    desc->friction = 0.5f;
    desc->linear_damping = 0.05f;
    desc->angular_damping = 0.05f;
    desc->gravity_factor = 1.0f;
}

void mge_jolt_joint_desc_default(mge_jolt_joint_desc* desc, mge_jolt_joint_type type) {
    if (!desc) return;
    std::memset(desc, 0, sizeof(*desc));
    desc->struct_size = sizeof(*desc);
    desc->type = type;
    switch (type) {
    case MGE_JOLT_JOINT_HINGE:
        desc->axis[2] = 1.0f;
        desc->min_limit = -3.14159265f;
        desc->max_limit = 3.14159265f;
        desc->max_motor_force = 1e4f;
        break;
    case MGE_JOLT_JOINT_SLIDER:
        desc->axis[0] = 1.0f;
        desc->min_limit = -1e6f;
        desc->max_limit = 1e6f;
        desc->max_motor_force = 1e4f;
        break;
    case MGE_JOLT_JOINT_DISTANCE:
        desc->min_limit = -1.0f; // The distance at creation
        desc->max_limit = -1.0f;
        break;
    default: break;
    }
}

#if MGE_C_HAS_JOLT

mge_jolt_world* mge_jolt_world_create(const float gravity[3]) {
    mge::JoltSettings settings;
    if (gravity) settings.gravity = vec3Of(gravity);
    return new mge_jolt_world(settings);
}

void mge_jolt_world_destroy(mge_jolt_world* world) {
    delete world;
}

void mge_jolt_world_step(mge_jolt_world* world, float dt) {
    if (!world || dt <= 0.0f) return;
    world->world.step(dt);
    world->noteBroken();
}

uint32_t mge_jolt_world_body_count(const mge_jolt_world* world) {
    return world ? static_cast<uint32_t>(world->world.bodyCount()) : 0;
}

mge_jolt_body mge_jolt_body_add(mge_jolt_world* world, const mge_jolt_body_desc* desc,
                                const float position[3], const float rotation[4]) {
    if (!world) return MGE_JOLT_INVALID;
    mge_jolt_body_desc d;
    mge_jolt_body_desc_default(&d);
    if (!readStruct(desc, d, "mge_jolt_body_desc")) return MGE_JOLT_INVALID;
    const mge::BodyId id = world->world.addBody(toDesc(d), vec3Of(position), quatOf(rotation));
    if (!id.valid()) mge::c_impl::setLastError("Jolt: body creation failed");
    return id.value;
}

void mge_jolt_body_remove(mge_jolt_world* world, mge_jolt_body body) {
    if (validBody(world, body)) world->world.removeBody(mge::BodyId{body});
}

mge_result mge_jolt_body_get_transform(const mge_jolt_world* world, mge_jolt_body body, float out_position[3],
                                       float out_rotation[4]) {
    if (!validBody(world, body)) return MGE_ERROR_INVALID_HANDLE;
    store(world->world.position(mge::BodyId{body}), out_position);
    store(world->world.rotation(mge::BodyId{body}), out_rotation);
    return MGE_OK;
}

mge_result mge_jolt_body_set_transform(mge_jolt_world* world, mge_jolt_body body, const float position[3],
                                       const float rotation[4]) {
    if (!validBody(world, body)) return MGE_ERROR_INVALID_HANDLE;
    const mge::BodyId id{body};
    world->world.setTransform(id, vec3Of(position, world->world.position(id)),
                              rotation ? quatOf(rotation) : world->world.rotation(id));
    return MGE_OK;
}

mge_result mge_jolt_body_get_velocity(const mge_jolt_world* world, mge_jolt_body body, float out_linear[3]) {
    if (!validBody(world, body)) return MGE_ERROR_INVALID_HANDLE;
    store(world->world.linearVelocity(mge::BodyId{body}), out_linear);
    return MGE_OK;
}

mge_result mge_jolt_body_set_velocity(mge_jolt_world* world, mge_jolt_body body, const float linear[3]) {
    if (!validBody(world, body) || !linear) return MGE_ERROR_INVALID_HANDLE;
    world->world.setLinearVelocity(mge::BodyId{body}, vec3Of(linear));
    return MGE_OK;
}

mge_result mge_jolt_body_add_impulse(mge_jolt_world* world, mge_jolt_body body, const float impulse[3]) {
    if (!validBody(world, body) || !impulse) return MGE_ERROR_INVALID_HANDLE;
    world->world.addImpulse(mge::BodyId{body}, vec3Of(impulse));
    return MGE_OK;
}

mge_result mge_jolt_body_add_force(mge_jolt_world* world, mge_jolt_body body, const float force[3]) {
    if (!validBody(world, body) || !force) return MGE_ERROR_INVALID_HANDLE;
    world->world.addForce(mge::BodyId{body}, vec3Of(force));
    return MGE_OK;
}

mge_jolt_joint mge_jolt_joint_add(mge_jolt_world* world, mge_jolt_body a, mge_jolt_body b,
                                  const mge_jolt_joint_desc* desc) {
    if (!validBody(world, a) || (b != MGE_JOLT_INVALID && !validBody(world, b))) {
        mge::c_impl::setLastError("mge_jolt_joint_add: invalid body");
        return MGE_JOLT_INVALID;
    }
    mge_jolt_joint_desc d;
    mge_jolt_joint_desc_default(&d, desc ? desc->type : MGE_JOLT_JOINT_FIXED);
    if (!readStruct(desc, d, "mge_jolt_joint_desc")) return MGE_JOLT_INVALID;
    const mge::BodyId ba{a}, bb = b == MGE_JOLT_INVALID ? mge::BodyId{} : mge::BodyId{b};
    mge::JointId id;
    switch (d.type) {
    case MGE_JOLT_JOINT_FIXED: {
        mge::FixedJointDesc j;
        j.breakForce = d.break_force;
        id = world->world.addFixedJoint(ba, bb, j);
        break;
    }
    case MGE_JOLT_JOINT_HINGE: {
        mge::HingeJointDesc j;
        j.breakForce = d.break_force;
        j.anchor = vec3Of(d.anchor);
        j.axis = vec3Of(d.axis);
        j.minAngle = d.min_limit;
        j.maxAngle = d.max_limit;
        j.motor = d.motor;
        j.motorSpeed = d.motor_speed;
        j.maxMotorTorque = d.max_motor_force;
        id = world->world.addHingeJoint(ba, bb, j);
        break;
    }
    case MGE_JOLT_JOINT_SLIDER: {
        mge::SliderJointDesc j;
        j.breakForce = d.break_force;
        j.anchor = vec3Of(d.anchor);
        j.axis = vec3Of(d.axis);
        j.minDistance = d.min_limit;
        j.maxDistance = d.max_limit;
        j.motor = d.motor;
        j.motorSpeed = d.motor_speed;
        j.maxMotorForce = d.max_motor_force;
        id = world->world.addSliderJoint(ba, bb, j);
        break;
    }
    case MGE_JOLT_JOINT_BALL: {
        mge::BallJointDesc j;
        j.breakForce = d.break_force;
        j.anchor = vec3Of(d.anchor);
        id = world->world.addBallJoint(ba, bb, j);
        break;
    }
    case MGE_JOLT_JOINT_DISTANCE: {
        mge::DistanceJointDesc j;
        j.breakForce = d.break_force;
        j.anchorA = vec3Of(d.anchor);
        j.anchorB = vec3Of(d.anchor_b);
        j.minDistance = d.min_limit;
        j.maxDistance = d.max_limit;
        id = world->world.addDistanceJoint(ba, bb, j);
        break;
    }
    default: mge::c_impl::setLastError("mge_jolt_joint_add: unknown joint type"); return MGE_JOLT_INVALID;
    }
    if (id.valid()) world->sliderJoints[id.value] = d.type == MGE_JOLT_JOINT_SLIDER;
    return id.value;
}

void mge_jolt_joint_remove(mge_jolt_world* world, mge_jolt_joint joint) {
    if (!world || !world->world.contains(mge::JointId{joint})) return;
    world->world.removeJoint(mge::JointId{joint});
    world->sliderJoints.erase(joint);
}

float mge_jolt_joint_position(const mge_jolt_world* world, mge_jolt_joint joint) {
    if (!world || !world->world.contains(mge::JointId{joint})) return 0.0f;
    const auto it = world->sliderJoints.find(joint);
    if (it != world->sliderJoints.end() && it->second)
        return world->world.sliderPosition(mge::JointId{joint});
    return world->world.hingeAngle(mge::JointId{joint});
}

bool mge_jolt_joint_is_broken(const mge_jolt_world* world, mge_jolt_joint joint) {
    return world && world->broken.count(joint) != 0;
}

bool mge_jolt_raycast(const mge_jolt_world* world, const float origin[3], const float direction[3],
                      float max_distance, mge_jolt_ray_hit* out_hit) {
    if (!world || !origin || !direction) return false;
    const glm::vec3 dir = vec3Of(direction);
    if (glm::length(dir) <= 0.0f) return false;
    const std::optional<mge::PhysicsRayHit> hit =
        world->world.raycast(mge::Ray(vec3Of(origin), glm::normalize(dir)), max_distance);
    if (!hit) return false;
    if (out_hit) {
        out_hit->body = hit->body.value;
        out_hit->distance = hit->distance;
        store(hit->point, out_hit->point);
        store(hit->normal, out_hit->normal);
    }
    return true;
}

mge_result mge_jolt_component_set(mge_app* app, mge_entity entity, const mge_jolt_body_desc* desc) {
    mge::Registry* registry = mge::c_impl::appRegistry(app);
    if (!registry) return MGE_ERROR_INVALID_ARGUMENT;
    const mge::Entity e = mge::c_impl::toEngineEntity(entity);
    if (!registry->valid(e)) return MGE_ERROR_INVALID_HANDLE;
    mge_jolt_body_desc d;
    mge_jolt_body_desc_default(&d);
    if (!readStruct(desc, d, "mge_jolt_body_desc")) return MGE_ERROR_INVALID_ARGUMENT;
    mge::JoltBody body;
    body.desc = toDesc(d);
    registry->add<mge::JoltBody>(e, body);
    return MGE_OK;
}

mge_jolt_body mge_jolt_component_body(mge_app* app, mge_entity entity) {
    mge::Registry* registry = mge::c_impl::appRegistry(app);
    if (!registry) return MGE_JOLT_INVALID;
    const mge::JoltBody* body = registry->tryGet<mge::JoltBody>(mge::c_impl::toEngineEntity(entity));
    return body ? body->body.value : MGE_JOLT_INVALID;
}

void mge_jolt_world_step_app(mge_jolt_world* world, mge_app* app, float dt) {
    mge::Registry* registry = mge::c_impl::appRegistry(app);
    if (!world || !registry || dt <= 0.0f) return;
    mge::stepJolt(*registry, world->world, dt);
    world->noteBroken();
}

#else // Jolt not built

mge_jolt_world* mge_jolt_world_create(const float gravity[3]) {
    (void)gravity;
    unsupported();
    return nullptr;
}
void mge_jolt_world_destroy(mge_jolt_world* world) {
    delete world;
}
void mge_jolt_world_step(mge_jolt_world*, float) {}
uint32_t mge_jolt_world_body_count(const mge_jolt_world*) {
    return 0;
}
mge_jolt_body mge_jolt_body_add(mge_jolt_world*, const mge_jolt_body_desc*, const float*, const float*) {
    unsupported();
    return MGE_JOLT_INVALID;
}
void mge_jolt_body_remove(mge_jolt_world*, mge_jolt_body) {}
mge_result mge_jolt_body_get_transform(const mge_jolt_world*, mge_jolt_body, float*, float*) {
    return unsupported();
}
mge_result mge_jolt_body_set_transform(mge_jolt_world*, mge_jolt_body, const float*, const float*) {
    return unsupported();
}
mge_result mge_jolt_body_get_velocity(const mge_jolt_world*, mge_jolt_body, float*) {
    return unsupported();
}
mge_result mge_jolt_body_set_velocity(mge_jolt_world*, mge_jolt_body, const float*) {
    return unsupported();
}
mge_result mge_jolt_body_add_impulse(mge_jolt_world*, mge_jolt_body, const float*) {
    return unsupported();
}
mge_result mge_jolt_body_add_force(mge_jolt_world*, mge_jolt_body, const float*) {
    return unsupported();
}
mge_jolt_joint mge_jolt_joint_add(mge_jolt_world*, mge_jolt_body, mge_jolt_body, const mge_jolt_joint_desc*) {
    unsupported();
    return MGE_JOLT_INVALID;
}
void mge_jolt_joint_remove(mge_jolt_world*, mge_jolt_joint) {}
float mge_jolt_joint_position(const mge_jolt_world*, mge_jolt_joint) {
    return 0.0f;
}
bool mge_jolt_joint_is_broken(const mge_jolt_world*, mge_jolt_joint) {
    return false;
}
bool mge_jolt_raycast(const mge_jolt_world*, const float*, const float*, float, mge_jolt_ray_hit*) {
    return false;
}
mge_result mge_jolt_component_set(mge_app*, mge_entity, const mge_jolt_body_desc*) {
    return unsupported();
}
mge_jolt_body mge_jolt_component_body(mge_app*, mge_entity) {
    return MGE_JOLT_INVALID;
}
void mge_jolt_world_step_app(mge_jolt_world*, mge_app*, float) {}

#endif

} // extern "C"
// NOLINTEND(readability-identifier-naming)

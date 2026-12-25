// NOLINTBEGIN(readability-identifier-naming)
// C API: vehicles (#511)
#include <mge/c/mge_c_internal.h>

#include <mge/physics/Vehicle.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace {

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

    // What the caller's struct has, over the defaults that `out` comes with
    template <typename T> bool readStruct(const T& in, T& out, const char* name) {
        if (in.struct_size < sizeof(size_t)) {
            mge::c_impl::setLastError(std::string("Invalid ") + name + ".struct_size: set it to sizeof(" +
                                      name + ")");
            return false;
        }
        std::memcpy(&out, &in, std::min(in.struct_size, sizeof(T)));
        return true;
    }

    template <typename T> void writeStruct(T& full, T& out) {
        full.struct_size = std::min(out.struct_size, sizeof(T));
        std::memcpy(&out, &full, full.struct_size);
    }

    void toC(const mge::VehicleWheel& wheel, mge_vehicle_wheel& out) {
        std::memset(&out, 0, sizeof(out));
        out.struct_size = sizeof(out);
        store(wheel.attach, out.attach);
        out.radius = wheel.radius;
        out.suspension_length = wheel.suspensionLength;
        out.steering = wheel.steering;
        out.driven = wheel.driven;
        out.handbrake = wheel.handbrake;
        out.grip = wheel.grip;
    }

    void setUp(mge::Vehicle& vehicle, const mge_vehicle_desc& desc) {
        vehicle.acceleration = desc.acceleration;
        vehicle.topSpeed = desc.top_speed;
        vehicle.reverseSpeed = desc.reverse_speed;
        vehicle.braking = desc.braking;
        vehicle.coasting = desc.coasting;
        vehicle.tractionControl = desc.traction_control;
        vehicle.antiLock = desc.anti_lock;
        vehicle.autoHold = desc.auto_hold;
        vehicle.maxSteer = desc.max_steer;
        vehicle.steerSpeed = desc.steer_speed;
        vehicle.steerAssist = desc.steer_assist;
        vehicle.suspensionFrequency = desc.suspension_frequency;
        vehicle.suspensionDamping = desc.suspension_damping;
        vehicle.peakSlip = desc.peak_slip;
        vehicle.slideGrip = desc.slide_grip;
        vehicle.stability = desc.stability;
        vehicle.downforce = desc.downforce;
    }

    mge::Vehicle* vehicleOf(mge_app* app, mge_entity entity) {
        return app && app->world
                   ? app->world->registry().tryGet<mge::Vehicle>(mge::c_impl::toEngineEntity(entity))
                   : nullptr;
    }

} // namespace

extern "C" {

void mge_vehicle_desc_default(mge_vehicle_desc* desc) {
    if (!desc) return;
    const mge::Vehicle vehicle;
    std::memset(desc, 0, sizeof(*desc));
    desc->struct_size = sizeof(*desc);
    desc->acceleration = vehicle.acceleration;
    desc->top_speed = vehicle.topSpeed;
    desc->reverse_speed = vehicle.reverseSpeed;
    desc->braking = vehicle.braking;
    desc->coasting = vehicle.coasting;
    desc->traction_control = vehicle.tractionControl;
    desc->anti_lock = vehicle.antiLock;
    desc->auto_hold = vehicle.autoHold;
    desc->max_steer = vehicle.maxSteer;
    desc->steer_speed = vehicle.steerSpeed;
    desc->steer_assist = vehicle.steerAssist;
    desc->suspension_frequency = vehicle.suspensionFrequency;
    desc->suspension_damping = vehicle.suspensionDamping;
    desc->peak_slip = vehicle.peakSlip;
    desc->slide_grip = vehicle.slideGrip;
    desc->stability = vehicle.stability;
    desc->downforce = vehicle.downforce;
}

void mge_vehicle_wheel_default(mge_vehicle_wheel* wheel) {
    if (wheel) toC(mge::VehicleWheel{}, *wheel);
}

void mge_vehicle_car_wheels(float track, float wheelbase, float height, float wheel_radius,
                            mge_vehicle_drive drive, mge_vehicle_wheel out_wheels[4]) {
    if (!out_wheels) return;
    const int kind = enumValue(drive);
    const mge::Vehicle car = mge::Vehicle::car(track, wheelbase, height, wheel_radius,
                                               kind == MGE_DRIVE_ALL     ? mge::Vehicle::Drive::All
                                               : kind == MGE_DRIVE_FRONT ? mge::Vehicle::Drive::Front
                                                                         : mge::Vehicle::Drive::Rear);
    for (std::size_t i = 0; i < 4; ++i) toC(car.wheels[i], out_wheels[i]);
}

mge_result mge_vehicle_set(mge_app* app, mge_entity entity, const mge_vehicle_desc* desc,
                           const mge_vehicle_wheel* wheels, size_t wheel_count) {
    if (!app || !app->world) return MGE_ERROR_INVALID_ARGUMENT;
    mge_vehicle_desc full;
    mge_vehicle_desc_default(&full);
    if (desc && !readStruct(*desc, full, "mge_vehicle_desc")) return MGE_ERROR_INVALID_ARGUMENT;
    mge::Registry& registry = app->world->registry();
    const mge::Entity e = mge::c_impl::toEngineEntity(entity);
    if (!registry.valid(e)) return MGE_ERROR_INVALID_HANDLE;
    if (!wheels) {
        mge::Vehicle* vehicle = registry.tryGet<mge::Vehicle>(e);
        if (!vehicle) {
            mge::c_impl::setLastError("mge_vehicle_set: a new vehicle needs wheels");
            return MGE_ERROR_NOT_FOUND;
        }
        setUp(*vehicle, full);
        return MGE_OK;
    }

    mge::Vehicle vehicle;
    setUp(vehicle, full);
    // An array of the caller's structs, which can be shorter or longer than ours
    const size_t stride = wheel_count > 0 ? wheels->struct_size : 0;
    for (size_t i = 0; i < wheel_count; ++i) {
        const char* bytes = reinterpret_cast<const char*>(wheels) + i * stride;
        size_t size = 0;
        std::memcpy(&size, bytes, sizeof(size));
        if (size < sizeof(size_t) || size != stride) {
            mge::c_impl::setLastError(
                "Invalid mge_vehicle_wheel.struct_size: set it to sizeof(mge_vehicle_wheel)");
            return MGE_ERROR_INVALID_ARGUMENT;
        }
        mge_vehicle_wheel source;
        mge_vehicle_wheel_default(&source);
        std::memcpy(&source, bytes, std::min(size, sizeof(source)));
        mge::VehicleWheel wheel;
        wheel.attach = {source.attach[0], source.attach[1], source.attach[2]};
        wheel.radius = source.radius;
        wheel.suspensionLength = source.suspension_length;
        wheel.length = source.suspension_length;
        wheel.steering = source.steering;
        wheel.driven = source.driven;
        wheel.handbrake = source.handbrake;
        wheel.grip = source.grip;
        vehicle.wheels.push_back(wheel);
    }
    registry.add<mge::Vehicle>(e, std::move(vehicle));
    return MGE_OK;
}

bool mge_vehicle_has(mge_app* app, mge_entity entity) {
    return vehicleOf(app, entity) != nullptr;
}

void mge_vehicle_remove(mge_app* app, mge_entity entity) {
    if (vehicleOf(app, entity)) {
        app->world->registry().remove<mge::Vehicle>(mge::c_impl::toEngineEntity(entity));
    }
}

mge_result mge_vehicle_set_input(mge_app* app, mge_entity entity, float throttle, float brake, float steer,
                                 float handbrake) {
    if (!app) return MGE_ERROR_INVALID_ARGUMENT;
    mge::Vehicle* vehicle = vehicleOf(app, entity);
    if (!vehicle) return MGE_ERROR_NOT_FOUND;
    vehicle->throttle = throttle;
    vehicle->brake = brake;
    vehicle->steer = steer;
    vehicle->handbrake = handbrake;
    return MGE_OK;
}

mge_result mge_vehicle_set_grip(mge_app* app, mge_entity entity, int32_t wheel, float grip) {
    if (!app || !(grip >= 0.0f)) return MGE_ERROR_INVALID_ARGUMENT;
    mge::Vehicle* vehicle = vehicleOf(app, entity);
    if (!vehicle) return MGE_ERROR_NOT_FOUND;
    if (wheel < -1 || wheel >= static_cast<int32_t>(vehicle->wheels.size())) {
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    for (std::size_t i = 0; i < vehicle->wheels.size(); ++i) {
        if (wheel == -1 || static_cast<std::size_t>(wheel) == i) vehicle->wheels[i].grip = grip;
    }
    return MGE_OK;
}

mge_result mge_vehicle_get_state(mge_app* app, mge_entity entity, mge_vehicle_state* out_state) {
    if (!app || !out_state || out_state->struct_size < sizeof(size_t)) return MGE_ERROR_INVALID_ARGUMENT;
    const mge::Vehicle* vehicle = vehicleOf(app, entity);
    if (!vehicle) return MGE_ERROR_NOT_FOUND;
    mge_vehicle_state full;
    std::memset(&full, 0, sizeof(full));
    full.speed = vehicle->speed;
    full.wheel_count = static_cast<int32_t>(vehicle->wheels.size());
    full.grounded_wheels = vehicle->groundedWheels;
    writeStruct(full, *out_state);
    return MGE_OK;
}

mge_result mge_vehicle_get_wheel(mge_app* app, mge_entity entity, int32_t wheel,
                                 mge_vehicle_wheel_state* out_state) {
    if (!app || !out_state || out_state->struct_size < sizeof(size_t)) return MGE_ERROR_INVALID_ARGUMENT;
    const mge::Vehicle* vehicle = vehicleOf(app, entity);
    const mge::Transform* transform =
        vehicle ? app->world->registry().tryGet<mge::Transform>(mge::c_impl::toEngineEntity(entity))
                : nullptr;
    if (!transform) return MGE_ERROR_NOT_FOUND;
    if (wheel < 0 || wheel >= static_cast<int32_t>(vehicle->wheels.size())) return MGE_ERROR_INVALID_ARGUMENT;
    const auto index = static_cast<std::size_t>(wheel);
    const mge::VehicleWheel& source = vehicle->wheels[index];
    const mge::WheelPose pose = mge::wheelPose(*vehicle, index, transform->position, transform->rotation);
    mge_vehicle_wheel_state full;
    std::memset(&full, 0, sizeof(full));
    store(pose.position, full.position);
    full.rotation[0] = pose.rotation.x;
    full.rotation[1] = pose.rotation.y;
    full.rotation[2] = pose.rotation.z;
    full.rotation[3] = pose.rotation.w;
    full.grounded = source.grounded;
    full.ground =
        source.ground == mge::kNullEntity ? MGE_NULL_ENTITY : mge::c_impl::fromEngineEntity(source.ground);
    store(source.contactPoint, full.contact_point);
    store(source.contactNormal, full.contact_normal);
    full.length = source.length;
    full.steer_angle = source.steerAngle;
    full.spin = source.spin;
    full.load = source.load;
    full.skid = source.skid;
    writeStruct(full, *out_state);
    return MGE_OK;
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)

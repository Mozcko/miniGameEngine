#include <mge/physics/PhysicsReflection.h>

#include <mge/physics/CharacterController.h>
#include <mge/physics/RigidBody.h>
#include <mge/physics/Vehicle.h>

#include <type_traits>

namespace mge {

    namespace {

        // Calls visit(name, member) for what a wheel keeps in a file
        template <typename Wheel, typename Visit> void eachWheelField(Wheel& wheel, Visit&& visit) {
            visit("attach", wheel.attach);
            visit("radius", wheel.radius);
            visit("suspensionLength", wheel.suspensionLength);
            visit("steering", wheel.steering);
            visit("driven", wheel.driven);
            visit("handbrake", wheel.handbrake);
            visit("grip", wheel.grip);
            visit("length", wheel.length);
            visit("steerAngle", wheel.steerAngle);
            visit("spin", wheel.spin);
            visit("spinAngle", wheel.spinAngle);
            visit("tireForce", wheel.tireForce);
            visit("skid", wheel.skid);
        }

    } // namespace

    template <> struct FieldCodec<VehicleWheel> {
        static json::Value toJson(const VehicleWheel& wheel, const SerialContext& context) {
            json::Value value = json::Value::Object{};
            eachWheelField(wheel, [&](const char* name, const auto& field) {
                value.object()[name] = FieldCodec<std::decay_t<decltype(field)>>::toJson(field, context);
            });
            return value;
        }
        static bool fromJson(const json::Value& value, VehicleWheel& wheel, const SerialContext& context) {
            if (!value.isObject()) {
                return false;
            }
            bool good = true;
            eachWheelField(wheel, [&](const char* name, auto& field) {
                const auto saved = value.asObject().find(name);
                if (saved != value.asObject().end()) {
                    using Codec = FieldCodec<std::decay_t<decltype(field)>>;
                    good = Codec::fromJson(saved->second, field, context) && good;
                }
            });
            return good;
        }
    };

    void registerPhysicsComponents(Reflection& reflection) {
        MGE_REFLECT(reflection, RigidBody, shape, halfExtents, radius, mass, restitution, friction,
                    gravityScale, linearDamping, velocity, previousPosition, rotates, height, angularDamping,
                    angularVelocity, previousRotation, canSleep);
        MGE_REFLECT(reflection, Vehicle, wheels, acceleration, topSpeed, reverseSpeed, braking, coasting,
                    tractionControl, antiLock, autoHold, maxSteer, steerSpeed, steerAssist,
                    suspensionFrequency, suspensionDamping, peakSlip, slideGrip)
            .field("stability", &Vehicle::stability)
            .field("downforce", &Vehicle::downforce);
        MGE_REFLECT(reflection, CharacterController, mode, enabled, halfExtents, eyeHeight, walkSpeed,
                    sprintMultiplier, flySpeed, flySprintMultiplier, jumpSpeed, gravity, maxFallSpeed,
                    stepHeight, acceleration, yaw, pitch, velocity);
    }

} // namespace mge

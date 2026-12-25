#include <mge/physics/PhysicsReflection.h>

#include <mge/physics/CharacterController.h>
#include <mge/physics/RigidBody.h>
#include <mge/physics/SoftBody.h>
#include <mge/physics/Vehicle.h>

#include <type_traits>

namespace mge {

    namespace {

        // Calls visit(name, member) for what they keep in a file
        template <typename Pin, typename Visit>
        std::enable_if_t<std::is_same_v<std::remove_const_t<Pin>, SoftPin>> eachField(Pin* pin,
                                                                                      Visit&& visit) {
            visit("particle", pin->particle);
            visit("entity", pin->entity);
            visit("offset", pin->offset);
        }
        template <typename Wheel, typename Visit>
        std::enable_if_t<std::is_same_v<std::remove_const_t<Wheel>, VehicleWheel>> eachField(Wheel* wheel,
                                                                                             Visit&& visit) {
            visit("attach", wheel->attach);
            visit("radius", wheel->radius);
            visit("suspensionLength", wheel->suspensionLength);
            visit("steering", wheel->steering);
            visit("driven", wheel->driven);
            visit("handbrake", wheel->handbrake);
            visit("grip", wheel->grip);
            visit("length", wheel->length);
            visit("steerAngle", wheel->steerAngle);
            visit("spin", wheel->spin);
            visit("spinAngle", wheel->spinAngle);
            visit("tireForce", wheel->tireForce);
            visit("skid", wheel->skid);
        }

        // An object with those fields. Those that are missing keep their value.
        template <typename T> struct ObjectCodec {
            static json::Value toJson(const T& object, const SerialContext& context) {
                json::Value value = json::Value::Object{};
                eachField(&object, [&](const char* name, const auto& field) {
                    value.object()[name] = FieldCodec<std::decay_t<decltype(field)>>::toJson(field, context);
                });
                return value;
            }
            static bool fromJson(const json::Value& value, T& object, const SerialContext& context) {
                if (!value.isObject()) {
                    return false;
                }
                bool good = true;
                eachField(&object, [&](const char* name, auto& field) {
                    const auto saved = value.asObject().find(name);
                    if (saved != value.asObject().end()) {
                        using Codec = FieldCodec<std::decay_t<decltype(field)>>;
                        good = Codec::fromJson(saved->second, field, context) && good;
                    }
                });
                return good;
            }
        };

    } // namespace

    template <> struct FieldCodec<SoftPin> : ObjectCodec<SoftPin> {};
    template <> struct FieldCodec<VehicleWheel> : ObjectCodec<VehicleWheel> {};

    void registerPhysicsComponents(Reflection& reflection) {
        MGE_REFLECT(reflection, RigidBody, shape, halfExtents, radius, mass, restitution, friction,
                    gravityScale, linearDamping, velocity, previousPosition, rotates, height, angularDamping,
                    angularVelocity, previousRotation, canSleep);
        MGE_REFLECT(reflection, Vehicle, wheels, acceleration, topSpeed, reverseSpeed, braking, coasting,
                    tractionControl, antiLock, autoHold, maxSteer, steerSpeed, steerAssist,
                    suspensionFrequency, suspensionDamping, peakSlip, slideGrip)
            .field("stability", &Vehicle::stability)
            .field("downforce", &Vehicle::downforce);
        MGE_REFLECT(reflection, SoftBody, columns, rows, spacing, radius, mass, friction, gravityScale,
                    damping, drag, stretch, shear, stiffness, pins, positions, velocities, canSleep);
        MGE_REFLECT(reflection, CharacterController, mode, enabled, halfExtents, eyeHeight, walkSpeed,
                    sprintMultiplier, flySpeed, flySprintMultiplier, jumpSpeed, gravity, maxFallSpeed,
                    stepHeight, acceleration, yaw, pitch, velocity);
    }

} // namespace mge

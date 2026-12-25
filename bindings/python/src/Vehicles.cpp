// Cars and other vehicles with wheels for Python (#511, headless), mirroring the C API's vehicle functions
#include "Common.h"
#include "Ecs.h"

#include <mge/physics/Vehicle.h>

#include <cstddef>
#include <optional>
#include <vector>

namespace mge::python {

    namespace nb = nanobind;

    namespace {
        mge::VehicleWheel& wheelAt(mge::Vehicle& vehicle, std::size_t index) {
            if (index >= vehicle.wheels.size()) throw nb::index_error("Vehicle: no such wheel");
            return vehicle.wheels[index];
        }

        void setGrip(mge::Vehicle& vehicle, float grip, std::optional<std::size_t> wheel) {
            if (wheel) {
                wheelAt(vehicle, *wheel).grip = grip;
                return;
            }
            for (mge::VehicleWheel& each : vehicle.wheels) {
                each.grip = grip;
            }
        }

        void initWheel(nb::module_& m) {
            using Wheel = mge::VehicleWheel;
            nb::class_<Wheel>(m, "VehicleWheel")
                .def(nb::init<>())
                .def_rw("attach", &Wheel::attach,
                        "Where its center is with the spring fully compressed, in the space of the body "
                        "(-z is forward).")
                .def_rw("radius", &Wheel::radius)
                .def_rw("suspension_length", &Wheel::suspensionLength, "Travel of the center below attach.")
                .def_rw("steering", &Wheel::steering,
                        "Share of the steering angle: 1 = front wheels, -0.3 = rear.")
                .def_rw("driven", &Wheel::driven, "The engine moves it.")
                .def_rw("handbrake", &Wheel::handbrake, "The handbrake locks it.")
                .def_rw("grip", &Wheel::grip, "Force that it stands, in times its load.")
                .def_ro("grounded", &Wheel::grounded)
                .def_prop_ro(
                    "ground",
                    [](const Wheel& wheel) -> std::optional<PyEntity> {
                        if (wheel.ground.isNull()) return std::nullopt;
                        return PyEntity(wheel.ground);
                    },
                    "The body under it; None = voxels, or nothing.")
                .def_ro("contact_point", &Wheel::contactPoint)
                .def_ro("contact_normal", &Wheel::contactNormal)
                .def_ro("length", &Wheel::length, "Of the spring.")
                .def_ro("steer_angle", &Wheel::steerAngle, "Radians, right is positive.")
                .def_ro("spin", &Wheel::spin, "rad/s, forward is positive.")
                .def_ro("load", &Wheel::load, "N.")
                .def_ro("skid", &Wheel::skid, "m/s at which the tire slides: marks, smoke, sound.");
        }
    } // namespace

    void initVehicles(nb::module_& m) {
        initWheel(m);

        using Vehicle = mge::Vehicle;
        nb::enum_<Vehicle::Drive>(m, "VehicleDrive")
            .value("REAR", Vehicle::Drive::Rear)
            .value("FRONT", Vehicle::Drive::Front)
            .value("ALL", Vehicle::Drive::All);

        nb::class_<Vehicle>(m, "Vehicle",
                            "Component next to a Transform and a RigidBody that rotates: PhysicsWorld.step "
                            "drives it.")
            .def(nb::init<>())
            .def_static("car", &Vehicle::car, nb::arg("track"), nb::arg("wheelbase"), nb::arg("height"),
                        nb::arg("wheel_radius"), nb::arg("drive") = Vehicle::Drive::Rear,
                        "Four wheels: track between left and right, wheelbase between front and rear, "
                        "attached at height over the center of the body. Front left, front right, rear left, "
                        "rear right; the front ones steer.")
            .def_prop_rw(
                "wheels", [](const Vehicle& v) { return v.wheels; },
                [](Vehicle& v, const std::vector<mge::VehicleWheel>& wheels) { v.wheels = wheels; },
                "Copies of them: to change one, assign the list again. While it drives, see set_grip.")
            .def("set_grip", &setGrip, nb::arg("grip"), nb::arg("wheel") = nb::none(),
                 "What a wheel (None = all) drives on: 1.2 asphalt, 0.6 grass, 0.15 ice.")
            .def(
                "wheel_pose",
                [](Vehicle& v, std::size_t wheel, const mge::Transform& transform) {
                    wheelAt(v, wheel);
                    const mge::WheelPose pose =
                        mge::wheelPose(v, wheel, transform.position, transform.rotation);
                    mge::Transform result;
                    result.position = pose.position;
                    result.rotation = pose.rotation;
                    return result;
                },
                nb::arg("wheel"), nb::arg("transform"),
                "Where a wheel is in the world for a body at transform: it turns around its local x axis.")
            .def_rw("throttle", &Vehicle::throttle, "-1..1; against the movement it brakes first.")
            .def_rw("brake", &Vehicle::brake, "0..1.")
            .def_rw("steer", &Vehicle::steer, "-1..1, right is positive.")
            .def_rw("handbrake", &Vehicle::handbrake, "0..1.")
            .def_rw("acceleration", &Vehicle::acceleration,
                    "m/s² from standstill; less and less up to top_speed.")
            .def_rw("top_speed", &Vehicle::topSpeed, "m/s.")
            .def_rw("reverse_speed", &Vehicle::reverseSpeed, "m/s.")
            .def_rw("braking", &Vehicle::braking, "m/s².")
            .def_rw("coasting", &Vehicle::coasting, "m/s² that it loses without throttle.")
            .def_rw("traction_control", &Vehicle::tractionControl,
                    "The engine doesn't make the wheels slide.")
            .def_rw("anti_lock", &Vehicle::antiLock, "Neither do the brakes.")
            .def_rw("auto_hold", &Vehicle::autoHold, "Without throttle, it brakes when it's almost stopped.")
            .def_rw("max_steer", &Vehicle::maxSteer, "Radians.")
            .def_rw("steer_speed", &Vehicle::steerSpeed, "Radians per second.")
            .def_rw("steer_assist", &Vehicle::steerAssist,
                    "At speed, turns the wheels no more than the grip can use.")
            .def_rw("suspension_frequency", &Vehicle::suspensionFrequency, "Hz: 1.5 is soft, 4 hard.")
            .def_rw("suspension_damping", &Vehicle::suspensionDamping, "1 = doesn't bounce.")
            .def_rw("peak_slip", &Vehicle::peakSlip, "More = lazier tires.")
            .def_rw("slide_grip", &Vehicle::slideGrip,
                    "Share of the grip left when a tire slides: less = drifts more.")
            .def_rw("stability", &Vehicle::stability, "0 = may tip over, 1 = never.")
            .def_rw("downforce", &Vehicle::downforce, "Extra weight at top speed, in times its own.")
            .def_ro("speed", &Vehicle::speed, "m/s forward.")
            .def_ro("grounded_wheels", &Vehicle::groundedWheels);
    }

} // namespace mge::python

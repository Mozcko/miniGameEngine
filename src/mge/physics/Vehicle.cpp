#include <mge/physics/Vehicle.h>

namespace mge {

    Vehicle Vehicle::car(float track, float wheelbase, float height, float wheelRadius, Drive drive) {
        Vehicle vehicle;
        vehicle.wheels.resize(4);
        for (std::size_t i = 0; i < 4; ++i) {
            VehicleWheel& wheel = vehicle.wheels[i];
            const bool front = i < 2;
            wheel.attach = glm::vec3(i % 2 == 0 ? -track * 0.5f : track * 0.5f, height,
                                     front ? -wheelbase * 0.5f : wheelbase * 0.5f);
            wheel.radius = wheelRadius;
            wheel.steering = front ? 1.0f : 0.0f;
            wheel.driven = drive == Drive::All || (drive == Drive::Front) == front;
            wheel.handbrake = !front;
            wheel.grip *= front ? 1.0f : 1.15f;
            wheel.length = wheel.suspensionLength;
        }
        return vehicle;
    }

    WheelPose wheelPose(const Vehicle& vehicle, std::size_t index, const glm::vec3& position,
                        const glm::quat& rotation) {
        WheelPose pose{position, rotation};
        if (index < vehicle.wheels.size()) {
            const VehicleWheel& wheel = vehicle.wheels[index];
            pose.position += rotation * (wheel.attach - glm::vec3(0.0f, wheel.length, 0.0f));
            pose.rotation = rotation * glm::angleAxis(-wheel.steerAngle, glm::vec3(0.0f, 1.0f, 0.0f)) *
                            glm::angleAxis(-wheel.spinAngle, glm::vec3(1.0f, 0.0f, 0.0f));
        }
        return pose;
    }

} // namespace mge

#include <mge/physics/Rebase.h>

#include <mge/physics/CapsuleCharacterController.h>
#include <mge/physics/CharacterController.h>
#include <mge/physics/RigidBody.h>
#include <mge/physics/SoftBody.h>
#include <mge/physics/Vehicle.h>

namespace mge {

    void rebasePhysics(Registry& registry, const glm::vec3& shift) {
        registry.each<CharacterController>(
            [&](Entity, CharacterController& c) { c.previousPosition -= shift; });
        registry.each<CapsuleCharacterController>(
            [&](Entity, CapsuleCharacterController& c) { c.previousPosition -= shift; });
        registry.each<RigidBody>([&](Entity, RigidBody& b) { b.previousPosition -= shift; });
        registry.each<SoftBody>([&](Entity, SoftBody& s) { s.shift(-shift); });
        registry.each<Vehicle>([&](Entity, Vehicle& v) {
            for (VehicleWheel& wheel : v.wheels) {
                wheel.contactPoint -= shift;
            }
        });
    }

} // namespace mge

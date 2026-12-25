#include <mge/physics/PhysicsReflection.h>

#include <mge/physics/CharacterController.h>
#include <mge/physics/RigidBody.h>

namespace mge {

    void registerPhysicsComponents(Reflection& reflection) {
        MGE_REFLECT(reflection, RigidBody, shape, halfExtents, radius, mass, restitution, friction,
                    gravityScale, linearDamping, velocity, previousPosition, rotates, height, angularDamping,
                    angularVelocity, previousRotation, canSleep);
        MGE_REFLECT(reflection, CharacterController, mode, enabled, halfExtents, eyeHeight, walkSpeed,
                    sprintMultiplier, flySpeed, flySprintMultiplier, jumpSpeed, gravity, maxFallSpeed,
                    stepHeight, acceleration, yaw, pitch, velocity);
    }

} // namespace mge

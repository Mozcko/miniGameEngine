#pragma once

#include <mge/core/serial/Reflection.h>

// Reflection of mge_physics components for scenes and saves (#208): RigidBody (shape, size, material,
// velocity) and CharacterController (mode, movement tuning, look angles, velocity). Per-frame input and
// derived state (grounded) are not saved.
namespace mge {

    void registerPhysicsComponents(Reflection& reflection);

} // namespace mge

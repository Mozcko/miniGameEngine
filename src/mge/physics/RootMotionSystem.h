#pragma once

#include <mge/core/anim/RootMotion.h>
#include <mge/core/ecs/World.h>

namespace mge {

    // Registers the Fixed-phase root motion system (#371): for every entity with Animator + RootMotion,
    // extracts the step's root motion (accumulateRootMotion) and feeds it to its CharacterController or
    // CapsuleCharacterController as CharacterInput::rootMotion, so collisions still apply. The model is
    // assumed to face +Z: the motion is turned to the controller's yaw. TranslationAndRotation also turns the
    // controller. Order in the Fixed phase: addAnimatorSystem, then this, then the character system.
    void addRootMotionSystem(World& world);

} // namespace mge

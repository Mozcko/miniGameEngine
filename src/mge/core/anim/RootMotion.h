#pragma once

#include <mge/core/anim/AnimationClip.h>
#include <mge/core/anim/Animator.h>

#include <vector>

#include <glm/glm.hpp>

// Root motion (#371): the movement an animation's root joint makes, taken out of the clip and applied to the
// character, so feet don't slide. Headless; addRootMotionSystem (mge_physics, RootMotionSystem.h) feeds it to
// character controllers.
namespace mge {

    enum class RootMotionMode {
        Off,
        Translation,           // Horizontal movement only
        TranslationAndRotation // Also turns the character by the root's yaw
    };

    // ECS component next to an Animator: extracts layer 0's root motion every fixed step
    struct RootMotion {
        RootMotionMode mode = RootMotionMode::Translation;
        int joint = 0; // The root joint whose channels carry the motion
        const std::vector<AnimationClip>* clips =
            nullptr;        // Indexed by AnimatorState::clip; must outlive this
        float scale = 1.0f; // Model units → world units

        // --- Written by accumulateRootMotion ---
        glm::vec3 delta{0.0f}; // Model-space translation during the last step
        float deltaYaw = 0.0f; // Radians about +Y during the last step (counter-clockwise seen from above)
        int lastState = -1;    // Layer 0 state and time at the previous call
        float lastTime = 0.0f;
    };

    // Sets rootMotion.delta / deltaYaw to what the animator's layer 0 moved the root joint since the previous
    // call (call once per fixed step, after Animator::update). The current state's clip counts; during a
    // crossfade the fading-out state's motion is blended in by 1 - weight. A state change restarts from the
    // new state's start.
    void accumulateRootMotion(RootMotion& rootMotion, const Animator& animator);

} // namespace mge

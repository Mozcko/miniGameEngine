#pragma once

#include <mge/core/Json.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/serial/Reflection.h>
#include <mge/voxel/Block.h>
#include <mge/voxel/BlockEdits.h>

#include <cstdint>
#include <string>
#include <vector>

// Sandbox save games (#208): the player (Transform + CharacterController), thrown bodies (Transform +
// RigidBody), the block edits as chunk deltas, the time of day and the hotbar slot, in one JSON value stored
// with mge::writeSaveFile. Headless: the app only moves data in and out.
namespace sandbox {

    inline constexpr int kSaveVersion = 1;

    // Core + physics components
    mge::Reflection sandboxReflection();

    struct SandboxSnapshot {
        std::uint32_t seed = 0;
        float hour = 9.0f;
        int selectedSlot = 0;
    };

    mge::json::Value saveSandbox(mge::Registry& registry, const mge::Reflection& reflection,
                                 const mge::BlockRegistry& blocks, const mge::BlockEdits& edits,
                                 mge::Entity player, const std::vector<mge::Entity>& bodies,
                                 const SandboxSnapshot& snapshot);

    struct SandboxLoadResult {
        bool ok = false;
        std::string error;
        SandboxSnapshot snapshot;
        std::vector<mge::Entity> bodies; // Created by the load
        std::vector<std::string> warnings;
    };
    // Restores the player in place, creates the saved bodies and replaces `edits`. The caller destroys its
    // current bodies first and then regenerates the loaded chunks (edits.regenerateLoaded). A save of another
    // world seed is rejected.
    SandboxLoadResult loadSandbox(mge::Registry& registry, const mge::Reflection& reflection,
                                  const mge::BlockRegistry& blocks, mge::BlockEdits& edits,
                                  mge::Entity player, const mge::json::Value& save,
                                  std::uint32_t expectedSeed);

} // namespace sandbox

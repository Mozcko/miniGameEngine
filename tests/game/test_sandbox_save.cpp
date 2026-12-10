// Sandbox save games (#208): player, thrown bodies and block edits survive a save file round-trip; edits made
// after the save are reverted by loading it
#include <doctest/doctest.h>
#include <game/SandboxBlocks.h>
#include <game/SandboxSave.h>
#include <game/SandboxTerrain.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/serial/SaveFile.h>
#include <mge/physics/CharacterController.h>
#include <mge/physics/RigidBody.h>
#include <mge/voxel/VoxelWorld.h>

#include <chrono>
#include <filesystem>
#include <memory>

using namespace mge;

namespace {
    struct SandboxFixture {
        BlockRegistry blocks;
        sandbox::SandboxBlocks ids = sandbox::registerSandboxBlocks(blocks);
        std::unique_ptr<VoxelWorld> world;
        BlockEdits edits;
        Registry registry;
        Entity player;
        std::vector<Entity> bodies;

        explicit SandboxFixture(std::uint32_t seed = 1337) {
            sandbox::TerrainSettings settings;
            settings.seed = seed;
            world = std::make_unique<VoxelWorld>(blocks,
                                                 std::make_unique<sandbox::SandboxTerrain>(ids, settings));
            for (int x = -1; x <= 1; ++x)
                for (int y = 0; y < 4; ++y)
                    for (int z = -1; z <= 1; ++z) world->loadChunk({x, y, z});
            player = registry.create();
            registry.add<Transform>(player);
            registry.add<CharacterController>(player);
        }
        void edit(const glm::ivec3& block, BlockId id) {
            REQUIRE(world->setBlock(block, id));
            edits.record(block, id);
        }
    };
} // namespace

TEST_CASE("Sandbox save: player, bodies and block edits round-trip through a save file") {
    const Reflection reflection = sandbox::sandboxReflection();
    SandboxFixture game;
    game.registry.get<Transform>(game.player).position = {12.5f, 40.0f, -3.25f};
    auto& controller = game.registry.get<CharacterController>(game.player);
    controller.yaw = 33.0f;
    controller.pitch = -12.0f;
    controller.mode = CharacterMode::Fly;
    for (int i = 0; i < 2; ++i) {
        const Entity body = game.registry.create();
        game.registry.add<Transform>(body).position = {float(i), 50.0f, 2.0f};
        RigidBody rb;
        rb.halfExtents = glm::vec3(0.25f);
        rb.velocity = {0.0f, -3.0f, float(i)};
        rb.restitution = 0.4f;
        game.registry.add<RigidBody>(body, rb);
        game.bodies.push_back(body);
    }
    game.edit({3, 20, 4}, game.ids.brick);
    game.edit({-5, 18, 7}, game.ids.glass);
    game.edit({0, 1, 0}, kAir); // A broken block

    const auto path = std::filesystem::temp_directory_path() /
                      ("mge_sandbox_" +
                       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".sav");
    const sandbox::SandboxSnapshot snapshot{1337, 21.5f, 4};
    REQUIRE(writeSaveFile(path,
                          sandbox::saveSandbox(game.registry, reflection, game.blocks, game.edits,
                                               game.player, game.bodies, snapshot),
                          sandbox::kSaveVersion));

    // A fresh game of the same world
    SandboxFixture restored;
    const SaveReadResult read = readSaveFile(path, sandbox::kSaveVersion);
    REQUIRE(read);
    const sandbox::SandboxLoadResult loaded = sandbox::loadSandbox(
        restored.registry, reflection, restored.blocks, restored.edits, restored.player, *read.data, 1337);
    REQUIRE_MESSAGE(loaded.ok, loaded.error);
    CHECK(loaded.warnings.empty());
    CHECK(loaded.snapshot.hour == doctest::Approx(21.5f));
    CHECK(loaded.snapshot.selectedSlot == 4);

    CHECK(restored.registry.get<Transform>(restored.player).position == glm::vec3(12.5f, 40.0f, -3.25f));
    const auto& rc = restored.registry.get<CharacterController>(restored.player);
    CHECK(rc.yaw == 33.0f);
    CHECK(rc.pitch == -12.0f);
    CHECK(rc.mode == CharacterMode::Fly);

    REQUIRE(loaded.bodies.size() == 2);
    const auto& body = restored.registry.get<RigidBody>(loaded.bodies[1]);
    CHECK(body.velocity == glm::vec3(0.0f, -3.0f, 1.0f));
    CHECK(body.halfExtents == glm::vec3(0.25f));
    CHECK(restored.registry.get<Transform>(loaded.bodies[1]).position == glm::vec3(1.0f, 50.0f, 2.0f));

    CHECK(restored.edits.size() == 3);
    CHECK(restored.world->getBlock({3, 20, 4}) != game.ids.brick); // Not applied yet
    CHECK(restored.edits.regenerateLoaded(*restored.world) > 0);
    CHECK(restored.world->getBlock({3, 20, 4}) == game.ids.brick);
    CHECK(restored.world->getBlock({-5, 18, 7}) == game.ids.glass);
    CHECK(restored.world->getBlock({0, 1, 0}) == kAir);

    // Edits survive unloading: a regenerated chunk gets them back
    restored.world->unloadChunk(chunkOf({3, 20, 4}));
    ChunkData data;
    restored.world->generator()->generate(chunkOf({3, 20, 4}), data);
    restored.edits.apply(chunkOf({3, 20, 4}), data);
    CHECK(data.get(localOf({3, 20, 4})) == game.ids.brick);
    std::filesystem::remove(path);
}

TEST_CASE("Sandbox save: loading reverts newer edits and rejects another world") {
    const Reflection reflection = sandbox::sandboxReflection();
    SandboxFixture game;
    game.edit({1, 22, 1}, game.ids.planks);
    const json::Value save = sandbox::saveSandbox(game.registry, reflection, game.blocks, game.edits,
                                                  game.player, {}, {1337, 9.0f, 0});
    const BlockId original = [&] {
        ChunkData fresh;
        game.world->generator()->generate(chunkOf({2, 25, 2}), fresh);
        return fresh.get(localOf({2, 25, 2}));
    }();
    game.edit({2, 25, 2}, game.ids.tnt); // After the save

    const sandbox::SandboxLoadResult loaded =
        sandbox::loadSandbox(game.registry, reflection, game.blocks, game.edits, game.player, save, 1337);
    REQUIRE(loaded.ok);
    CHECK(loaded.bodies.empty());
    game.edits.regenerateLoaded(*game.world);
    CHECK(game.world->getBlock({2, 25, 2}) == original);
    CHECK(game.world->getBlock({1, 22, 1}) == game.ids.planks);
    CHECK(game.world->isDirty(chunkOf({2, 25, 2})));

    const sandbox::SandboxLoadResult other =
        sandbox::loadSandbox(game.registry, reflection, game.blocks, game.edits, game.player, save, 42);
    CHECK_FALSE(other.ok);
    CHECK(other.error.find("another world") != std::string::npos);
    CHECK_FALSE(sandbox::loadSandbox(game.registry, reflection, game.blocks, game.edits, game.player,
                                     json::Value(1.0), 1337)
                    .ok);

    // Edits by block name: a block type the game no longer has is skipped
    json::Value renamed = save;
    renamed.object()["edits"].object()["palette"].array()[0] = "unobtainium";
    const sandbox::SandboxLoadResult skipped =
        sandbox::loadSandbox(game.registry, reflection, game.blocks, game.edits, game.player, renamed, 1337);
    REQUIRE(skipped.ok);
    CHECK(skipped.warnings.size() == 1);
    CHECK(game.edits.empty());
}

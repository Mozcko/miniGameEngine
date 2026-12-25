#include "VoxelTestWorld.h"

#include <doctest/doctest.h>
#include <mge/core/Random.h>

#include <algorithm>
#include <map>
#include <memory>
#include <vector>

using namespace mge;
using mge_test::FlatGenerator;
using mge_test::TestBlocks;

TEST_CASE("VoxelWorld: unloaded chunks are air, loadChunk generates only once") {
    TestBlocks b;
    VoxelWorld world(b.registry, std::make_unique<FlatGenerator>(b.stone, 4));
    CHECK(world.getBlock(0, 0, 0) == kAir);
    CHECK_FALSE(world.isLoaded({0, 0, 0}));

    ChunkData& chunk = world.loadChunk({0, 0, 0});
    CHECK(world.isLoaded({0, 0, 0}));
    CHECK(world.chunkCount() == 1);
    CHECK(world.getBlock(0, 3, 0) == b.stone);
    CHECK(world.getBlock(0, 4, 0) == kAir);

    chunk.set(0, 0, 0, b.glass);
    world.loadChunk({0, 0, 0}); // Already exists: not regenerated
    CHECK(world.getBlock(0, 0, 0) == b.glass);

    world.unloadChunk({0, 0, 0});
    CHECK(world.getBlock(0, 3, 0) == kAir);
    CHECK(world.chunkCount() == 0);
}

TEST_CASE("VoxelWorld: get/set across chunks, including negative and vertical coordinates") {
    TestBlocks b;
    VoxelWorld world(b.registry);
    for (int x = -1; x <= 0; x++)
        for (int y = -1; y <= 1; y++)
            for (int z = -1; z <= 0; z++) world.loadChunk({x, y, z});

    const glm::ivec3 points[] = {{-1, -1, -1}, {0, 0, 0}, {-16, 17, -5}, {15, -16, 0}, {-7, 31, -16}};
    for (const glm::ivec3& p : points) {
        CAPTURE(p.x);
        CAPTURE(p.y);
        CAPTURE(p.z);
        CHECK(world.setBlock(p, b.stone));
        CHECK(world.getBlock(p) == b.stone);
        CHECK(world.chunk(chunkOf(p))->get(localOf(p)) == b.stone);
    }
    CHECK(world.isSolid({0, 0, 0}));
    CHECK_FALSE(world.isSolid({1, 0, 0}));
    CHECK_FALSE(world.setBlock({100, 0, 0}, b.stone)); // Unloaded chunk
}

TEST_CASE("VoxelWorld: dirty flags and propagation to border neighbor") {
    TestBlocks b;
    VoxelWorld world(b.registry);
    for (int x = -1; x <= 1; x++) world.loadChunk({x, 0, 0});
    CHECK(world.dirtyChunks().size() == 3); // Newly loaded: dirty
    for (const ChunkCoord& c : world.loadedChunks()) world.clearDirty(c);
    world.loadChunk({2, 0, 0}); // Loading a chunk marks its loaded face neighbors dirty
    CHECK(world.isDirty({2, 0, 0}));
    CHECK(world.isDirty({1, 0, 0}));
    CHECK_FALSE(world.isDirty({0, 0, 0}));
    world.unloadChunk({2, 0, 0});
    for (const ChunkCoord& c : world.loadedChunks()) world.clearDirty(c);
    CHECK(world.dirtyChunks().empty());

    world.setBlock({5, 5, 5}, b.stone); // Interior
    CHECK(world.isDirty({0, 0, 0}));
    CHECK_FALSE(world.isDirty({-1, 0, 0}));
    CHECK_FALSE(world.isDirty({1, 0, 0}));
    world.clearDirty({0, 0, 0});

    world.setBlock({0, 5, 5}, b.stone); // -X border: also dirties the chunk to the left
    CHECK(world.isDirty({0, 0, 0}));
    CHECK(world.isDirty({-1, 0, 0}));
    CHECK_FALSE(world.isDirty({1, 0, 0}));
    for (const ChunkCoord& c : world.loadedChunks()) world.clearDirty(c);

    world.setBlock({15, 0, 15}, b.stone); // +X border (+Y and +Z unloaded: ignored)
    const auto dirty = world.dirtyChunks();
    CHECK(dirty.size() == 2);
    CHECK(std::find(dirty.begin(), dirty.end(), ChunkCoord{1, 0, 0}) != dirty.end());

    world.markDirty({50, 0, 0}); // Unloaded: does nothing
    CHECK_FALSE(world.isDirty({50, 0, 0}));
}

TEST_CASE("VoxelWorld: the dirty chunks and the revision are right after any sequence of changes (#503)") {
    TestBlocks b;
    VoxelWorld world(b.registry);
    std::map<ChunkCoord, bool> expected; // The loaded ones: are they dirty?
    std::uint64_t revision = world.revision();
    const auto mark = [&](const ChunkCoord& c) {
        const auto it = expected.find(c);
        if (it != expected.end()) it->second = true;
    };
    const glm::ivec3 sides[] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};

    Pcg32 rng(503);
    for (int i = 0; i < 20000; i++) {
        const glm::ivec3 block(int(rng.nextBounded(64)) - 32, int(rng.nextBounded(32)) - 16,
                               int(rng.nextBounded(64)) - 32);
        const ChunkCoord c = chunkOf(block);
        const bool loaded = expected.count(c) != 0;
        switch (rng.nextBounded(6)) {
        case 0:
            world.loadChunk(c);
            if (loaded) break;
            revision++;
            expected[c] = true;
            for (const glm::ivec3& side : sides) mark({c.x + side.x, c.y + side.y, c.z + side.z});
            break;
        case 1:
            world.unloadChunk(c);
            if (loaded) revision++;
            expected.erase(c);
            break;
        case 2:
            world.setBlock(block, b.stone);
            if (!loaded) break;
            for (const glm::ivec3& side : sides) mark(chunkOf(block + side));
            mark(c);
            break;
        case 3:
            world.markDirty(c);
            mark(c);
            break;
        default:
            world.clearDirty(c);
            if (loaded) expected[c] = false;
        }

        std::vector<ChunkCoord> dirty = world.dirtyChunks();
        std::sort(dirty.begin(), dirty.end());
        std::vector<ChunkCoord> expectedDirty;
        for (const auto& [coord, isDirty] : expected) {
            if (isDirty) expectedDirty.push_back(coord);
        }
        REQUIRE(dirty == expectedDirty);
        REQUIRE(world.isDirty(c) == (expected.count(c) != 0 && expected[c]));
        REQUIRE(world.revision() == revision);
    }
}

TEST_CASE("VoxelWorld: generator is deterministic and independent of load order") {
    TestBlocks b;
    VoxelWorld a(b.registry, std::make_unique<FlatGenerator>(b.stone, 20));
    VoxelWorld c(b.registry, std::make_unique<FlatGenerator>(b.stone, 20));
    a.loadChunk({0, 0, 0});
    a.loadChunk({0, 1, 0});
    c.loadChunk({0, 1, 0});
    c.loadChunk({0, 0, 0});
    CHECK(a.chunk({0, 0, 0})->blocks() == c.chunk({0, 0, 0})->blocks());
    CHECK(a.chunk({0, 1, 0})->blocks() == c.chunk({0, 1, 0})->blocks());
    CHECK(a.getBlock(0, 19, 0) == b.stone);
    CHECK(a.getBlock(0, 20, 0) == kAir);
}

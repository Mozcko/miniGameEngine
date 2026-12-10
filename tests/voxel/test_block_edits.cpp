// BlockEdits (#208): player edits per chunk, re-applied to generated data and saved by block name
#include <doctest/doctest.h>
#include <mge/voxel/BlockEdits.h>
#include <mge/voxel/VoxelWorld.h>

using namespace mge;

TEST_CASE("BlockEdits: last write wins, apply to generated chunks, round-trip by block name") {
    BlockRegistry registry;
    BlockDesc stoneDesc;
    stoneDesc.name = "stone";
    BlockDesc woodDesc;
    woodDesc.name = "wood";
    const BlockId stone = registry.add(stoneDesc);
    const BlockId wood = registry.add(woodDesc);

    BlockEdits edits;
    edits.record({1, 2, 3}, stone);
    edits.record({1, 2, 3}, wood);     // Same block: replaced
    edits.record({-1, -1, -1}, stone); // Another chunk (negative coordinates)
    edits.record({17, 0, 0}, kAir);
    CHECK(edits.size() == 3);
    CHECK(edits.chunkCount() == 3);

    ChunkData data;
    data.fill(stone);
    edits.apply({0, 0, 0}, data);
    CHECK(data.get(1, 2, 3) == wood);
    CHECK(data.get(0, 0, 0) == stone);
    ChunkData negative;
    edits.apply({-1, -1, -1}, negative);
    CHECK(negative.get(15, 15, 15) == stone);

    VoxelWorld world(registry);
    world.loadChunk({1, 0, 0});
    world.setBlock({17, 0, 0}, stone);
    CHECK(edits.applyToWorld(world) == 1); // Only the loaded chunk
    CHECK(world.getBlock({17, 0, 0}) == kAir);

    const json::Value saved = edits.toJson(registry);
    CHECK(saved["palette"].size() == 3); // wood, stone, air (in use)
    BlockEdits loaded;
    REQUIRE(loaded.fromJson(saved, registry));
    CHECK(loaded.size() == 3);
    ChunkData again;
    loaded.apply({0, 0, 0}, again);
    CHECK(again.get(1, 2, 3) == wood);

    // IDs change between game versions: names keep edits right
    BlockRegistry reordered;
    BlockDesc extra;
    extra.name = "glass";
    reordered.add(extra);
    reordered.add(woodDesc);
    reordered.add(stoneDesc);
    BlockEdits remapped;
    REQUIRE(remapped.fromJson(saved, reordered));
    ChunkData third;
    remapped.apply({0, 0, 0}, third);
    CHECK(third.get(1, 2, 3) == *reordered.find("wood"));

    // Malformed data is rejected and leaves the edits untouched
    json::Value bad = saved;
    bad.object()["chunks"].array()[0].object()["blocks"].array()[0] =
        json::Value::Array{json::Value(99999), json::Value(0)};
    CHECK_FALSE(loaded.fromJson(bad, registry));
    CHECK(loaded.size() == 3);
    CHECK_FALSE(loaded.fromJson(json::Value(1.0), registry));
}

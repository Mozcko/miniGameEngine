// The bit-based mesher (#499) against a simple one that goes block by block, as it was before: the meshes
// have to be the very same, down to the order of the quads.
#include "VoxelTestWorld.h"

#include <doctest/doctest.h>
#include <mge/core/Random.h>
#include <mge/voxel/ChunkMesher.h>
#include <mge/voxel/detail/MesherCommon.h>

#include <algorithm>
#include <array>
#include <memory>
#include <vector>

using namespace mge;
using mge_test::TestBlocks;

namespace {

    class SimpleMesher {
    public:
        SimpleMesher(const ChunkSnapshot& snapshot, const BlockRegistry& registry,
                     const ChunkMeshOptions& options)
            : m_registry(registry), m_snapshot(snapshot), m_options(options) {}

        ChunkMesh build() {
            for (int f = 0; f < kBlockFaceCount; f++) buildFace(f);
            return std::move(m_result);
        }

    private:
        struct MaskCell {
            BlockId id = kAir;
            int ao = 0;
            bool operator==(const MaskCell& o) const { return id == o.id && ao == o.ao; }
        };

        bool occludes(const glm::ivec3& local) const {
            const BlockDesc& d = m_registry.get(m_snapshot.get(local));
            return d.opaque && d.shape == BlockShape::Cube;
        }

        MeshData& meshFor(const BlockDesc& desc) {
            switch (desc.renderLayer()) {
            case RenderLayer::Opaque: return m_result.opaque;
            case RenderLayer::Cutout: return m_result.cutout;
            case RenderLayer::Translucent: break;
            }
            return m_result.transparent;
        }
        std::vector<glm::vec3>* centroidsFor(const BlockDesc& desc) {
            return desc.renderLayer() == RenderLayer::Translucent ? &m_result.transparentFaceCentroids
                                                                  : nullptr;
        }

        void buildFace(int faceIndex) {
            const detail::FaceDef& face = detail::kFaces[faceIndex];
            const int u = (face.axis + 1) % 3;
            const int v = (face.axis + 2) % 3;
            std::array<MaskCell, kChunkSize * kChunkSize> mask;
            for (int slice = 0; slice < kChunkSize; slice++) {
                mask.fill(MaskCell{});
                for (int j = 0; j < kChunkSize; j++) {
                    for (int i = 0; i < kChunkSize; i++) {
                        glm::ivec3 pos(0);
                        pos[face.axis] = slice;
                        pos[u] = i;
                        pos[v] = j;
                        const BlockId id = m_snapshot.get(pos);
                        const BlockDesc& desc = m_registry.get(id);
                        if (desc.shape == BlockShape::Cross && faceIndex == 0) emitCross(desc, pos);
                        if (desc.shape != BlockShape::Cube) continue;
                        if (!detail::isFaceVisible(id, m_snapshot.get(pos + face.offset), m_registry))
                            continue;
                        const detail::AoValues ao =
                            detail::computeAo(pos, face, m_options.ambientOcclusion,
                                              [this](const glm::ivec3& p) { return occludes(p); });
                        const bool even = ao[0] == ao[1] && ao[1] == ao[2] && ao[2] == ao[3];
                        if (m_options.greedy && !desc.textured() && even) {
                            mask[static_cast<std::size_t>(j * kChunkSize + i)] = {id, ao[0]};
                        } else {
                            detail::emitQuad(meshFor(desc), desc, face, faceIndex, glm::vec3(pos),
                                             glm::vec3(1.0f), ao, m_options, centroidsFor(desc));
                        }
                    }
                }
                mergeMask(mask, [&](const MaskCell& cell, int i, int j, int width, int height) {
                    glm::vec3 pos(0.0f), size(1.0f);
                    pos[face.axis] = static_cast<float>(slice);
                    pos[u] = static_cast<float>(i);
                    pos[v] = static_cast<float>(j);
                    size[u] = static_cast<float>(width);
                    size[v] = static_cast<float>(height);
                    const BlockDesc& desc = m_registry.get(cell.id);
                    detail::emitQuad(meshFor(desc), desc, face, faceIndex, pos, size,
                                     detail::AoValues{cell.ao, cell.ao, cell.ao, cell.ao}, m_options,
                                     centroidsFor(desc));
                });
            }
        }

        template <typename OnRect>
        static void mergeMask(std::array<MaskCell, kChunkSize * kChunkSize>& mask, const OnRect& onRect) {
            const auto at = [&](int i, int j) -> MaskCell& {
                return mask[static_cast<std::size_t>(j * kChunkSize + i)];
            };
            for (int j = 0; j < kChunkSize; j++) {
                for (int i = 0; i < kChunkSize; i++) {
                    const MaskCell cell = at(i, j);
                    if (cell.id == kAir) continue;
                    int width = 1;
                    while (i + width < kChunkSize && at(i + width, j) == cell) width++;
                    int height = 1;
                    const auto rowMatches = [&](int row) {
                        for (int k = 0; k < width; k++)
                            if (!(at(i + k, row) == cell)) return false;
                        return true;
                    };
                    while (j + height < kChunkSize && rowMatches(j + height)) height++;
                    for (int dj = 0; dj < height; dj++)
                        for (int di = 0; di < width; di++) at(i + di, j + dj) = MaskCell{};
                    onRect(cell, i, j, width, height);
                }
            }
        }

        void emitCross(const BlockDesc& desc, const glm::ivec3& pos) {
            MeshData& mesh = meshFor(desc);
            UvRect uv{glm::vec2(0.0f), glm::vec2(0.0f)};
            if (desc.tile(BlockFace::Front) >= 0) uv = m_options.atlas.tileUv(desc.tile(BlockFace::Front));
            const glm::vec2 uvs[4] = {uv.min, {uv.max.x, uv.min.y}, uv.max, {uv.min.x, uv.max.y}};
            const float s = 0.70710678f;
            const glm::vec3 planes[4][4] = {
                {{0, 0, 0}, {1, 0, 1}, {1, 1, 1}, {0, 1, 0}},
                {{1, 0, 1}, {0, 0, 0}, {0, 1, 0}, {1, 1, 1}},
                {{0, 0, 1}, {1, 0, 0}, {1, 1, 0}, {0, 1, 1}},
                {{1, 0, 0}, {0, 0, 1}, {0, 1, 1}, {1, 1, 0}},
            };
            const glm::vec3 normals[4] = {{-s, 0, s}, {s, 0, -s}, {s, 0, s}, {-s, 0, -s}};
            for (int p = 0; p < 4; p++) {
                std::uint32_t idx[4];
                glm::vec3 centroid(0.0f);
                for (int i = 0; i < 4; i++) {
                    const glm::vec3 vertex = glm::vec3(pos) + planes[p][i];
                    centroid += vertex;
                    idx[i] = mesh.addVertex(vertex, normals[p], detail::baseColor(desc, m_options), uvs[i]);
                }
                mesh.addQuad(idx[0], idx[1], idx[2], idx[3]);
                if (std::vector<glm::vec3>* centroids = centroidsFor(desc))
                    centroids->push_back(centroid * 0.25f);
            }
        }

        const BlockRegistry& m_registry;
        const ChunkSnapshot& m_snapshot;
        const ChunkMeshOptions& m_options;
        ChunkMesh m_result;
    };

    void checkSame(const MeshData& mesh, const MeshData& expected) {
        REQUIRE(mesh.positions == expected.positions);
        REQUIRE(mesh.normals == expected.normals);
        REQUIRE(mesh.colors == expected.colors);
        REQUIRE(mesh.uvs == expected.uvs);
        REQUIRE(mesh.indices == expected.indices);
    }

    // Meshes the chunk (0, 0, 0) with all the options; returns the most quads that it had
    std::size_t checkChunk(const VoxelWorld& world) {
        const ChunkSnapshot snapshot = ChunkSnapshot::capture(world, {0, 0, 0});
        std::size_t most = 0;
        for (int i = 0; i < 8; i++) {
            ChunkMeshOptions options;
            options.greedy = (i & 1) != 0;
            options.ambientOcclusion = (i & 2) != 0;
            options.tintTextured = (i & 4) != 0;
            options.aoStrength = options.tintTextured ? 0.8f : 0.5f;
            options.atlas = {8, 4};
            CAPTURE(options.greedy);
            CAPTURE(options.ambientOcclusion);
            const ChunkMesh mesh = buildChunkMesh(snapshot, world.registry(), options);
            const ChunkMesh expected = SimpleMesher(snapshot, world.registry(), options).build();
            checkSame(mesh.opaque, expected.opaque);
            checkSame(mesh.cutout, expected.cutout);
            checkSame(mesh.transparent, expected.transparent);
            REQUIRE(mesh.transparentFaceCentroids == expected.transparentFaceCentroids);
            most = std::max(most, (mesh.opaque.triangleCount() + mesh.cutout.triangleCount() +
                                   mesh.transparent.triangleCount()) /
                                      2);
        }
        return most;
    }

    // Blocks with any combination of properties
    std::unique_ptr<BlockRegistry> randomBlocks(Pcg32& rng) {
        auto registry = std::make_unique<BlockRegistry>();
        const std::uint32_t count = 1 + rng.nextBounded(9);
        for (std::uint32_t i = 0; i < count; i++) {
            BlockDesc desc;
            desc.name = std::to_string(i);
            desc.opaque = rng.chance(0.6f);
            const std::uint32_t shape = rng.nextBounded(10);
            if (shape == 0) desc.shape = BlockShape::None;
            if (shape == 1) desc.shape = BlockShape::Cross;
            if (rng.chance(0.3f)) desc.layer = static_cast<RenderLayer>(rng.nextBounded(3));
            desc.color = {rng.nextFloat01(), rng.nextFloat01(), rng.nextFloat01(), rng.nextFloat01()};
            if (rng.chance(0.4f)) desc.setTile(static_cast<int>(rng.nextBounded(32)));
            if (rng.chance(0.1f)) desc.setTiles(3, -1, static_cast<int>(rng.nextBounded(32)));
            registry->add(desc);
        }
        return registry;
    }

    // Loose blocks, runs of the same block, or ground with layers and a lake
    class RandomGenerator : public TerrainGenerator {
    public:
        RandomGenerator(std::uint32_t seed, std::size_t blockCount)
            : m_seed(seed), m_blockCount(static_cast<std::uint32_t>(blockCount)) {}

        void generate(const ChunkCoord& coord, ChunkData& chunk) const override {
            Pcg32 world(m_seed);
            const std::uint32_t kind = world.nextBounded(3);
            const float change = kind == 0 ? 1.0f : 0.02f + 0.2f * world.nextFloat01();
            const float air = world.nextFloat01();
            const BlockId layers[3] = {anyBlock(world), anyBlock(world), anyBlock(world)};
            Pcg32 rng(hash3i(coord.x, coord.y, coord.z, m_seed));
            BlockId block = kAir;
            for (int y = 0; y < kChunkSize; y++) {
                for (int z = 0; z < kChunkSize; z++) {
                    for (int x = 0; x < kChunkSize; x++) {
                        if (kind == 2) {
                            const int worldY = coord.y * kChunkSize + y;
                            const int height =
                                static_cast<int>(hash2i((coord.x * kChunkSize + x) / 3,
                                                        (coord.z * kChunkSize + z) / 3, m_seed) %
                                                 9u);
                            block = worldY > height ? (worldY < 5 ? layers[0] : kAir)
                                                    : (worldY == height ? layers[1] : layers[2]);
                        } else if (rng.chance(change)) {
                            block = rng.chance(air) ? kAir : anyBlock(rng);
                        }
                        chunk.set(x, y, z, block);
                    }
                }
            }
        }

    private:
        BlockId anyBlock(Pcg32& rng) const { return static_cast<BlockId>(rng.nextBounded(m_blockCount)); }

        std::uint32_t m_seed;
        std::uint32_t m_blockCount;
    };

} // namespace

TEST_CASE("BitMesher: random chunks give the same meshes as block by block") {
    Pcg32 rng(499);
    std::size_t quads = 0;
    for (int i = 0; i < 60; i++) {
        CAPTURE(i);
        const std::unique_ptr<BlockRegistry> registry = randomBlocks(rng);
        VoxelWorld world(*registry, std::make_unique<RandomGenerator>(rng.nextU32(), registry->size()));
        for (int z = -1; z <= 1; z++) {
            for (int y = -1; y <= 1; y++) {
                for (int x = -1; x <= 1; x++) {
                    // Without some of the neighbours
                    if (glm::ivec3(x, y, z) == glm::ivec3(0) || rng.chance(0.8f)) world.loadChunk({x, y, z});
                }
            }
        }
        quads += checkChunk(world);
    }
    CHECK(quads > 60 * 500);
}

TEST_CASE("BitMesher: chunks full of one block, and checkerboards") {
    TestBlocks b;
    const auto fill = [&](auto blockAt) {
        VoxelWorld world(b.registry);
        world.loadChunk({0, 0, 0});
        for (int y = 0; y < kChunkSize; y++)
            for (int z = 0; z < kChunkSize; z++)
                for (int x = 0; x < kChunkSize; x++) world.setBlock({x, y, z}, blockAt(x, y, z));
        return checkChunk(world);
    };
    CHECK(fill([](int, int, int) { return kAir; }) == 0);
    for (const BlockId block : {b.stone, b.glass, b.water}) {
        CHECK(fill([&](int, int, int) { return block; }) == 6 * 256);
        // The most faces that a chunk can have
        CHECK(fill([&](int x, int y, int z) { return (x + y + z) % 2 == 0 ? block : kAir; }) == 2048 * 6);
    }
    CHECK(fill([&](int, int, int) { return b.flower; }) == 4096 * 4);
    CHECK(fill([&](int x, int y, int z) { return (x + y + z) % 2 == 0 ? b.glass : b.water; }) == 4096 * 6);
}

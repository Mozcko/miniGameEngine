#include <mge/voxel/ChunkMesher.h>

#include <mge/core/Bits.h>
#include <mge/core/ScratchVector.h>
#include <mge/voxel/detail/MesherCommon.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <utility>

namespace mge {

    namespace {
        using namespace detail;

        // Blocks as bits (#499). Most of a chunk is inside the ground or in the air, so a mesher that goes
        // block by block spends nearly all its time on blocks without any visible face. Here each row of
        // blocks along x is a number with a bit per block; shifting and combining rows finds the visible
        // faces of 16 blocks at a time, and only those are looked at one by one.

        // Rows include the border of the snapshot: x = -1 is bit 0, and the first row has y = z = -1
        constexpr int kPadded = ChunkSnapshot::kPaddedSize;
        constexpr int kRowCount = kPadded * kPadded;
        constexpr std::uint32_t kPaddedRow = (1u << kPadded) - 1u;
        constexpr std::uint32_t kInnerRow = (1u << kChunkSize) - 1u;
        using Rows = std::array<std::uint32_t, kRowCount>;

        constexpr int rowAt(int y, int z) {
            return (y + 1) * kPadded + z + 1;
        }

        // The way from each block of a row to another one next to it
        struct Step {
            Step(const glm::ivec3& blocks = glm::ivec3(0))
                : rows(blocks.y * kPadded + blocks.z), shift(blocks.x + 1) {}
            int rows;
            int shift;
        };
        // What the bits of `rows` say about the blocks one step away from the 16 of a row: bit x for block x
        std::uint32_t bitsAt(const Rows& rows, int row, const Step& step = {}) {
            return (rows[static_cast<std::size_t>(row + step.rows)] >> step.shift) & kInnerRow;
        }

        // Bit k of each of eight bytes
        std::uint32_t bitOfBytes(std::uint64_t bytes, int k) {
            // The factor brings bit 0 of byte i to bit 56 + i
            constexpr std::uint64_t kLowBits = 0x0101010101010101ull;
            return static_cast<std::uint32_t>((((bytes >> k) & kLowBits) * 0x0102040810204080ull) >> 56);
        }

        // The four corners of 16 faces side by side: 16 bits per corner, in the order of FaceDef::corners
        constexpr std::uint64_t kCornersOfFirst = 0x0001000100010001ull;

        // The faces of a direction lie in 16 slices along their axis, and u and v are the next two axes. The
        // cell of a face is slice * 256 + v * 16 + u.
        struct Direction {
            explicit Direction(const FaceDef& face) : front(face.offset) {
                const int u = (face.axis + 1) % 3;
                const int v = (face.axis + 2) % 3;
                strides[face.axis] = 256;
                strides[u] = 1;
                strides[v] = 16;
                const auto around = [&](int du, int dv) {
                    glm::ivec3 offset = face.offset;
                    offset[u] += du;
                    offset[v] += dv;
                    return Step(offset);
                };
                for (int c = 0; c < 4; c++) {
                    const int sideU = face.corners[c][u] > 0.5f ? 1 : 0;
                    const int sideV = face.corners[c][v] > 0.5f ? 1 : 0;
                    besideU[sideU] = around(sideU * 2 - 1, 0);
                    besideV[sideV] = around(0, sideV * 2 - 1);
                    diagonal[c] = around(sideU * 2 - 1, sideV * 2 - 1);
                    cornersU[sideU] |= std::uint64_t{1} << (16 * c);
                    cornersV[sideV] |= std::uint64_t{1} << (16 * c);
                }
            }

            glm::ivec3 strides{0}; // From the coordinates of a block to the cell of its face
            Step front;            // To the block that the face looks at
            // From there to the blocks around it: at both sides along u and v, and at each corner
            Step besideU[2], besideV[2], diagonal[4];
            std::uint64_t cornersU[2] = {}, cornersV[2] = {}; // The corners at each side (kCornersOfFirst)
        };

        const std::array<Direction, kBlockFaceCount>& directions() {
            static const std::array<Direction, kBlockFaceCount> kAll = {
                Direction(kFaces[0]), Direction(kFaces[1]), Direction(kFaces[2]),
                Direction(kFaces[3]), Direction(kFaces[4]), Direction(kFaces[5])};
            return kAll;
        }

        // How open the corners of the 16 faces of a row are (AoValues): the two bits of each value, 16 faces
        // per corner
        struct RowOcclusion {
            std::uint64_t low = ~std::uint64_t{0};
            std::uint64_t high = ~std::uint64_t{0};
            std::uint32_t uneven = 0; // Faces whose corners are not all the same

            // Corner c in the bits 2c and 2c + 1
            std::uint32_t of(int x) const {
                std::uint64_t ao = (low >> x) & kCornersOfFirst;
                ao |= ((high >> x) & kCornersOfFirst) << 1;
                return static_cast<std::uint32_t>(ao | (ao >> 14) | (ao >> 28) | (ao >> 42)) & 0xffu;
            }
        };

        class Mesher {
        public:
            Mesher(const ChunkSnapshot& snapshot, const BlockRegistry& registry,
                   const ChunkMeshOptions& options)
                : m_registry(registry), m_options(options), m_blocks(snapshot.blocks().data()) {}

            ChunkMesh build() {
                if (!readRows()) return {};
                for (int f = 0; f < kBlockFaceCount; f++) buildFaces(f);
                return writeMeshes();
            }

        private:
            // Visible faces: bit u of [slice * 16 + v]
            using FaceRows = std::array<std::uint16_t, kChunkSize * kChunkSize>;

            // What faces must have in common to be merged: the block (16 bits), the ambient occlusion (2 bits
            // per corner) and the face, which is kBlockFaceCount for a cross block
            static std::uint32_t keyOf(BlockId id, std::uint32_t ao, int face) {
                return id | (ao << 16) | (static_cast<std::uint32_t>(face) << 24);
            }

            // Faces merged into a rectangle, or the planes of a cross block
            struct Quad {
                Quad(std::uint32_t quadKey, int firstCell, int cellsU, int cellsV)
                    : key(quadKey), cell(static_cast<std::uint16_t>(firstCell)),
                      width(static_cast<std::uint8_t>(cellsU)), height(static_cast<std::uint8_t>(cellsV)) {}

                BlockId id() const { return static_cast<BlockId>(key & 0xffffu); }
                int ao(int corner) const { return static_cast<int>(key >> (16 + 2 * corner)) & 3; }
                int face() const { return static_cast<int>(key >> 24); }
                std::uint32_t blockAndFace() const { return key & 0xff00ffffu; }

                std::uint32_t key;
                std::uint16_t cell;  // The first one
                std::uint8_t width;  // Along u
                std::uint8_t height; // Along v
            };

            // Fills the rows; false when there is nothing to draw
            bool readRows() {
                std::uint32_t drawn = 0;
                for (int row = 0; row < kRowCount; row++) {
                    const std::size_t r = static_cast<std::size_t>(row);
                    const BlockId* ids = m_blocks + r * kPadded;
                    // Usually it is the same block all along
                    std::uint64_t fours[4];
                    std::memcpy(fours, ids, sizeof(fours));
                    const std::uint64_t first = ids[0] * 0x0001000100010001ull;
                    const std::uint64_t others =
                        (fours[0] ^ first) | (fours[1] ^ first) | (fours[2] ^ first) | (fours[3] ^ first);
                    if (others == 0 && ids[16] == ids[0] && ids[17] == ids[0]) {
                        const std::uint8_t traits = m_registry.traits(ids[0]);
                        const auto all = [traits](std::uint8_t trait) {
                            return (traits & trait) != 0 ? kPaddedRow : 0u;
                        };
                        m_cubes[r] = all(BlockRegistry::kCube);
                        m_covers[r] = all(BlockRegistry::kCovers);
                        m_textured[r] = all(BlockRegistry::kTextured);
                        m_crosses[r] = all(BlockRegistry::kCross);
                    } else {
                        m_cubes[r] = m_covers[r] = m_textured[r] = m_crosses[r] = 0;
                        for (int x = 0; x < kPadded; x += 8) {
                            std::uint64_t traits = 0;
                            for (int i = 0; i < std::min(8, kPadded - x); i++) {
                                traits |= std::uint64_t{m_registry.traits(ids[x + i])} << (8 * i);
                            }
                            m_cubes[r] |= bitOfBytes(traits, 0) << x;
                            m_covers[r] |= bitOfBytes(traits, 1) << x;
                            m_textured[r] |= bitOfBytes(traits, 2) << x;
                            m_crosses[r] |= bitOfBytes(traits, 3) << x;
                        }
                    }
                    drawn |= m_cubes[r] | m_crosses[r];
                    m_uncovering |= m_cubes[r] & ~m_covers[r];
                }
                return drawn != 0;
            }

            // Which blocks of a row, among those given, are the same as the ones a step away
            std::uint32_t sameBlocks(int row, const Step& step, std::uint32_t among) const {
                const BlockId* ids = m_blocks + row * kPadded + 1;
                const BlockId* others = m_blocks + (row + step.rows) * kPadded + step.shift;
                std::uint32_t same = 0;
                for (; among != 0; among &= among - 1) {
                    const int x = lowestBit(among);
                    same |= (ids[x] == others[x] ? 1u : 0u) << x;
                }
                return same;
            }

            // computeAo() for the 16 faces of a row
            RowOcclusion occlusionOf(int row, const Direction& direction) const {
                const std::uint64_t sideU =
                    bitsAt(m_covers, row, direction.besideU[0]) * direction.cornersU[0] +
                    bitsAt(m_covers, row, direction.besideU[1]) * direction.cornersU[1];
                const std::uint64_t sideV =
                    bitsAt(m_covers, row, direction.besideV[0]) * direction.cornersV[0] +
                    bitsAt(m_covers, row, direction.besideV[1]) * direction.cornersV[1];
                std::uint64_t corner = 0;
                for (int c = 0; c < 4; c++) {
                    corner |= std::uint64_t{bitsAt(m_covers, row, direction.diagonal[c])} << (16 * c);
                }
                // 3 minus the blocks around the corner that cover it, but 0 when both sides do
                RowOcclusion ao;
                ao.low = ~((sideU ^ sideV ^ corner) | (sideU & sideV));
                ao.high = ~((sideU & sideV) | (corner & (sideU | sideV)));
                const std::uint64_t changes = (ao.low ^ (ao.low >> 16)) | (ao.high ^ (ao.high >> 16));
                ao.uneven = static_cast<std::uint32_t>(changes | (changes >> 16) | (changes >> 32));
                return ao;
            }

            void buildFaces(int faceIndex) {
                const Direction& direction = directions()[static_cast<std::size_t>(faceIndex)];
                FaceRows single{}; // Drawn one by one
                FaceRows merged{};
                std::uint32_t slices = 0; // Those with faces
                const auto place = [&](FaceRows& target, int faceCell, std::uint32_t key) {
                    const std::size_t cell = static_cast<std::size_t>(faceCell);
                    m_keys[cell] = key;
                    target[cell / 16] = static_cast<std::uint16_t>(target[cell / 16] | (1u << (cell % 16)));
                    slices |= 1u << (cell / 256);
                };

                for (int y = 0; y < kChunkSize; y++) {
                    std::uint32_t visibleRows[kChunkSize]; // A loop of its own: several rows at once
                    for (int z = 0; z < kChunkSize; z++) {
                        visibleRows[z] =
                            bitsAt(m_cubes, rowAt(y, z)) & ~bitsAt(m_covers, rowAt(y, z), direction.front);
                    }
                    for (int z = 0; z < kChunkSize; z++) {
                        const int row = rowAt(y, z);
                        const BlockId* ids = m_blocks + row * kPadded + 1;
                        const int rowCell = y * direction.strides.y + z * direction.strides.z;
                        if (faceIndex == 0) { // Cross blocks go with the faces of the first direction
                            for (std::uint32_t left = bitsAt(m_crosses, row); left != 0; left &= left - 1) {
                                const int x = lowestBit(left);
                                place(single, rowCell + x * direction.strides.x,
                                      keyOf(ids[x], 0xffu, kBlockFaceCount));
                            }
                        }
                        std::uint32_t visible = visibleRows[z];
                        if (visible != 0 && m_uncovering != 0) {
                            // Nothing between two equal blocks that don't cover (water against water)
                            visible &= ~sameBlocks(row, direction.front, visible & ~bitsAt(m_covers, row));
                        }
                        if (visible == 0) continue;

                        const RowOcclusion ao =
                            m_options.ambientOcclusion ? occlusionOf(row, direction) : RowOcclusion{};
                        // Atlas tiles can't repeat across a merged quad
                        const std::uint32_t mergeable =
                            m_options.greedy ? visible & ~bitsAt(m_textured, row) & ~ao.uneven : 0;
                        const auto placeAll = [&](FaceRows& target, std::uint32_t faces) {
                            for (; faces != 0; faces &= faces - 1) {
                                const int x = lowestBit(faces);
                                place(target, rowCell + x * direction.strides.x,
                                      keyOf(ids[x], ao.of(x), faceIndex));
                            }
                        };
                        placeAll(single, visible & ~mergeable);
                        placeAll(merged, mergeable);
                    }
                }

                for (; slices != 0; slices &= slices - 1) {
                    const int slice = lowestBit(slices);
                    for (int cell = slice * 256; cell < (slice + 1) * 256; cell += 16) {
                        std::uint32_t left = single[static_cast<std::size_t>(cell / 16)];
                        for (; left != 0; left &= left - 1) addQuad(cell + lowestBit(left), 1, 1);
                    }
                    mergeSlice(slice, merged.data() + slice * 16);
                }
            }

            void addQuad(int cell, int width, int height) {
                m_quads->emplace_back(m_keys[static_cast<std::size_t>(cell)], cell, width, height);
            }

            // Greedy: maximal rectangles of equal faces (widen along u, then grow along v). Empties the rows.
            void mergeSlice(int slice, std::uint16_t* rows) {
                for (int v = 0; v < kChunkSize; v++) {
                    while (rows[v] != 0) {
                        const int u = lowestBit(rows[v]);
                        const int cell = slice * 256 + v * 16 + u;
                        const std::uint32_t* keys = m_keys.data() + cell;
                        const std::uint32_t key = keys[0];
                        int width = 1;
                        while ((((rows[v] >> u) >> width) & 1) != 0 && keys[width] == key) width++;
                        const std::uint32_t bits = ((1u << width) - 1u) << u;
                        int height = 1;
                        for (; v + height < kChunkSize; height++) {
                            if ((rows[v + height] & bits) != bits) break;
                            const std::uint32_t* next = keys + height * 16;
                            if (std::any_of(next, next + width, [key](std::uint32_t k) { return k != key; }))
                                break;
                        }
                        for (int k = 0; k < height; k++) {
                            rows[v + k] = static_cast<std::uint16_t>(rows[v + k] & ~bits);
                        }
                        addQuad(cell, width, height);
                    }
                }
            }

            // Where the next quad of a render layer goes: the arrays already have their final size
            struct Writer {
                glm::vec3* positions = nullptr;
                glm::vec3* normals = nullptr;
                glm::vec4* colors = nullptr;
                glm::vec2* uvs = nullptr;
                std::uint32_t* indices = nullptr;
                glm::vec3* centroids = nullptr; // Only for the transparent quads
                std::uint32_t vertex = 0;

                // Completes the quad, once its positions and colours are in place
                void finish(const glm::vec3& normal, const glm::vec2 (&quadUvs)[4], bool otherDiagonal) {
                    for (int i = 0; i < 4; i++) {
                        normals[i] = normal;
                        uvs[i] = quadUvs[i];
                    }
                    const std::uint32_t first = otherDiagonal ? 1 : 0;
                    indices[0] = vertex + first;
                    indices[1] = vertex + first + 1;
                    indices[2] = vertex + first + 2;
                    indices[3] = vertex + first;
                    indices[4] = vertex + first + 2;
                    indices[5] = vertex + (first + 3) % 4;
                    if (centroids) {
                        *centroids++ = (positions[0] + positions[1] + positions[2] + positions[3]) * 0.25f;
                    }
                    positions += 4;
                    normals += 4;
                    colors += 4;
                    uvs += 4;
                    indices += 6;
                    vertex += 4;
                }
            };

            // What the quads of a block and face have in common
            struct Look {
                std::size_t layer = 0;
                glm::vec4 colors[4]; // By ambient occlusion
                glm::vec2 uvs[4];
            };
            Look lookOf(const BlockDesc& desc, int face) const {
                Look look;
                look.layer = static_cast<std::size_t>(desc.renderLayer());
                const glm::vec4 base = baseColor(desc, m_options);
                for (int ao = 0; ao < 4; ao++) look.colors[ao] = shadedColor(base, ao, m_options);
                const int tile = desc.tiles[static_cast<std::size_t>(face == kBlockFaceCount ? 0 : face)];
                quadUvs(tile, m_options, look.uvs);
                return look;
            }

            ChunkMesh writeMeshes() {
                std::size_t quadCounts[3] = {};
                for (const Quad& quad : *m_quads) {
                    quadCounts[m_registry.traits(quad.id()) >> BlockRegistry::kLayerShift] +=
                        quad.face() == kBlockFaceCount ? 4 : 1;
                }
                ChunkMesh result;
                MeshData* const meshes[3] = {&result.opaque, &result.cutout, &result.transparent};
                Writer writers[3];
                for (std::size_t layer = 0; layer < 3; layer++) {
                    MeshData& mesh = *meshes[layer];
                    mesh.positions.resize(quadCounts[layer] * 4);
                    mesh.normals.resize(quadCounts[layer] * 4);
                    mesh.colors.resize(quadCounts[layer] * 4);
                    mesh.uvs.resize(quadCounts[layer] * 4);
                    mesh.indices.resize(quadCounts[layer] * 6);
                    writers[layer].positions = mesh.positions.data();
                    writers[layer].normals = mesh.normals.data();
                    writers[layer].colors = mesh.colors.data();
                    writers[layer].uvs = mesh.uvs.data();
                    writers[layer].indices = mesh.indices.data();
                }
                result.transparentFaceCentroids.resize(quadCounts[2]);
                writers[2].centroids = result.transparentFaceCentroids.data();

                Look look;
                std::uint32_t lookIsOf = ~0u; // Quads with the same one mostly follow each other
                for (const Quad& quad : *m_quads) {
                    if (quad.blockAndFace() != lookIsOf) {
                        lookIsOf = quad.blockAndFace();
                        look = lookOf(m_registry.get(quad.id()), quad.face());
                    }
                    if (quad.face() == kBlockFaceCount) {
                        writeCross(quad, look, writers[look.layer]);
                    } else {
                        writeFace(quad, look, writers[look.layer]);
                    }
                }
                return result;
            }

            static void writeFace(const Quad& quad, const Look& look, Writer& writer) {
                const FaceDef& face = kFaces[quad.face()];
                const int axisU = (face.axis + 1) % 3;
                const int axisV = (face.axis + 2) % 3;
                const int u = quad.cell % 16;
                const int v = (quad.cell / 16) % 16;
                const float endsU[2] = {static_cast<float>(u), static_cast<float>(u + quad.width)};
                const float endsV[2] = {static_cast<float>(v), static_cast<float>(v + quad.height)};
                const float side = static_cast<float>(quad.cell / 256) + face.corners[0][face.axis];
                for (int c = 0; c < 4; c++) {
                    writer.positions[c][face.axis] = side;
                    writer.positions[c][axisU] = endsU[face.corners[c][axisU] > 0.5f ? 1 : 0];
                    writer.positions[c][axisV] = endsV[face.corners[c][axisV] > 0.5f ? 1 : 0];
                    writer.colors[c] = look.colors[quad.ao(c)];
                }
                // Along the diagonal with the more open corners, so that the shade doesn't get a crease
                writer.finish(face.normal, look.uvs, quad.ao(0) + quad.ao(2) < quad.ao(1) + quad.ao(3));
            }

            // Two diagonal planes, each double-sided (visible from both sides)
            static void writeCross(const Quad& quad, const Look& look, Writer& writer) {
                constexpr float kSide = 0.70710678f; // Of a unit vector at 45°
                constexpr glm::vec3 kPlanes[4][4] = {
                    {{0, 0, 0}, {1, 0, 1}, {1, 1, 1}, {0, 1, 0}},
                    {{1, 0, 1}, {0, 0, 0}, {0, 1, 0}, {1, 1, 1}},
                    {{0, 0, 1}, {1, 0, 0}, {1, 1, 0}, {0, 1, 1}},
                    {{1, 0, 0}, {0, 0, 1}, {0, 1, 1}, {1, 1, 0}},
                };
                constexpr glm::vec3 kNormals[4] = {
                    {-kSide, 0, kSide}, {kSide, 0, -kSide}, {kSide, 0, kSide}, {-kSide, 0, -kSide}};
                // Its cell is that of a face along z: u is x, and v is y
                const glm::vec3 position(quad.cell % 16, (quad.cell / 16) % 16, quad.cell / 256);
                for (int p = 0; p < 4; p++) {
                    for (int c = 0; c < 4; c++) {
                        writer.positions[c] = position + kPlanes[p][c];
                        writer.colors[c] = look.colors[3];
                    }
                    writer.finish(kNormals[p], look.uvs, false);
                }
            }

            const BlockRegistry& m_registry;
            const ChunkMeshOptions& m_options;
            const BlockId* m_blocks;
            Rows m_cubes;
            Rows m_covers; // Opaque cubes: they hide the faces next to them
            Rows m_textured;
            Rows m_crosses;
            std::uint32_t m_uncovering = 0;                 // Not 0 when there are cubes that aren't opaque
            std::array<std::uint32_t, kChunkVolume> m_keys; // Of the visible faces of a direction, by cell
            ScratchVector<Quad> m_quads;
        };
    } // namespace

    std::vector<std::uint32_t> sortQuadsBackToFront(const std::vector<std::uint32_t>& indices,
                                                    const std::vector<glm::vec3>& centroids,
                                                    const glm::vec3& cameraLocal) {
        const std::size_t quadCount = centroids.size();
        if (quadCount <= 1 || indices.size() != quadCount * 6) return indices;

        std::vector<std::pair<float, std::size_t>> order;
        order.reserve(quadCount);
        for (std::size_t q = 0; q < quadCount; ++q) {
            const glm::vec3 delta = centroids[q] - cameraLocal;
            order.emplace_back(glm::dot(delta, delta), q);
        }
        std::stable_sort(order.begin(), order.end(),
                         [](const auto& a, const auto& b) { return a.first > b.first; });

        std::vector<std::uint32_t> sorted(indices.size());
        for (std::size_t k = 0; k < quadCount; ++k) {
            const std::size_t src = order[k].second * 6;
            const std::size_t dst = k * 6;
            for (std::size_t i = 0; i < 6; ++i) sorted[dst + i] = indices[src + i];
        }
        return sorted;
    }

    ChunkMesh buildChunkMesh(const ChunkSnapshot& snapshot, const BlockRegistry& registry,
                             const ChunkMeshOptions& options) {
        if (!snapshot.valid()) return {};
        return Mesher(snapshot, registry, options).build();
    }

    ChunkMesh buildChunkMesh(const VoxelWorld& world, const ChunkCoord& coord,
                             const ChunkMeshOptions& options) {
        return buildChunkMesh(ChunkSnapshot::capture(world, coord), world.registry(), options);
    }
} // namespace mge

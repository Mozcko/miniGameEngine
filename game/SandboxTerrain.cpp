#include <game/SandboxTerrain.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

namespace sandbox {

    using mge::BlockId;
    using mge::ChunkData;
    using mge::kChunkSize;
    using mge::NoiseType;

    namespace {
        float smoothstep(float edge0, float edge1, float x) {
            const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        mge::FractalSettings fractal(int octaves, float frequency) {
            mge::FractalSettings settings;
            settings.octaves = octaves;
            settings.frequency = frequency;
            return settings;
        }
    }

    SandboxTerrain::SandboxTerrain(const SandboxBlocks& blocks, TerrainSettings settings)
        : m_blocks(blocks), m_settings(settings), m_height(settings.seed), m_mountains(settings.seed + 1),
          m_temperature(settings.seed + 2), m_moisture(settings.seed + 3), m_caveA(settings.seed + 4),
          m_caveB(settings.seed + 5) {}

    SandboxTerrain::Column SandboxTerrain::column(int worldX, int worldZ) const {
        Column result{};
        columnRow(worldX, worldZ, 1, &result);
        return result;
    }

    void SandboxTerrain::columnRow(int worldX, int firstZ, int count, Column* out) const {
        using Row = std::array<float, kMaxRow>;
        Row x{}, z{}, hills{}, mountains{}, ridges{}, temperature{}, moisture{};
        const auto size = static_cast<std::size_t>(count);
        for (int i = 0; i < count; i++) {
            x[i] = static_cast<float>(worldX);
            z[i] = static_cast<float>(firstZ + i);
        }
        constexpr NoiseType kType = NoiseType::Simplex;
        m_height.fbmBatch(kType, x.data(), z.data(), hills.data(), size, fractal(5, 0.008f));
        m_mountains.fbmBatch(kType, x.data(), z.data(), mountains.data(), size, fractal(3, 0.0025f));
        m_mountains.ridgedBatch(kType, x.data(), z.data(), ridges.data(), size, fractal(4, 0.012f));
        m_temperature.fbmBatch(kType, x.data(), z.data(), temperature.data(), size, fractal(3, 0.003f));
        m_moisture.fbmBatch(kType, x.data(), z.data(), moisture.data(), size, fractal(3, 0.003f));
        for (int i = 0; i < count; i++) {
            out[i] = makeColumn(worldX, firstZ + i,
                                {hills[i], mountains[i], ridges[i], temperature[i], moisture[i]});
        }
    }

    SandboxTerrain::Column SandboxTerrain::makeColumn(int worldX, int worldZ, const Fields& fields) const {
        // Height: gentle hills (fbm) + mountains (ridges) where the mask allows
        const float mask = smoothstep(0.1f, 0.5f, fields.mountains);
        const float h = 24.0f + fields.hills * 10.0f + mask * fields.ridges * 30.0f;

        Column col{};
        col.height = std::clamp(static_cast<int>(std::floor(h)), 1, kMaxSurfaceHeight);

        // Biome: shore next to water; mountain if high and inside the mask; otherwise climate
        if (col.height <= kWaterLevel + 1)
            col.biome = Biome::Shore;
        else if (mask > 0.3f && col.height > kWaterLevel + 14)
            col.biome = Biome::Mountains;
        else if (fields.temperature > 0.1f && fields.moisture < 0.0f)
            col.biome = Biome::Desert;
        else
            col.biome = Biome::Plains;

        // Deterministic per-column generator (stream 1 = terrain)
        mge::Pcg32 rng(mge::hash2i(worldX, worldZ, m_settings.seed), 1);
        const int roll = rng.range(0, 1000);
        switch (col.biome) {
        case Biome::Shore: col.surface = col.filler = m_blocks.sand; break;
        case Biome::Desert: col.surface = col.filler = m_blocks.sand; break;
        case Biome::Mountains:
            col.surface = roll < 150 ? m_blocks.gravel : m_blocks.stone;
            col.filler = m_blocks.stone;
            break;
        case Biome::Plains:
            col.surface = roll < 50 ? m_blocks.gravel : roll < 55 ? m_blocks.lava : m_blocks.grass;
            col.filler = m_blocks.dirt;
            break;
        }
        return col;
    }

    bool SandboxTerrain::isCave(int worldX, int worldY, int worldZ, int surfaceHeight) const {
        return (caveBits(worldX, worldY, 1, worldZ, surfaceHeight) & 1u) != 0;
    }

    std::uint32_t SandboxTerrain::caveBits(int worldX, int firstY, int count, int worldZ,
                                           int surfaceHeight) const {
        // The floor (y = 0) and the top 3 layers remain intact: no holes to the void or to the surface
        const int first = std::max(firstY, 1);
        const int last = std::min(firstY + count - 1, surfaceHeight - 4);
        if (!m_settings.caves || first > last) return 0;

        // Tunnels: where two 3D noise fields are both near 0 (intersection of two "sheets")
        std::array<float, kChunkSize> x{}, y{}, z{}, a{};
        x.fill(static_cast<float>(worldX) * 0.045f);
        z.fill(static_cast<float>(worldZ) * 0.045f);
        const int blocks = last - first + 1;
        for (int i = 0; i < blocks; i++) y[i] = static_cast<float>(first + i) * 0.07f;
        m_caveA.sample(NoiseType::Simplex, x.data(), y.data(), z.data(), a.data(),
                       static_cast<std::size_t>(blocks));
        std::uint32_t bits = 0;
        for (int i = 0; i < blocks; i++) {
            if (std::abs(a[i]) > 0.09f) continue; // Most blocks: the second field only for the rest
            if (std::abs(m_caveB.simplex(x[i], y[i], z[i])) < 0.09f) bits |= 1u << (first + i - firstY);
        }
        return bits;
    }

    void SandboxTerrain::generate(const mge::ChunkCoord& coord, ChunkData& chunk) const {
        const glm::ivec3 origin = mge::chunkOrigin(coord);

        // Chunk columns plus tree margin, computed once (noise is the expensive part)
        constexpr int kSpan = kChunkSize + 2 * kTreeRadius;
        std::array<Column, kSpan * kSpan> columns;
        static_assert(kSpan <= kMaxRow);
        for (int i = 0; i < kSpan; i++)
            columnRow(origin.x - kTreeRadius + i, origin.z - kTreeRadius, kSpan, &columns[i * kSpan]);
        auto columnAt = [&](int wx, int wz) -> const Column& {
            return columns[(wx - origin.x + kTreeRadius) * kSpan + (wz - origin.z + kTreeRadius)];
        };

        // PASS 1: base terrain (world y: works for chunks at any height)
        for (int x = 0; x < kChunkSize; x++) {
            for (int z = 0; z < kChunkSize; z++) {
                const int wx = origin.x + x;
                const int wz = origin.z + z;
                const Column& col = columnAt(wx, wz);
                const std::uint32_t caves = caveBits(wx, origin.y, kChunkSize, wz, col.height);
                for (int y = 0; y < kChunkSize; y++) {
                    const int wy = origin.y + y;
                    BlockId id = mge::kAir;
                    if (wy <= 0) {
                        id = m_blocks.stone; // World floor (and below): solid stone
                    } else if (wy > col.height) {
                        if (wy <= kWaterLevel) id = m_blocks.water;
                    } else if ((caves >> y) & 1u) {
                        id = mge::kAir;
                    } else if (wy == col.height) {
                        id = col.surface;
                    } else if (wy > col.height - 4) {
                        id = col.filler;
                    } else {
                        id = m_blocks.stone;
                    }
                    chunk.set(x, y, z, id);
                }
            }
        }

        // PASS 2: decoration. Also iterates over columns within kTreeRadius outside the chunk: their trees
        // may place leaves here. Iteration is in world order (x, then z), identical across all chunks, so
        // where two trees touch the result is the same regardless of which chunk generates it.
        const int bottom = origin.y;
        const int top = origin.y + kChunkSize - 1;
        for (int wx = origin.x - kTreeRadius; wx < origin.x + kChunkSize + kTreeRadius; wx++) {
            for (int wz = origin.z - kTreeRadius; wz < origin.z + kChunkSize + kTreeRadius; wz++) {
                const Column& col = columnAt(wx, wz);
                // Highest point of a tree is surface + 7 (trunk of 5 + canopy); if it doesn't touch this
                // chunk, skip
                if (col.height + 7 < bottom || col.height + 1 > top) continue;
                if (col.surface != m_blocks.grass) continue;

                // Same column, different stream (2 = decoration)
                mge::Pcg32 rng(mge::hash2i(wx, wz, m_settings.seed), 2);
                const int r = rng.range(0, 100);
                const glm::ivec3 base(wx, col.height + 1, wz); // Above the surface (world coords)

                if (r < 2) { // 2% tree
                    placeTree(chunk, origin, base, rng);
                } else if (r < 6) { // 2% rose, 2% daisy: only in its own column
                    chunk.set(base - origin, r < 4 ? m_blocks.rose : m_blocks.flower);
                }
            }
        }
    }

    void SandboxTerrain::placeTree(ChunkData& chunk, const glm::ivec3& origin, const glm::ivec3& base,
                                   mge::Pcg32& rng) const {
        const int treeHeight = rng.range(4, 6); // 4 or 5

        // Canopy: diamond of radius 2 without the far corners; only occupies air. Writes the part that falls
        // inside this chunk (ChunkData::set ignores out-of-bounds coordinates).
        for (int y = base.y + treeHeight - 2; y <= base.y + treeHeight + 1; y++) {
            for (int dx = -kTreeRadius; dx <= kTreeRadius; dx++) {
                for (int dz = -kTreeRadius; dz <= kTreeRadius; dz++) {
                    if (std::abs(dx) + std::abs(dz) >= 4) continue;
                    const glm::ivec3 local = glm::ivec3(base.x + dx, y, base.z + dz) - origin;
                    if (ChunkData::inside(local.x, local.y, local.z) && chunk.get(local) == mge::kAir)
                        chunk.set(local, m_blocks.leaves);
                }
            }
        }

        // Trunk
        for (int i = 0; i < treeHeight; i++) chunk.set(base + glm::ivec3(0, i, 0) - origin, m_blocks.log);
    }
}

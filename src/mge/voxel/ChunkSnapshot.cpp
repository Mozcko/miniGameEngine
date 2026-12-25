#include <mge/voxel/ChunkSnapshot.h>

#include <mge/voxel/VoxelWorld.h>

#include <algorithm>
#include <utility>

namespace mge {

    ChunkSnapshot ChunkSnapshot::capture(const VoxelWorld& world, const ChunkCoord& coord,
                                         ChunkSnapshot reuse) {
        if (!world.isLoaded(coord)) return {};
        ChunkSnapshot snapshot = std::move(reuse);
        snapshot.m_coord = coord;
        snapshot.m_blocks.resize(static_cast<std::size_t>(kPaddedSize) * kPaddedSize * kPaddedSize);

        // The 27 chunks of the 3×3×3 cube (one map lookup each, instead of one per block)
        const ChunkData* chunks[3][3][3];
        for (int dy = -1; dy <= 1; dy++)
            for (int dz = -1; dz <= 1; dz++)
                for (int dx = -1; dx <= 1; dx++)
                    chunks[dy + 1][dz + 1][dx + 1] = world.chunk({coord.x + dx, coord.y + dy, coord.z + dz});

        // Row by row along x: a block of the chunk on the left, 16 in the middle and one on the right
        const auto side = [](int local) { return local < 0 ? 0 : (local < kChunkSize ? 1 : 2); };
        BlockId* out = snapshot.m_blocks.data();
        for (int y = -1; y <= kChunkSize; y++) {
            for (int z = -1; z <= kChunkSize; z++, out += kPaddedSize) {
                const ChunkData* const* row = chunks[side(y)][side(z)];
                const auto first = static_cast<std::size_t>(
                    ChunkData::index(0, floorMod(y, kChunkSize), floorMod(z, kChunkSize)));
                out[0] = row[0] ? row[0]->blocks()[first + kChunkSize - 1] : kAir;
                if (row[1]) {
                    std::copy_n(row[1]->blocks().data() + first, kChunkSize, out + 1);
                } else {
                    std::fill_n(out + 1, kChunkSize, kAir);
                }
                out[kChunkSize + 1] = row[2] ? row[2]->blocks()[first] : kAir;
            }
        }
        return snapshot;
    }
}

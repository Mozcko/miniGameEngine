#pragma once

#include <mge/core/Json.h>
#include <mge/voxel/Block.h>
#include <mge/voxel/Chunk.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

// Player edits to a generated voxel world (#208): the blocks that differ from what the generator makes, kept
// per chunk. Re-applied whenever a chunk is (re)generated, so edits survive unloading, and saved as chunk
// deltas with a palette of block names (IDs may change between versions of a game).
//
//     streamer.onChunkInserted([&](const ChunkCoord& c, ChunkData& data) { edits.apply(c, data); });
//     if (world.setBlock(pos, id)) edits.record(pos, id);
//     save: edits.toJson(registry)   load: edits.fromJson(json, registry); edits.applyToWorld(world);
namespace mge {

    class VoxelWorld;

    class BlockEdits {
    public:
        // Last write to a block wins
        void record(const glm::ivec3& block, BlockId id);
        // Writes the chunk's edits into freshly generated data
        void apply(const ChunkCoord& coord, ChunkData& data) const;
        // Writes every edit into the chunks currently loaded in `world` (after loading a save); returns how
        // many blocks changed
        std::size_t applyToWorld(VoxelWorld& world) const;
        // Regenerates every loaded chunk with the world's generator plus these edits (after loading a save:
        // also reverts edits the save doesn't have). Changed chunks and their neighbours are marked dirty.
        // Returns how many chunks changed.
        std::size_t regenerateLoaded(VoxelWorld& world) const;

        std::size_t size() const;
        std::size_t chunkCount() const { return m_chunks.size(); }
        bool empty() const { return m_chunks.empty(); }
        void clear() { m_chunks.clear(); }

        // {"palette": ["air", "stone", …], "chunks": [{"chunk": [x, y, z], "blocks": [[localIndex,
        // paletteIndex], …]}]}
        json::Value toJson(const BlockRegistry& registry) const;
        // Replaces the edits. Blocks whose name isn't registered are skipped (counted in `skipped`). False on
        // a malformed value.
        bool fromJson(const json::Value& value, const BlockRegistry& registry,
                      std::size_t* skipped = nullptr);

    private:
        std::unordered_map<ChunkCoord, std::vector<std::pair<std::uint16_t, BlockId>>, ChunkCoordHash>
            m_chunks;
    };

} // namespace mge

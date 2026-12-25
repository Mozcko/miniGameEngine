#include <mge/voxel/VoxelWorld.h>

#include <utility>

namespace mge {

    VoxelWorld::VoxelWorld(const BlockRegistry& registry, std::unique_ptr<TerrainGenerator> generator)
        : m_registry(registry), m_generator(std::move(generator)) {}

    ChunkData& VoxelWorld::loadChunk(const ChunkCoord& coord) {
        auto it = m_chunks.find(coord);
        if (it != m_chunks.end()) return it->second->data;
        ChunkData data;
        if (m_generator) m_generator->generate(coord, data);
        return insertChunk(coord, data);
    }

    ChunkData& VoxelWorld::insertChunk(const ChunkCoord& coord, const ChunkData& data) {
        auto it = m_chunks.find(coord);
        if (it != m_chunks.end()) return it->second->data;
        std::unique_ptr<Entry> owned = takeEntry();
        Entry& entry = *owned;
        entry.data = data;
        entry.coord = coord;
        m_chunks.emplace(coord, std::move(owned));
        m_revision++;
        markDirty(entry);
        markFaceNeighboursDirty(coord);
        return entry.data;
    }

    void VoxelWorld::unloadChunk(const ChunkCoord& coord) {
        auto it = m_chunks.find(coord);
        if (it == m_chunks.end()) return;
        clearDirty(*it->second);
        if (m_pool.size() < kMaxPooled) m_pool.push_back(std::move(it->second)); // Memory is reused
        m_chunks.erase(it);
        m_revision++;
    }

    std::unique_ptr<VoxelWorld::Entry> VoxelWorld::takeEntry() {
        if (m_pool.empty()) return std::make_unique<Entry>();
        std::unique_ptr<Entry> entry = std::move(m_pool.back());
        m_pool.pop_back();
        m_reused++;
        return entry;
    }

    ChunkData* VoxelWorld::chunk(const ChunkCoord& coord) {
        auto it = m_chunks.find(coord);
        return it == m_chunks.end() ? nullptr : &it->second->data;
    }

    const ChunkData* VoxelWorld::chunk(const ChunkCoord& coord) const {
        auto it = m_chunks.find(coord);
        return it == m_chunks.end() ? nullptr : &it->second->data;
    }

    std::vector<ChunkCoord> VoxelWorld::loadedChunks() const {
        std::vector<ChunkCoord> coords;
        coords.reserve(m_chunks.size());
        for (const auto& pair : m_chunks) coords.push_back(pair.first);
        return coords;
    }

    BlockId VoxelWorld::getBlock(const glm::ivec3& block) const {
        const ChunkData* data = chunk(chunkOf(block));
        return data ? data->get(localOf(block)) : kAir;
    }

    bool VoxelWorld::setBlock(const glm::ivec3& block, BlockId id) {
        const ChunkCoord coord = chunkOf(block);
        ChunkData* data = chunk(coord);
        if (!data) return false;
        const glm::ivec3 local = localOf(block);
        data->set(local, id);
        markDirty(coord);

        // Block on a border: the neighbour's mesh on that side also inspects it
        // (diagonal neighbours are excluded: corner AO may remain stale until the next remesh)
        for (int axis = 0; axis < 3; axis++) {
            if (local[axis] == 0) {
                ChunkCoord n = coord;
                (axis == 0 ? n.x : axis == 1 ? n.y : n.z) -= 1;
                markDirty(n);
            } else if (local[axis] == kChunkSize - 1) {
                ChunkCoord n = coord;
                (axis == 0 ? n.x : axis == 1 ? n.y : n.z) += 1;
                markDirty(n);
            }
        }
        return true;
    }

    void VoxelWorld::markFaceNeighboursDirty(const ChunkCoord& coord) {
        markDirty({coord.x - 1, coord.y, coord.z});
        markDirty({coord.x + 1, coord.y, coord.z});
        markDirty({coord.x, coord.y - 1, coord.z});
        markDirty({coord.x, coord.y + 1, coord.z});
        markDirty({coord.x, coord.y, coord.z - 1});
        markDirty({coord.x, coord.y, coord.z + 1});
    }

    bool VoxelWorld::isDirty(const ChunkCoord& coord) const {
        auto it = m_chunks.find(coord);
        return it != m_chunks.end() && it->second->dirtyIndex != kNotDirty;
    }

    void VoxelWorld::markDirty(const ChunkCoord& coord) {
        auto it = m_chunks.find(coord);
        if (it != m_chunks.end()) markDirty(*it->second);
    }

    void VoxelWorld::markDirty(Entry& entry) {
        if (entry.dirtyIndex != kNotDirty) return;
        entry.dirtyIndex = m_dirty.size();
        m_dirty.push_back(&entry);
    }

    void VoxelWorld::clearDirty(const ChunkCoord& coord) {
        auto it = m_chunks.find(coord);
        if (it != m_chunks.end()) clearDirty(*it->second);
    }

    void VoxelWorld::clearDirty(Entry& entry) {
        if (entry.dirtyIndex == kNotDirty) return;
        m_dirty.back()->dirtyIndex = entry.dirtyIndex; // The last one takes its place
        m_dirty[entry.dirtyIndex] = m_dirty.back();
        m_dirty.pop_back();
        entry.dirtyIndex = kNotDirty;
    }

    std::vector<ChunkCoord> VoxelWorld::dirtyChunks() const {
        std::vector<ChunkCoord> coords;
        coords.reserve(m_dirty.size());
        eachDirty([&](const ChunkCoord& coord) { coords.push_back(coord); });
        return coords;
    }
}

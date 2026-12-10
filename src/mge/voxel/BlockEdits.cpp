#include <mge/voxel/BlockEdits.h>

#include <mge/voxel/VoxelWorld.h>

#include <algorithm>
#include <map>
#include <optional>

namespace mge {

    namespace {
        glm::ivec3 localFromIndex(std::uint16_t index) {
            const int i = index;
            return {i % kChunkSize, i / (kChunkSize * kChunkSize), (i / kChunkSize) % kChunkSize};
        }
    } // namespace

    void BlockEdits::record(const glm::ivec3& block, BlockId id) {
        const glm::ivec3 local = localOf(block);
        const auto index = static_cast<std::uint16_t>(ChunkData::index(local.x, local.y, local.z));
        auto& list = m_chunks[chunkOf(block)];
        for (auto& entry : list) {
            if (entry.first == index) {
                entry.second = id;
                return;
            }
        }
        list.emplace_back(index, id);
    }

    void BlockEdits::apply(const ChunkCoord& coord, ChunkData& data) const {
        const auto it = m_chunks.find(coord);
        if (it == m_chunks.end()) return;
        for (const auto& [index, id] : it->second) data.set(localFromIndex(index), id);
    }

    std::size_t BlockEdits::applyToWorld(VoxelWorld& world) const {
        std::size_t changed = 0;
        for (const auto& [coord, list] : m_chunks) {
            if (!world.isLoaded(coord)) continue;
            const glm::ivec3 origin = chunkOrigin(coord);
            for (const auto& [index, id] : list)
                if (world.setBlock(origin + localFromIndex(index), id)) ++changed;
        }
        return changed;
    }

    std::size_t BlockEdits::regenerateLoaded(VoxelWorld& world) const {
        std::size_t changed = 0;
        for (const ChunkCoord& coord : world.loadedChunks()) {
            ChunkData fresh;
            if (world.generator()) world.generator()->generate(coord, fresh);
            apply(coord, fresh);
            ChunkData* current = world.chunk(coord);
            if (!current || current->blocks() == fresh.blocks()) continue;
            *current = fresh;
            world.markDirty(coord);
            for (const ChunkCoord& n :
                 {ChunkCoord{coord.x + 1, coord.y, coord.z}, ChunkCoord{coord.x - 1, coord.y, coord.z},
                  ChunkCoord{coord.x, coord.y + 1, coord.z}, ChunkCoord{coord.x, coord.y - 1, coord.z},
                  ChunkCoord{coord.x, coord.y, coord.z + 1}, ChunkCoord{coord.x, coord.y, coord.z - 1}})
                world.markDirty(n);
            ++changed;
        }
        return changed;
    }

    std::size_t BlockEdits::size() const {
        std::size_t total = 0;
        for (const auto& [coord, list] : m_chunks) total += list.size();
        return total;
    }

    json::Value BlockEdits::toJson(const BlockRegistry& registry) const {
        // Palette of the IDs in use, by name; chunks sorted for stable output
        std::map<BlockId, int> paletteIndex;
        json::Value::Array palette;
        std::vector<ChunkCoord> coords;
        for (const auto& [coord, list] : m_chunks) {
            coords.push_back(coord);
            for (const auto& [index, id] : list) {
                if (paletteIndex.count(id)) continue;
                paletteIndex[id] = static_cast<int>(palette.size());
                palette.emplace_back(registry.get(id).name);
            }
        }
        std::sort(coords.begin(), coords.end(), [](const ChunkCoord& a, const ChunkCoord& b) {
            return std::tie(a.x, a.y, a.z) < std::tie(b.x, b.y, b.z);
        });
        json::Value::Array chunks;
        for (const ChunkCoord& coord : coords) {
            json::Value::Array blocks;
            for (const auto& [index, id] : m_chunks.at(coord))
                blocks.emplace_back(json::Value::Array{json::Value(static_cast<double>(index)),
                                                       json::Value(static_cast<double>(paletteIndex[id]))});
            json::Value::Object chunk;
            chunk["chunk"] =
                json::Value::Array{json::Value(coord.x), json::Value(coord.y), json::Value(coord.z)};
            chunk["blocks"] = std::move(blocks);
            chunks.emplace_back(std::move(chunk));
        }
        json::Value::Object out;
        out["palette"] = std::move(palette);
        out["chunks"] = std::move(chunks);
        return out;
    }

    bool BlockEdits::fromJson(const json::Value& value, const BlockRegistry& registry, std::size_t* skipped) {
        if (skipped) *skipped = 0;
        if (!value.isObject() || !value["palette"].isArray() || !value["chunks"].isArray()) return false;
        std::vector<std::optional<BlockId>> ids;
        for (const json::Value& name : value["palette"].asArray())
            ids.push_back(name.isString() ? registry.find(name.asString()) : std::nullopt);
        decltype(m_chunks) chunks;
        for (const json::Value& chunk : value["chunks"].asArray()) {
            const json::Value& c = chunk["chunk"];
            if (!c.isArray() || c.size() != 3 || !chunk["blocks"].isArray()) return false;
            const ChunkCoord coord{c[0].asInt(), c[1].asInt(), c[2].asInt()};
            auto& list = chunks[coord];
            for (const json::Value& block : chunk["blocks"].asArray()) {
                if (!block.isArray() || block.size() != 2) return false;
                const int index = block[0].asInt(-1);
                const int palette = block[1].asInt(-1);
                if (index < 0 || index >= kChunkVolume || palette < 0 ||
                    palette >= static_cast<int>(ids.size()))
                    return false;
                if (!ids[std::size_t(palette)]) {
                    if (skipped) ++*skipped;
                    continue;
                }
                list.emplace_back(static_cast<std::uint16_t>(index), *ids[std::size_t(palette)]);
            }
            if (list.empty()) chunks.erase(coord); // Every block in it was skipped
        }
        m_chunks = std::move(chunks);
        return true;
    }

} // namespace mge

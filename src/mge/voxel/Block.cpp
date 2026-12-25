#include <mge/voxel/Block.h>

#include <mge/core/Log.h>

namespace mge {

    namespace {
        std::uint8_t traitsOf(const BlockDesc& desc) {
            unsigned traits = static_cast<unsigned>(desc.renderLayer()) << BlockRegistry::kLayerShift;
            if (desc.shape == BlockShape::Cube) traits |= BlockRegistry::kCube;
            if (desc.shape == BlockShape::Cube && desc.opaque) traits |= BlockRegistry::kCovers;
            if (desc.shape == BlockShape::Cross) traits |= BlockRegistry::kCross;
            if (desc.textured()) traits |= BlockRegistry::kTextured;
            return static_cast<std::uint8_t>(traits);
        }
    }

    BlockDesc& BlockDesc::setTile(int tile) {
        tiles.fill(tile);
        return *this;
    }

    BlockDesc& BlockDesc::setTiles(int top, int bottom, int sides) {
        tiles.fill(sides);
        tiles[static_cast<int>(BlockFace::Top)] = top;
        tiles[static_cast<int>(BlockFace::Bottom)] = bottom;
        return *this;
    }

    bool BlockDesc::textured() const {
        for (int tile : tiles)
            if (tile >= 0) return true;
        return false;
    }

    BlockRegistry::BlockRegistry() {
        BlockDesc air;
        air.name = "air";
        air.solid = false;
        air.opaque = false;
        air.shape = BlockShape::None;
        air.color = glm::vec4(0.0f);
        m_traits.push_back(traitsOf(air));
        m_blocks.push_back(std::move(air));
    }

    BlockId BlockRegistry::add(BlockDesc desc) {
        MGE_ASSERT(m_blocks.size() < 0xFFFF, "BlockRegistry is full");
        MGE_ASSERT(!find(desc.name).has_value(), "Duplicate block name: ", desc.name);
        m_traits.push_back(traitsOf(desc));
        m_blocks.push_back(std::move(desc));
        return static_cast<BlockId>(m_blocks.size() - 1);
    }

    const BlockDesc& BlockRegistry::get(BlockId id) const {
        MGE_ASSERT(id < m_blocks.size(), "Unknown BlockId: ", id);
        return id < m_blocks.size() ? m_blocks[id] : m_blocks[kAir];
    }

    std::optional<BlockId> BlockRegistry::find(const std::string& name) const {
        for (std::size_t i = 0; i < m_blocks.size(); i++)
            if (m_blocks[i].name == name) return static_cast<BlockId>(i);
        return std::nullopt;
    }

    UvRect TextureAtlas::tileUv(int tile) const {
        const int col = tile % columns;
        const int row = tile / columns;
        const float du = 1.0f / static_cast<float>(columns);
        const float dv = 1.0f / static_cast<float>(rows);
        // Images are loaded with row 0 at the top: V is inverted
        return {{col * du, 1.0f - (row + 1) * dv}, {(col + 1) * du, 1.0f - row * dv}};
    }
}

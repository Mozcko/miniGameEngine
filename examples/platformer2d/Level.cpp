#include <examples/platformer2d/Level.h>

#include <mge/core/Assets.h>

#include <algorithm>
#include <fstream>
#include <sstream>

namespace platformer {

    Tile Level::at(int x, int y) const {
        return static_cast<Tile>(map.get(kTerrainLayer, {x, y})); // 0 = Empty outside the map
    }

    bool Level::solid(int x, int y) const {
        const Tile tile = at(x, y);
        return tile != Tile::Empty && tile != Tile::Water;
    }

    namespace {
        bool fail(std::string* error, std::string message) {
            if (error) *error = std::move(message);
            return false;
        }

        // One cell from the file. false = unknown character
        bool readCell(char c, int x, int y, Level& level) {
            Tile tile = Tile::Empty;
            switch (c) {
            case '.': break;
            case 'G': tile = Tile::Ground; break;
            case 'D': tile = Tile::Dirt; break;
            case '[': tile = Tile::BridgeLeft; break;
            case '-': tile = Tile::Bridge; break;
            case ']': tile = Tile::BridgeRight; break;
            case '1':
            case '2': tile = Tile::Pillar; break;
            case 'I': tile = Tile::Ice; break;
            case 'S': tile = Tile::Snow; break;
            case 's': tile = Tile::SnowDirt; break;
            case '~': tile = Tile::Water; break;
            case '@': level.spawn = {x, y}; break;
            case '?': level.items.push_back({{x, y}, ItemKind::Coin}); break;
            case '!': level.items.push_back({{x, y}, ItemKind::Special}); break;
            case 'E': level.enemies.push_back({x, y}); break;
            default: return false;
            }
            level.map.set(Level::kTerrainLayer, {x, y}, static_cast<mge::TileId>(tile));
            return true;
        }
    }

    std::optional<Level> parseLevel(std::string_view text, std::string* error) {
        std::vector<std::string_view> lines;
        for (std::size_t start = 0; start <= text.size();) {
            std::size_t end = text.find('\n', start);
            if (end == std::string_view::npos) end = text.size();
            std::string_view line = text.substr(start, end - start);
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            lines.push_back(line);
            start = end + 1;
        }
        while (!lines.empty() && lines.back().empty()) lines.pop_back();

        Level level;
        constexpr std::string_view kBiome = "#BIOME ";
        if (!lines.empty() && lines.front().substr(0, kBiome.size()) == kBiome) {
            level.biome = std::string(lines.front().substr(kBiome.size()));
            lines.erase(lines.begin());
        }
        if (lines.empty()) {
            fail(error, "level has no rows");
            return std::nullopt;
        }
        level.height = int(lines.size());
        for (std::string_view line : lines) level.width = std::max(level.width, int(line.size()));
        level.map = mge::Tilemap({level.width, level.height}, {kTilePixels, kTilePixels});
        level.map.addLayer("terrain");

        bool hasSpawn = false;
        for (int y = 0; y < level.height; y++)
            for (int x = 0; x < int(lines[std::size_t(y)].size()); x++) {
                const char c = lines[std::size_t(y)][std::size_t(x)];
                if (c == '@') hasSpawn = true;
                if (!readCell(c, x, y, level)) {
                    fail(error, std::string("unknown character '") + c + "' at row " + std::to_string(y + 1) +
                                    ", column " + std::to_string(x + 1));
                    return std::nullopt;
                }
            }
        if (!hasSpawn) {
            fail(error, "level has no '@' (player spawn)");
            return std::nullopt;
        }
        return level;
    }

    std::optional<Level> loadLevel(const std::filesystem::path& path, std::string* error) {
        const std::filesystem::path full = path.is_absolute() ? path : mge::assetPath(path.generic_string());
        std::ifstream file(full);
        if (!file) {
            fail(error, "failed to open " + full.string());
            return std::nullopt;
        }
        std::stringstream text;
        text << file.rdbuf();
        return parseLevel(text.str(), error);
    }
}

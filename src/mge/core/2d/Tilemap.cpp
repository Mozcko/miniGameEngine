#include <mge/core/2d/Tilemap.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace mge {

    const MapObject* ObjectLayer::find(std::string_view objectName) const {
        for (const MapObject& object : objects) {
            if (object.name == objectName) {
                return &object;
            }
        }
        return nullptr;
    }

    glm::ivec4 Tileset::tileRect(int localId) const {
        const int cols = std::max(columns, 1);
        const glm::ivec2 cell(localId % cols, localId / cols);
        const glm::ivec2 pos = glm::ivec2(margin) + cell * (tileSize + glm::ivec2(spacing));
        return {pos.x, pos.y, tileSize.x, tileSize.y};
    }

    Tilemap::Tilemap(glm::ivec2 size, glm::ivec2 tileSize, int chunkSize)
        : m_size(glm::max(size, glm::ivec2(0))), m_tileSize(glm::max(tileSize, glm::ivec2(1))),
          m_chunkSize(std::max(chunkSize, 1)) {
        m_chunks = (m_size + m_chunkSize - 1) / m_chunkSize;
        m_dirty.assign(static_cast<std::size_t>(m_chunks.x * m_chunks.y), 1);
    }

    int Tilemap::addLayer(const std::string& name) {
        TileLayer layer;
        layer.name = name;
        layer.tiles.assign(static_cast<std::size_t>(m_size.x * m_size.y), 0);
        m_layers.push_back(std::move(layer));
        markAllDirty();
        return static_cast<int>(m_layers.size()) - 1;
    }

    int Tilemap::layerIndex(std::string_view name) const {
        for (std::size_t i = 0; i < m_layers.size(); ++i) {
            if (m_layers[i].name == name) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    TileId Tilemap::get(int layerIndex, glm::ivec2 tile) const {
        if (!inBounds(tile) || layerIndex < 0 || layerIndex >= layerCount()) {
            return 0;
        }
        return m_layers[static_cast<std::size_t>(layerIndex)]
            .tiles[static_cast<std::size_t>(tile.y * m_size.x + tile.x)];
    }

    void Tilemap::set(int layerIndex, glm::ivec2 tile, TileId id) {
        if (!inBounds(tile) || layerIndex < 0 || layerIndex >= layerCount()) {
            return;
        }
        TileId& slot = m_layers[static_cast<std::size_t>(layerIndex)]
                           .tiles[static_cast<std::size_t>(tile.y * m_size.x + tile.x)];
        if (slot == id) {
            return;
        }
        slot = id;
        // This chunk and, on a chunk edge, the neighbours whose autotiles may depend on it
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                const glm::ivec2 n = tile + glm::ivec2(dx, dy);
                if (!inBounds(n)) continue;
                const glm::ivec2 c = chunkOf(n);
                m_dirty[static_cast<std::size_t>(c.y * m_chunks.x + c.x)] = 1;
            }
        }
    }

    void Tilemap::fill(int layerIndex, glm::ivec2 from, glm::ivec2 to, TileId id) {
        const glm::ivec2 lo = glm::max(glm::min(from, to), glm::ivec2(0));
        const glm::ivec2 hi = glm::min(glm::max(from, to), m_size - 1);
        for (int y = lo.y; y <= hi.y; ++y) {
            for (int x = lo.x; x <= hi.x; ++x) set(layerIndex, {x, y}, id);
        }
    }

    bool Tilemap::chunkDirty(glm::ivec2 chunk) const {
        if (chunk.x < 0 || chunk.y < 0 || chunk.x >= m_chunks.x || chunk.y >= m_chunks.y) {
            return false;
        }
        return m_dirty[static_cast<std::size_t>(chunk.y * m_chunks.x + chunk.x)] != 0;
    }

    std::vector<glm::ivec2> Tilemap::takeDirtyChunks() {
        std::vector<glm::ivec2> out;
        for (int y = 0; y < m_chunks.y; ++y) {
            for (int x = 0; x < m_chunks.x; ++x) {
                std::uint8_t& flag = m_dirty[static_cast<std::size_t>(y * m_chunks.x + x)];
                if (flag != 0) {
                    out.push_back({x, y});
                    flag = 0;
                }
            }
        }
        return out;
    }

    void Tilemap::markAllDirty() {
        std::fill(m_dirty.begin(), m_dirty.end(), std::uint8_t{1});
    }

    namespace {
        bool staggered(int row, bool odd) {
            const bool isOdd = (row & 1) != 0;
            return odd ? isOdd : !isOdd;
        }
    } // namespace

    glm::vec2 Tilemap::tileOrigin(glm::ivec2 tile) const {
        const glm::vec2 ts(m_tileSize);
        switch (projection) {
        case TileProjection::Orthogonal: return glm::vec2(tile) * ts;
        case TileProjection::Isometric: {
            const float originX = static_cast<float>(m_size.y) * ts.x * 0.5f;
            return {originX + static_cast<float>(tile.x - tile.y) * ts.x * 0.5f - ts.x * 0.5f,
                    static_cast<float>(tile.x + tile.y) * ts.y * 0.5f};
        }
        case TileProjection::Hexagonal: {
            const float rowHeight = (ts.y + static_cast<float>(hexSideLength)) * 0.5f;
            const float shift = staggered(tile.y, staggerOdd) ? ts.x * 0.5f : 0.0f;
            return {static_cast<float>(tile.x) * ts.x + shift, static_cast<float>(tile.y) * rowHeight};
        }
        }
        return {};
    }

    glm::vec2 Tilemap::tileCenter(glm::ivec2 tile) const {
        return tileOrigin(tile) + glm::vec2(m_tileSize) * 0.5f;
    }

    glm::ivec2 Tilemap::worldToTile(const glm::vec2& world) const {
        const glm::vec2 ts(m_tileSize);
        switch (projection) {
        case TileProjection::Orthogonal: return glm::ivec2(glm::floor(world / ts));
        case TileProjection::Isometric: {
            const float originX = static_cast<float>(m_size.y) * ts.x * 0.5f;
            const float fx = (world.x - originX) / (ts.x * 0.5f);
            const float fy = world.y / (ts.y * 0.5f);
            return {static_cast<int>(std::floor((fy + fx) * 0.5f)),
                    static_cast<int>(std::floor((fy - fx) * 0.5f))};
        }
        case TileProjection::Hexagonal: {
            // Nearest centre among the cells around the guess (hex cells are the Voronoi cells of centres)
            const float rowHeight = (ts.y + static_cast<float>(hexSideLength)) * 0.5f;
            const int row = static_cast<int>(std::floor(world.y / rowHeight));
            const int col = static_cast<int>(std::floor(world.x / ts.x));
            glm::ivec2 best(col, row);
            float bestDist = std::numeric_limits<float>::max();
            for (int r = row - 1; r <= row + 1; ++r) {
                for (int c = col - 1; c <= col + 1; ++c) {
                    const glm::vec2 d = tileCenter({c, r}) - world;
                    const float dist = glm::dot(d, d);
                    if (dist < bestDist) {
                        bestDist = dist;
                        best = {c, r};
                    }
                }
            }
            return best;
        }
        }
        return {};
    }

    glm::vec2 Tilemap::pixelSize() const {
        const glm::vec2 ts(m_tileSize);
        const glm::vec2 n(m_size);
        switch (projection) {
        case TileProjection::Orthogonal: return n * ts;
        case TileProjection::Isometric: return {(n.x + n.y) * ts.x * 0.5f, (n.x + n.y) * ts.y * 0.5f};
        case TileProjection::Hexagonal: {
            const float rowHeight = (ts.y + static_cast<float>(hexSideLength)) * 0.5f;
            return {n.x * ts.x + (m_size.y > 1 ? ts.x * 0.5f : 0.0f),
                    n.y > 0 ? (n.y - 1.0f) * rowHeight + ts.y : 0.0f};
        }
        }
        return {};
    }

    void Tilemap::visibleRange(const Rect2& area, glm::ivec2& min, glm::ivec2& max) const {
        if (projection == TileProjection::Orthogonal) {
            min = worldToTile(area.min);
            max = worldToTile(area.max);
        } else {
            const glm::ivec2 corners[4] = {worldToTile(area.min), worldToTile(area.max),
                                           worldToTile({area.min.x, area.max.y}),
                                           worldToTile({area.max.x, area.min.y})};
            min = corners[0];
            max = corners[0];
            for (const glm::ivec2& c : corners) {
                min = glm::min(min, c);
                max = glm::max(max, c);
            }
            min -= 1;
            max += 1;
        }
        min = glm::max(min, glm::ivec2(0));
        max = glm::min(max, m_size - 1);
    }

    const Tileset* Tilemap::tilesetFor(TileId id) const {
        const TileId plain = id & kTileIdMask;
        if (plain == 0) {
            return nullptr;
        }
        // Tilesets are ordered by firstId: the owner is the last one starting at or below the id
        const Tileset* owner = nullptr;
        for (const Tileset& ts : tilesets) {
            if (ts.firstId <= plain && (!owner || ts.firstId >= owner->firstId)) {
                owner = &ts;
            }
        }
        return owner && owner->owns(plain) ? owner : nullptr;
    }

    TileId Tilemap::animatedTile(TileId id, float time) const {
        const Tileset* ts = tilesetFor(id);
        if (!ts || ts->animations.empty()) {
            return id;
        }
        const auto it = ts->animations.find(static_cast<int>((id & kTileIdMask) - ts->firstId));
        if (it == ts->animations.end() || it->second.empty()) {
            return id;
        }
        float total = 0.0f;
        for (const TileAnimationFrame& f : it->second) total += std::max(f.duration, 0.0f);
        if (total <= 0.0f) {
            return id;
        }
        float t = std::fmod(std::max(time, 0.0f), total);
        for (const TileAnimationFrame& f : it->second) {
            if (t < f.duration) {
                return (f.tile & kTileIdMask) | (id & kTileFlags);
            }
            t -= std::max(f.duration, 0.0f);
        }
        return (it->second.back().tile & kTileIdMask) | (id & kTileFlags);
    }

    const json::Value& Tilemap::tileProperties(TileId id) const {
        static const json::Value kNull;
        const Tileset* ts = tilesetFor(id);
        if (!ts) return kNull;
        const auto it = ts->tileProperties.find(static_cast<int>((id & kTileIdMask) - ts->firstId));
        return it == ts->tileProperties.end() ? kNull : it->second;
    }

    const ObjectLayer* Tilemap::objectLayer(std::string_view name) const {
        for (const ObjectLayer& layer : objectLayers) {
            if (layer.name == name) return &layer;
        }
        return nullptr;
    }

    // ---- Tiled import -------------------------------------------------------------------------------------

    namespace {

        TileId toTileId(const json::Value& v) {
            const double n = v.asNumber();
            return n > 0.0 && n < 4294967296.0 ? static_cast<TileId>(static_cast<std::uint64_t>(n)) : 0u;
        }

        json::Value readProperties(const json::Value& list) {
            json::Value out(json::Value::Object{});
            for (const json::Value& p : list.asArray()) {
                const std::string name = p.string("name");
                if (!name.empty()) out.object()[name] = p["value"];
            }
            return out;
        }

        glm::vec4 readColor(const std::string& s) {
            if (s.size() != 7 && s.size() != 9) return glm::vec4(0.0f);
            auto byte = [&](std::size_t at) {
                return static_cast<float>(std::stoi(s.substr(at, 2), nullptr, 16)) / 255.0f;
            };
            if (s.size() == 7) return {byte(1), byte(3), byte(5), 1.0f};
            return {byte(3), byte(5), byte(7), byte(1)}; // #AARRGGBB
        }

        bool decodeBase64(const std::string& in, std::vector<std::uint8_t>& out) {
            auto value = [](char c) -> int {
                if (c >= 'A' && c <= 'Z') return c - 'A';
                if (c >= 'a' && c <= 'z') return c - 'a' + 26;
                if (c >= '0' && c <= '9') return c - '0' + 52;
                if (c == '+') return 62;
                if (c == '/') return 63;
                return -1;
            };
            std::uint32_t buffer = 0;
            int bits = 0;
            for (const char c : in) {
                if (c == '=' || c == '\n' || c == '\r' || c == ' ') continue;
                const int v = value(c);
                if (v < 0) return false;
                buffer = (buffer << 6) | static_cast<std::uint32_t>(v);
                bits += 6;
                if (bits >= 8) {
                    bits -= 8;
                    out.push_back(static_cast<std::uint8_t>((buffer >> bits) & 0xFF));
                }
            }
            return true;
        }

        MapObject readObject(const json::Value& o) {
            MapObject object;
            object.id = o.integer("id");
            object.name = o.string("name");
            object.type = o.string("type", o.string("class"));
            object.position = {static_cast<float>(o.number("x")), static_cast<float>(o.number("y"))};
            object.size = {static_cast<float>(o.number("width")), static_cast<float>(o.number("height"))};
            object.rotation = static_cast<float>(o.number("rotation"));
            object.tile = toTileId(o["gid"]);
            object.point = o.boolean("point");
            const json::Value& poly = o.contains("polygon") ? o["polygon"] : o["polyline"];
            for (const json::Value& p : poly.asArray()) {
                object.polygon.push_back(
                    {static_cast<float>(p.number("x")), static_cast<float>(p.number("y"))});
            }
            object.properties = readProperties(o["properties"]);
            return object;
        }

        struct Importer {
            Tilemap& map;
            std::string& error;

            bool layers(const json::Value& list, glm::vec2 offset, bool parentVisible) {
                for (const json::Value& l : list.asArray()) {
                    const std::string type = l.string("type");
                    const glm::vec2 here = offset + glm::vec2(static_cast<float>(l.number("offsetx")),
                                                              static_cast<float>(l.number("offsety")));
                    const bool visible = parentVisible && l.boolean("visible", true);
                    if (type == "group") {
                        if (!layers(l["layers"], here, visible)) return false;
                    } else if (type == "tilelayer") {
                        if (!tileLayer(l, here, visible)) return false;
                    } else if (type == "objectgroup") {
                        ObjectLayer layer;
                        layer.name = l.string("name");
                        layer.visible = visible;
                        layer.properties = readProperties(l["properties"]);
                        for (const json::Value& o : l["objects"].asArray()) {
                            MapObject object = readObject(o);
                            object.position += here;
                            layer.objects.push_back(std::move(object));
                        }
                        map.objectLayers.push_back(std::move(layer));
                    } // Image layers are ignored
                }
                return true;
            }

            bool tileLayer(const json::Value& l, glm::vec2 offset, bool visible) {
                if (l.contains("chunks")) {
                    error = "infinite maps are not supported (uncheck \"Infinite\" in Tiled)";
                    return false;
                }
                const int index = map.addLayer(l.string("name"));
                TileLayer& layer = map.layer(index);
                layer.visible = visible;
                layer.opacity = static_cast<float>(l.number("opacity", 1.0));
                layer.offset = offset;
                layer.parallax = {static_cast<float>(l.number("parallaxx", 1.0)),
                                  static_cast<float>(l.number("parallaxy", 1.0))};
                layer.properties = readProperties(l["properties"]);

                const int w = l.integer("width", map.size().x);
                const int h = l.integer("height", map.size().y);
                std::vector<TileId> data;
                const json::Value& raw = l["data"];
                if (l.string("encoding") == "base64") {
                    if (!l.string("compression").empty()) {
                        error = "compressed tile layers are not supported (use CSV or uncompressed base64)";
                        return false;
                    }
                    std::vector<std::uint8_t> bytes;
                    if (!decodeBase64(raw.asString(), bytes)) {
                        error = "invalid base64 in layer \"" + layer.name + "\"";
                        return false;
                    }
                    for (std::size_t i = 0; i + 3 < bytes.size(); i += 4) {
                        data.push_back(static_cast<TileId>(bytes[i]) |
                                       (static_cast<TileId>(bytes[i + 1]) << 8) |
                                       (static_cast<TileId>(bytes[i + 2]) << 16) |
                                       (static_cast<TileId>(bytes[i + 3]) << 24));
                    }
                } else {
                    for (const json::Value& v : raw.asArray()) data.push_back(toTileId(v));
                }
                for (int y = 0; y < std::min(h, map.size().y); ++y) {
                    for (int x = 0; x < std::min(w, map.size().x); ++x) {
                        const auto i = static_cast<std::size_t>(y * w + x);
                        if (i < data.size()) {
                            layer.tiles[static_cast<std::size_t>(y * map.size().x + x)] = data[i];
                        }
                    }
                }
                return true;
            }

            void tileset(const json::Value& t) {
                Tileset ts;
                ts.firstId = toTileId(t["firstgid"]);
                if (t.contains("source")) {
                    ts.name = t.string("source"); // External .tsj: not loaded
                    map.tilesets.push_back(std::move(ts));
                    return;
                }
                ts.name = t.string("name");
                ts.tileCount = t.integer("tilecount");
                ts.columns = std::max(t.integer("columns", 1), 1);
                ts.tileSize = {t.integer("tilewidth", map.tileSize().x),
                               t.integer("tileheight", map.tileSize().y)};
                ts.image = t.string("image");
                ts.imageSize = {t.integer("imagewidth"), t.integer("imageheight")};
                ts.margin = t.integer("margin");
                ts.spacing = t.integer("spacing");
                for (const json::Value& tile : t["tiles"].asArray()) {
                    const int id = tile.integer("id");
                    for (const json::Value& f : tile["animation"].asArray()) {
                        ts.animations[id].push_back(
                            {ts.firstId + static_cast<TileId>(f.integer("tileid")),
                             static_cast<float>(f.number("duration", 100.0)) / 1000.0f});
                    }
                    if (tile.contains("properties")) {
                        ts.tileProperties[id] = readProperties(tile["properties"]);
                    }
                }
                map.tilesets.push_back(std::move(ts));
            }
        };

    } // namespace

    std::optional<Tilemap> parseTiledJson(std::string_view text, std::string* error) {
        std::string message;
        auto failWith = [&](const std::string& why) -> std::optional<Tilemap> {
            if (error) *error = why;
            return std::nullopt;
        };
        const json::ParseResult parsed = json::parse(text);
        if (!parsed) {
            return failWith("invalid JSON: " + parsed.error);
        }
        const json::Value& root = *parsed.value;
        if (root.boolean("infinite")) {
            return failWith("infinite maps are not supported (uncheck \"Infinite\" in Tiled)");
        }
        const glm::ivec2 size(root.integer("width"), root.integer("height"));
        const glm::ivec2 tileSize(root.integer("tilewidth"), root.integer("tileheight"));
        if (size.x <= 0 || size.y <= 0 || tileSize.x <= 0 || tileSize.y <= 0) {
            return failWith("missing or invalid width/height/tilewidth/tileheight");
        }
        Tilemap map(size, tileSize);
        const std::string orientation = root.string("orientation", "orthogonal");
        if (orientation == "isometric") {
            map.projection = TileProjection::Isometric;
        } else if (orientation == "hexagonal") {
            if (root.string("staggeraxis", "y") != "y") {
                return failWith("hexagonal maps must stagger rows (stagger axis y)");
            }
            map.projection = TileProjection::Hexagonal;
            map.hexSideLength = root.integer("hexsidelength");
            map.staggerOdd = root.string("staggerindex", "odd") == "odd";
        } else if (orientation != "orthogonal") {
            return failWith("unsupported orientation \"" + orientation + "\"");
        }
        map.backgroundColor = readColor(root.string("backgroundcolor"));
        map.properties = readProperties(root["properties"]);

        Importer importer{map, message};
        for (const json::Value& t : root["tilesets"].asArray()) importer.tileset(t);
        std::sort(map.tilesets.begin(), map.tilesets.end(),
                  [](const Tileset& a, const Tileset& b) { return a.firstId < b.firstId; });
        if (!importer.layers(root["layers"], glm::vec2(0.0f), true)) {
            return failWith(message);
        }
        map.markAllDirty();
        return map;
    }

} // namespace mge

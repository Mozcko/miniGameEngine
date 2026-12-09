#include <doctest/doctest.h>
#include <mge/core/2d/Tilemap.h>

#include <set>
#include <string>
#include <utility>

using namespace mge;

TEST_CASE("Tilemap: layers, edits and dirty chunks") {
    Tilemap map({100, 40}, {16, 16}, 32);
    CHECK(map.chunkCount() == glm::ivec2(4, 2));
    const int ground = map.addLayer("ground");
    const int deco = map.addLayer("deco");
    CHECK(map.layerIndex("deco") == deco);
    CHECK(map.layerIndex("nope") == -1);
    CHECK(map.takeDirtyChunks().size() == 8); // New layers dirty everything
    CHECK(map.takeDirtyChunks().empty());

    map.set(ground, {5, 5}, 7);
    CHECK(map.get(ground, {5, 5}) == 7);
    CHECK(map.get(deco, {5, 5}) == 0);
    CHECK(map.get(ground, {-1, 5}) == 0);
    CHECK(map.get(ground, {100, 0}) == 0);
    map.set(ground, {200, 5}, 3); // Ignored
    CHECK(map.chunkDirty({0, 0}));
    CHECK_FALSE(map.chunkDirty({1, 0}));
    CHECK(map.takeDirtyChunks() == std::vector<glm::ivec2>{{0, 0}});

    map.set(ground, {5, 5}, 7); // Same value: nothing changes
    CHECK(map.takeDirtyChunks().empty());

    // On a chunk corner: the three neighbouring chunks are dirty too (autotiles there may change)
    map.set(ground, {32, 32}, 1);
    const std::vector<glm::ivec2> dirty = map.takeDirtyChunks();
    CHECK(dirty == std::vector<glm::ivec2>{{0, 0}, {1, 0}, {0, 1}, {1, 1}});

    map.fill(deco, {10, 2}, {12, 3}, 9);
    int count = 0;
    for (int y = 0; y < 40; ++y) {
        for (int x = 0; x < 100; ++x) count += map.get(deco, {x, y}) == 9 ? 1 : 0;
    }
    CHECK(count == 6);

    // Large maps: 4,000 × 1,000 tiles, one layer
    Tilemap big({4000, 1000}, {8, 8});
    const int l = big.addLayer("terrain");
    big.takeDirtyChunks();
    big.set(l, {3999, 999}, 1);
    CHECK(big.takeDirtyChunks() == std::vector<glm::ivec2>{{124, 31}});
}

TEST_CASE("Tilemap: projections round-trip tile ↔ world") {
    Tilemap ortho({10, 8}, {16, 16});
    CHECK(ortho.tileOrigin({3, 2}) == glm::vec2(48, 32));
    CHECK(ortho.worldToTile({48.0f, 47.9f}) == glm::ivec2(3, 2));
    CHECK(ortho.worldToTile({-0.5f, 0.0f}) == glm::ivec2(-1, 0));
    CHECK(ortho.pixelSize() == glm::vec2(160, 128));

    Tilemap iso({10, 6}, {64, 32});
    iso.projection = TileProjection::Isometric;
    CHECK(iso.tileCenter({0, 0}) == glm::vec2(6 * 32, 16)); // Top of the diamond
    CHECK(iso.pixelSize() == glm::vec2(16 * 32, 16 * 16));

    Tilemap hex({9, 7}, {28, 32});
    hex.projection = TileProjection::Hexagonal;
    hex.hexSideLength = 16;
    CHECK(hex.tileOrigin({0, 1}).x == doctest::Approx(14.0f)); // Odd rows shifted right
    CHECK(hex.tileOrigin({0, 1}).y == doctest::Approx(24.0f)); // (32 + 16) / 2

    for (Tilemap* map : {&ortho, &iso, &hex}) {
        for (int y = 0; y < map->size().y; ++y) {
            for (int x = 0; x < map->size().x; ++x) {
                const glm::vec2 c = map->tileCenter({x, y});
                CHECK(map->worldToTile(c) == glm::ivec2(x, y));
                CHECK(map->worldToTile(c + glm::vec2(map->tileSize()) * glm::vec2(0.2f, 0.15f)) ==
                      glm::ivec2(x, y));
            }
        }
    }

    // Visible range: only what touches the area, clamped
    glm::ivec2 lo;
    glm::ivec2 hi;
    ortho.visibleRange({{20.0f, 20.0f}, {50.0f, 40.0f}}, lo, hi);
    CHECK(lo == glm::ivec2(1, 1));
    CHECK(hi == glm::ivec2(3, 2));
    ortho.visibleRange({{-100.0f, -100.0f}, {1000.0f, 1000.0f}}, lo, hi);
    CHECK(lo == glm::ivec2(0, 0));
    CHECK(hi == glm::ivec2(9, 7));
    // Iso: every tile whose centre is inside the area is in the range
    const Rect2 area{{100.0f, 40.0f}, {300.0f, 140.0f}};
    iso.visibleRange(area, lo, hi);
    for (int y = 0; y < 6; ++y) {
        for (int x = 0; x < 10; ++x) {
            if (area.contains(iso.tileCenter({x, y}))) {
                CHECK((x >= lo.x && x <= hi.x && y >= lo.y && y <= hi.y));
            }
        }
    }
}

TEST_CASE("Tilemap: tilesets, animated tiles and autotile masks") {
    Tilemap map({4, 4}, {16, 16});
    Tileset a;
    a.firstId = 1;
    a.tileCount = 10;
    a.columns = 5;
    a.tileSize = {16, 16};
    a.margin = 1;
    a.spacing = 2;
    a.animations[2] = {{1 + 2, 0.5f}, {1 + 3, 0.25f}, {1 + 4, 0.25f}};
    Tileset b;
    b.firstId = 11;
    b.tileCount = 4;
    map.tilesets = {a, b};

    CHECK(map.tilesetFor(0) == nullptr);
    CHECK(map.tilesetFor(10) == &map.tilesets[0]);
    CHECK(map.tilesetFor(11) == &map.tilesets[1]);
    CHECK(map.tilesetFor(14 | kTileFlipX) == &map.tilesets[1]);
    CHECK(map.tilesetFor(15) == nullptr);
    CHECK(map.tilesets[0].tileRect(7) == glm::ivec4(1 + 2 * 18, 1 + 18, 16, 16));

    CHECK(map.animatedTile(3, 0.0f) == 3);
    CHECK(map.animatedTile(3, 0.6f) == 4);
    CHECK(map.animatedTile(3, 0.8f) == 5);
    CHECK(map.animatedTile(3, 1.1f) == 3); // Loops after 1 s
    CHECK(map.animatedTile(3 | kTileFlipY, 0.6f) == (4 | kTileFlipY));
    CHECK(map.animatedTile(2, 0.6f) == 2); // Not animated

    const int l = map.addLayer("walls");
    map.fill(l, {1, 0}, {1, 3}, 1); // Vertical wall at x = 1
    map.set(l, {2, 1}, 1);
    auto isWall = [](TileId id) { return id == 1; };
    CHECK(autotileMask4(map, l, {1, 1}, isWall) == (1 | 2 | 4)); // Up, right, down
    CHECK(autotileMask4(map, l, {1, 0}, isWall) == (1 | 4));     // Edge above counts as wall
    CHECK(autotileMask4(map, l, {1, 0}, isWall, false) == 4);
    CHECK(autotileMask4(map, l, {3, 3}, isWall, false) == 0);
}

TEST_CASE("Tilemap: Tiled JSON import") {
    // 4×3 orthogonal map: CSV layer in a group (offset), base64 layer, objects, embedded and external
    // tilesets
    const char* tmj = R"({
      "width": 4, "height": 3, "tilewidth": 16, "tileheight": 16, "orientation": "orthogonal",
      "infinite": false, "backgroundcolor": "#80ff0000",
      "properties": [{"name": "music", "type": "string", "value": "cave"}],
      "tilesets": [
        {"firstgid": 101, "source": "props.tsj"},
        {"firstgid": 1, "name": "terrain", "tilewidth": 16, "tileheight": 16, "tilecount": 40, "columns": 8,
         "image": "terrain.png", "imagewidth": 128, "imageheight": 80, "margin": 0, "spacing": 0,
         "tiles": [{"id": 4, "animation": [{"tileid": 4, "duration": 200}, {"tileid": 5, "duration": 200}]},
                   {"id": 9, "properties": [{"name": "solid", "type": "bool", "value": true}]}]}
      ],
      "layers": [
        {"type": "group", "name": "g", "offsetx": 4, "offsety": 2, "layers": [
          {"type": "tilelayer", "name": "ground", "width": 4, "height": 3, "opacity": 0.5,
           "data": [1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 2147483659, 0]}
        ]},
        {"type": "tilelayer", "name": "b64", "width": 4, "height": 3, "encoding": "base64",
         "data": "AQAAAAIAAAADAAAABAAAAAUAAAAGAAAABwAAAAgAAAAJAAAACgAAAAsAAAAAAAAA", "visible": false,
         "parallaxx": 0.5},
        {"type": "objectgroup", "name": "spawns", "objects": [
          {"id": 1, "name": "player", "type": "spawn", "x": 24, "y": 40, "width": 0, "height": 0, "point": true},
          {"id": 2, "name": "zone", "class": "trigger", "x": 0, "y": 0, "width": 32, "height": 16,
           "properties": [{"name": "damage", "type": "int", "value": 3}]},
          {"id": 3, "name": "path", "x": 10, "y": 10, "polyline": [{"x": 0, "y": 0}, {"x": 5, "y": 7}]}
        ]}
      ]
    })";
    std::string error;
    const std::optional<Tilemap> map = parseTiledJson(tmj, &error);
    REQUIRE_MESSAGE(map, error);
    CHECK(map->size() == glm::ivec2(4, 3));
    CHECK(map->backgroundColor.a == doctest::Approx(128.0f / 255.0f));
    CHECK(map->backgroundColor.r == doctest::Approx(1.0f));
    CHECK(map->properties.string("music") == "cave");

    REQUIRE(map->tilesets.size() == 2);
    CHECK(map->tilesets[0].name == "terrain"); // Sorted by first id
    CHECK(map->tilesets[1].name == "props.tsj");
    CHECK(map->tilesets[0].animations.at(4).size() == 2);
    CHECK(map->animatedTile(5, 0.3f) == 6);
    CHECK(map->tileProperties(10).boolean("solid"));
    CHECK(map->tileProperties(1).isNull());

    REQUIRE(map->layerCount() == 2);
    const TileLayer& ground = map->layer(map->layerIndex("ground"));
    CHECK(ground.offset == glm::vec2(4, 2));
    CHECK(ground.opacity == doctest::Approx(0.5f));
    CHECK(map->get(0, {3, 0}) == 4);
    CHECK(map->get(0, {2, 2}) == (11u | kTileFlipX));
    const TileLayer& b64 = map->layer(1);
    CHECK_FALSE(b64.visible);
    CHECK(b64.parallax.x == doctest::Approx(0.5f));
    for (int i = 0; i < 11; ++i) CHECK(map->get(1, {i % 4, i / 4}) == static_cast<TileId>(i + 1));

    const ObjectLayer* spawns = map->objectLayer("spawns");
    REQUIRE(spawns);
    REQUIRE(spawns->objects.size() == 3);
    const MapObject* player = spawns->find("player");
    REQUIRE(player);
    CHECK(player->point);
    CHECK(player->position == glm::vec2(24, 40));
    CHECK(spawns->find("zone")->type == "trigger");
    CHECK(spawns->find("zone")->properties.integer("damage") == 3);
    CHECK(spawns->find("path")->polygon.size() == 2);

    // Rejected inputs say why
    CHECK_FALSE(parseTiledJson(
        R"({"width": 2, "height": 2, "tilewidth": 8, "tileheight": 8, "infinite": true})", &error));
    CHECK(error.find("infinite") != std::string::npos);
    CHECK_FALSE(parseTiledJson(R"({"width": 2, "height": 2, "tilewidth": 8, "tileheight": 8, "layers": [
        {"type": "tilelayer", "name": "z", "encoding": "base64", "compression": "zlib", "data": ""}]})",
                               &error));
    CHECK(error.find("compressed") != std::string::npos);
    CHECK_FALSE(parseTiledJson(R"({"width": 2})", &error));
    CHECK_FALSE(parseTiledJson(R"({"width": 2, "height": 2, "tilewidth": 8, "tileheight": 8,
        "orientation": "staggered"})",
                               &error));

    const std::optional<Tilemap> hex = parseTiledJson(R"({"width": 3, "height": 3, "tilewidth": 28,
        "tileheight": 32, "orientation": "hexagonal", "staggeraxis": "y", "staggerindex": "even",
        "hexsidelength": 16, "layers": []})");
    REQUIRE(hex);
    CHECK(hex->projection == TileProjection::Hexagonal);
    CHECK_FALSE(hex->staggerOdd);
    CHECK(hex->tileOrigin({0, 0}).x == doctest::Approx(14.0f));
}

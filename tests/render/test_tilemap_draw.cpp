// drawTilemap / drawSpriteFrame (#216): CPU-side checks on the Batch2D output (no GPU needed)
#include <doctest/doctest.h>
#include <mge/graphics/TilemapDraw.h>

using namespace mge;

namespace {

    Tilemap testMap(glm::ivec2 size) {
        Tilemap map(size, {16, 16});
        Tileset ts;
        ts.firstId = 1;
        ts.tileCount = 16;
        ts.columns = 4;
        ts.tileSize = {16, 16};
        ts.imageSize = {64, 64};
        ts.animations[0] = {{1, 0.5f}, {2, 0.5f}};
        map.tilesets.push_back(ts);
        const int l = map.addLayer("ground");
        map.fill(l, {0, 0}, size - 1, 3);
        return map;
    }

    void bounds(const Batch2D& batch, std::size_t quad, glm::vec2& lo, glm::vec2& hi) {
        lo = glm::vec2(1e9f);
        hi = glm::vec2(-1e9f);
        for (std::size_t i = quad * 6; i < quad * 6 + 6; ++i) {
            lo = glm::min(lo, glm::vec2(batch.vertices()[i].position));
            hi = glm::max(hi, glm::vec2(batch.vertices()[i].position));
        }
    }

} // namespace

TEST_CASE("drawTilemap: culls to the camera and places tiles in screen pixels") {
    const Tilemap map = testMap({2000, 500});
    Camera2D camera;
    camera.viewport = {320.0f, 180.0f};
    camera.position = {1000.0f * 16.0f, 250.0f * 16.0f};
    camera.zoom = 2.0f; // 160 × 90 world pixels visible → about 11 × 7 tiles

    Batch2D batch;
    const std::vector<const Texture2D*> textures{nullptr};
    const int drawn = drawTilemap(batch, map, textures, camera);
    CHECK(drawn > 0);
    CHECK(drawn < 200); // Not the million tiles of the map
    CHECK(batch.quadCount() == static_cast<std::size_t>(drawn));

    // Every visible tile is on or near the screen, and 32 × 32 screen pixels (zoom 2)
    for (std::size_t q = 0; q < batch.quadCount(); ++q) {
        glm::vec2 lo;
        glm::vec2 hi;
        bounds(batch, q, lo, hi);
        CHECK(hi - lo == glm::vec2(32.0f));
        CHECK(hi.x > -64.0f);
        CHECK(lo.x < 320.0f + 64.0f);
    }
    // The tile under the camera centre covers the screen centre
    bool centreCovered = false;
    for (std::size_t q = 0; q < batch.quadCount(); ++q) {
        glm::vec2 lo;
        glm::vec2 hi;
        bounds(batch, q, lo, hi);
        centreCovered = centreCovered || (lo.x <= 160.0f && hi.x >= 160.0f && lo.y <= 90.0f && hi.y >= 90.0f);
    }
    CHECK(centreCovered);

    // Hidden layers, missing textures and empty tiles draw nothing
    Tilemap hidden = map;
    hidden.layer(0).visible = false;
    Batch2D none;
    CHECK(drawTilemap(none, hidden, textures, camera) == 0);
    CHECK(drawTilemap(none, map, {}, camera) == 0);
}

TEST_CASE("drawTilemap: UVs, flips and animation") {
    Tilemap map = testMap({2, 1});
    map.set(0, {1, 0}, 3 | kTileFlipX);
    map.set(0, {0, 0}, 1); // Animated: local 0 → 1 then 2
    Camera2D camera;
    camera.viewport = {32.0f, 16.0f};
    camera.position = {16.0f, 8.0f};

    Batch2D batch;
    TilemapDrawOptions options;
    options.time = 0.75f;
    REQUIRE(drawTilemapLayer(batch, map, 0, {nullptr}, camera, options) == 2);
    const auto& v = batch.vertices();
    // Quad 0: tile id 2 (local 1) after 0.5 s → u in [0.25, 0.5], top image row → v in [0.75, 1]
    glm::vec2 uvLo(1e9f);
    glm::vec2 uvHi(-1e9f);
    for (int i = 0; i < 6; ++i) {
        uvLo = glm::min(uvLo, v[static_cast<std::size_t>(i)].uv);
        uvHi = glm::max(uvHi, v[static_cast<std::size_t>(i)].uv);
    }
    CHECK(uvLo.x == doctest::Approx(0.25f));
    CHECK(uvHi.x == doctest::Approx(0.5f));
    CHECK(uvLo.y == doctest::Approx(0.75f));
    CHECK(uvHi.y == doctest::Approx(1.0f));
    // Quad 1 is flipped: its left-most vertex has the larger u
    float leftX = 1e9f;
    float leftU = 0.0f;
    for (int i = 6; i < 12; ++i) {
        if (v[static_cast<std::size_t>(i)].position.x < leftX) {
            leftX = v[static_cast<std::size_t>(i)].position.x;
            leftU = v[static_cast<std::size_t>(i)].uv.x;
        }
    }
    CHECK(leftU == doctest::Approx(0.75f));
}

TEST_CASE("drawSpriteFrame: the frame pivot lands on the world point") {
    SpriteSheet sheet = SpriteSheet::grid({64, 64}, {16, 32});
    SpriteFrame feet = sheet.frame(0);
    feet.pivot = {0.5f, 1.0f};
    const int f = sheet.addFrame(feet);
    Camera2D camera;
    camera.viewport = {100.0f, 100.0f};
    camera.position = {0.0f, 0.0f};
    camera.zoom = 3.0f;
    Batch2D batch;
    drawSpriteFrame(batch, nullptr, sheet, f, {10.0f, 5.0f}, camera);
    REQUIRE(batch.quadCount() == 1);
    glm::vec2 lo;
    glm::vec2 hi;
    bounds(batch, 0, lo, hi);
    CHECK(hi.y == doctest::Approx(50.0f + 15.0f)); // Feet at world y = 5 → screen 50 + 5 × 3
    CHECK((lo.x + hi.x) * 0.5f == doctest::Approx(50.0f + 30.0f));
    CHECK(hi - lo == glm::vec2(48.0f, 96.0f));
    drawSpriteFrame(batch, nullptr, sheet, 99, {0.0f, 0.0f}, camera); // Unknown frame: nothing
    CHECK(batch.quadCount() == 1);
}

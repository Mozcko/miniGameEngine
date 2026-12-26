// Text and 2D UI: optional TTF fonts (#41, no GPU) and the 2D batch/renderer (#42).
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/core/Log.h>
#include <mge/core/Profiler.h>
#include <mge/procgen/FontAtlas.h>
#include <examples/platformer2d/PlatformerView.h>
#include <mge/graphics/Batch2D.h>
#include <mge/graphics/DebugOverlay.h>
#include <mge/graphics/Renderer2D.h>
#include <mge/graphics/TtfFont.h>

#include <array>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <vector>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    // A system font for testing (the engine does not bundle one). MGE_TEST_TTF overrides it manually
    std::filesystem::path findSystemTtf() {
        if (const char* env = std::getenv("MGE_TEST_TTF")) return env;
        for (const char* candidate : {"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                                      "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
                                      "/usr/share/fonts/google-droid-sans-fonts/DroidSans.ttf",
                                      "/usr/share/fonts/liberation-sans/LiberationSans-Regular.ttf",
                                      "/System/Library/Fonts/Supplemental/Arial.ttf"})
            if (std::filesystem::exists(candidate)) return candidate;
        return {};
    }

    struct QuietLog {
        QuietLog() {
            Log::setSink([](const LogRecord&) {});
        }
        ~QuietLog() { Log::setSink(nullptr); }
    };
}

TEST_CASE("System TTF font bakes into an atlas with consistent metrics") {
    const std::filesystem::path path = findSystemTtf();
    if (path.empty()) {
        MESSAGE("No known system TTF font found: skipping (set MGE_TEST_TTF=<path> to specify one)");
        return;
    }
    const Font font = loadTtfFontFile(path, 24.0f);
    REQUIRE(font.valid());
    CHECK_FALSE(font.isPixelFont());
    CHECK(font.lineHeight() >= 24.0f);
    CHECK(font.lineHeight() <= 40.0f);

    const Glyph& m = font.glyph(U'M');
    const Glyph& dot = font.glyph(U'.');
    const Glyph& space = font.glyph(U' ');
    CHECK(m.size.x > 0);
    CHECK(m.size.y > 10);
    CHECK(space.size.x == 0); // stb does not allocate pixels for space
    CHECK(space.advance > 0.0f);
    CHECK(m.advance > dot.advance); // Proportional, not monospace
    // 'M' sits on the baseline: its top edge is below the top of the line
    CHECK(m.offset.y >= 0.0f);
    CHECK(m.offset.y + float(m.size.y) <= font.lineHeight() + 1.0f);
    // 'g' descends below the baseline further than 'M'
    CHECK(font.glyph(U'g').offset.y + float(font.glyph(U'g').size.y) > m.offset.y + float(m.size.y));

    // There is coverage in the atlas where 'M' is placed
    float alpha = 0.0f;
    for (int y = 0; y < m.size.y; y++)
        for (int x = 0; x < m.size.x; x++) alpha += font.atlas().get(m.atlasPos.x + x, m.atlasPos.y + y).a;
    CHECK(alpha > 10.0f);

    CHECK(font.measure("MM").x == doctest::Approx(2.0f * m.advance));
}

TEST_CASE("TTF fonts bake extra glyph ranges: accents and Cyrillic (#221)") {
    const std::filesystem::path path = findSystemTtf();
    if (path.empty()) {
        MESSAGE("No known system TTF font found: skipping");
        return;
    }
    const Font ascii = loadTtfFontFile(path, 24.0f);
    const Font extended = loadTtfFontFile(path, 24.0f, {kLatin1Supplement, kCyrillic});
    REQUIRE(extended.valid());
    CHECK(ascii.extraGlyphCount() == 0);
    CHECK(extended.extraGlyphCount() > 90);
    CHECK_FALSE(ascii.hasGlyph(U'ñ'));
    CHECK(extended.hasGlyph(U'ñ'));
    CHECK(extended.hasGlyph(U'¡'));
    // 'ñ' has its own glyph (not '?'), with pixels in the atlas
    const Glyph& enye = extended.glyph(U'ñ');
    const Glyph& question = extended.glyph(U'?');
    CHECK(enye.atlasPos != question.atlasPos);
    float alpha = 0.0f;
    for (int y = 0; y < enye.size.y; y++)
        for (int x = 0; x < enye.size.x; x++)
            alpha += extended.atlas().get(enye.atlasPos.x + x, enye.atlasPos.y + y).a;
    CHECK(alpha > 5.0f);
    // ASCII metrics are unchanged by the extra ranges
    CHECK(extended.glyph(U'M').advance == doctest::Approx(ascii.glyph(U'M').advance));
    CHECK(extended.measure("MM").x == doctest::Approx(ascii.measure("MM").x));
    if (extended.hasGlyph(U'Ж')) CHECK(extended.glyph(U'Ж').size.x > 0);
    // A codepoint outside every range still falls back to '?'
    CHECK(extended.glyph(U'語').atlasPos == question.atlasPos);
}

TEST_CASE("Invalid or missing TTF returns an invalid font (and logs an error)") {
    QuietLog quiet;
    CHECK_FALSE(loadTtfFont({}, 16.0f).valid());
    CHECK_FALSE(loadTtfFont(std::vector<std::uint8_t>(64, 0xAB), 16.0f).valid());
    CHECK_FALSE(loadTtfFontFile("/no/existe/fuente.ttf", 16.0f).valid());
    CHECK_FALSE(loadTtfFontFile("no/existe/fuente.ttf", 16.0f).valid());
}

// --- Batch2D (#42): CPU-side 2D batch builder ---

TEST_CASE("Batch2D: each primitive emits 6-vertex quads in pixel space (top-left origin)") {
    Batch2D batch;
    batch.rect({10, 20}, {30, 40}, {1, 0, 0, 1});
    CHECK(batch.quadCount() == 1);
    REQUIRE(batch.vertices().size() == 6);
    glm::vec2 lo(1e9f), hi(-1e9f);
    for (const GpuVertex& v : batch.vertices()) {
        lo = glm::min(lo, glm::vec2(v.position));
        hi = glm::max(hi, glm::vec2(v.position));
        CHECK(v.color == glm::vec4(1, 0, 0, 1));
        CHECK(v.uv.x == doctest::Approx(Batch2D::kNoTexture)); // Untextured: white in shader
    }
    CHECK(lo == glm::vec2(10, 20));
    CHECK(hi == glm::vec2(40, 60));

    batch.rectOutline({0, 0}, {10, 10}, {1, 1, 1, 1}, 2.0f);
    CHECK(batch.quadCount() == 5); // 4 sides
    batch.line({0, 0}, {10, 0}, {1, 1, 1, 1}, 2.0f);
    CHECK(batch.quadCount() == 6);
    batch.rect({0, 0}, {0, 10}, {1, 1, 1, 1}); // Empty: nothing
    batch.line({5, 5}, {5, 5}, {1, 1, 1, 1});
    CHECK(batch.quadCount() == 6);
    CHECK(batch.commands().size() == 1);
    batch.clear();
    CHECK(batch.vertices().empty());
    CHECK(batch.commands().empty());
}

TEST_CASE("Batch2D: polygons and circles cover their area without a texture (#510)") {
    Batch2D batch;
    const auto area = [&] {
        float twice = 0.0f;
        const auto& v = batch.vertices();
        for (std::size_t i = 0; i < v.size(); i += 3) {
            const glm::vec3 a = v[i + 1].position - v[i].position;
            const glm::vec3 b = v[i + 2].position - v[i].position;
            twice += std::abs(a.x * b.y - a.y * b.x);
        }
        return twice * 0.5f;
    };
    const std::vector<glm::vec2> house = {{0, 0}, {4, 0}, {4, 3}, {2, 5}, {0, 3}};
    batch.polygon(house.data(), 3, {1, 1, 1, 1});
    CHECK(area() == doctest::Approx(6.0f));
    batch.clear();
    batch.polygon(house.data(), house.size(), {1, 1, 1, 1});
    CHECK(area() == doctest::Approx(16.0f));
    batch.clear();
    batch.polygon(house.data(), 2, {1, 1, 1, 1}); // Not a polygon
    batch.circle({0, 0}, 0.0f, {1, 1, 1, 1});
    CHECK(batch.vertices().empty());
    batch.circle({50, 50}, 20.0f, {1, 1, 1, 1});
    CHECK(area() == doctest::Approx(3.14159f * 400.0f).epsilon(0.03));
    CHECK(batch.commands().size() == 1);
}

TEST_CASE("Batch2D: text emits one quad per visible glyph, with requested color and no quads for spaces") {
    const Font font = Font::builtin();
    const Texture2D atlas; // Only identifies the batch texture (no GPU needed)
    Batch2D batch;
    const glm::vec4 yellow(1.0f, 0.9f, 0.2f, 1.0f);
    const glm::vec2 size = batch.text(font, &atlas, {4, 6}, "FPS: 60", yellow, 2.0f);
    CHECK(size == font.measure("FPS: 60", 2.0f));
    CHECK(batch.quadCount() == 6);                                        // 7 characters, one space
    for (const GpuVertex& v : batch.vertices()) CHECK(v.color == yellow); // KI#19: color is preserved
    REQUIRE(batch.commands().size() == 1);
    CHECK(batch.commands()[0].texture == &atlas);
    CHECK(batch.commands()[0].nearest); // Pixel font

    // 'F' starts at the requested position and measures 8 px * scale
    glm::vec2 lo(1e9f), hi(-1e9f);
    for (std::size_t i = 0; i < 6; i++) {
        lo = glm::min(lo, glm::vec2(batch.vertices()[i].position));
        hi = glm::max(hi, glm::vec2(batch.vertices()[i].position));
    }
    CHECK(lo == glm::vec2(4, 6));
    CHECK(hi == glm::vec2(20, 22));

    batch.clear();
    batch.text(font, &atlas, {0, 0}, "a\nb", yellow);
    REQUIRE(batch.quadCount() == 2);
    CHECK(batch.vertices()[6].position.y >= font.lineHeight()); // 'b' on the second line
}

TEST_CASE("Batch2D: text renders upright (top row of glyph = higher v in Texture2D)") {
    // KI#18: text used to render upside down. Texture2D stores the image flipped (v = 1 at top), so the
    // top edge of the quad must sample the higher v
    const Font font = Font::builtin();
    const Texture2D atlas;
    Batch2D batch;
    batch.text(font, &atlas, {0, 0}, "A", {1, 1, 1, 1});
    REQUIRE(batch.vertices().size() == 6);
    const Glyph& g = font.glyph(U'A');
    const float vTop = 1.0f - float(g.atlasPos.y) / float(font.atlas().height());
    for (const GpuVertex& v : batch.vertices()) {
        if (v.position.y == 0.0f)
            CHECK(v.uv.y == doctest::Approx(vTop));
        else
            CHECK(v.uv.y < vTop);
    }
}

TEST_CASE("Batch2D: hundreds of elements in few draw calls (rects do not break text batch)") {
    const Font font = Font::builtin();
    const Texture2D atlas;
    Batch2D batch;
    for (int i = 0; i < 1000; i++) {
        batch.rect({float(i % 40) * 10.0f, float(i / 40) * 10.0f}, {8, 8}, {0.2f, 0.4f, 0.8f, 1.0f});
        if (i % 20 == 0) batch.text(font, &atlas, {0, float(i)}, "Linea de texto", {1, 1, 1, 1});
    }
    CHECK(batch.commands().size() == 1); // Interleaved: single batch using the font texture

    const Texture2D other;
    batch.image(&other, {0, 0}, {16, 16});
    CHECK(batch.commands().size() == 2); // Different texture: new batch
    batch.image(&other, {20, 0}, {16, 16});
    CHECK(batch.commands().size() == 2);
    batch.image(&other, {40, 0}, {16, 16}, {0, 0}, {1, 1}, glm::vec4(1.0f), /*nearest=*/true);
    CHECK(batch.commands().size() == 3); // Different filter
}

TEST_CASE("Batch2D: nested clips (intersection) split batches and fully clipped items emit no vertices") {
    Batch2D batch;
    batch.rect({0, 0}, {5, 5}, {1, 1, 1, 1});
    batch.pushClip({{10, 10}, {100, 50}});
    batch.rect({0, 0}, {5, 5}, {1, 1, 1, 1});
    batch.pushClip({{50, 0}, {200, 40}});
    batch.rect({0, 0}, {5, 5}, {1, 1, 1, 1});
    REQUIRE(batch.commands().size() == 3);
    CHECK_FALSE(batch.commands()[0].clip.has_value());
    CHECK(*batch.commands()[1].clip == Rect2D{{10, 10}, {100, 50}});
    CHECK(*batch.commands()[2].clip == Rect2D{{50, 10}, {60, 30}});

    batch.pushClip({{500, 500}, {10, 10}}); // Disjoint from previous: empty
    batch.rect({0, 0}, {5, 5}, {1, 1, 1, 1});
    CHECK(batch.quadCount() == 3);
    batch.popClip();
    batch.popClip();
    batch.popClip();
    batch.rect({0, 0}, {5, 5}, {1, 1, 1, 1});
    CHECK_FALSE(batch.commands().back().clip.has_value());
    batch.popClip(); // Extra pop: does not crash
}

namespace {
    // The 4 distinct corners of a sprite quad in quadCorners order (top-left, top-right, bottom-right,
    // bottom-left): vertices 0, 1, 2 and 5 of the 6 emitted
    std::array<GpuVertex, 4> spriteCorners(const Batch2D& batch, std::size_t quad = 0) {
        const auto& v = batch.vertices();
        const std::size_t b = quad * 6;
        return {v[b + 0], v[b + 1], v[b + 2], v[b + 5]};
    }
    void checkPos(const GpuVertex& v, float x, float y) {
        CHECK(v.position.x == doctest::Approx(x).epsilon(1e-4));
        CHECK(v.position.y == doctest::Approx(y).epsilon(1e-4));
    }
}

TEST_CASE("Batch2D: sprite without rotation matches image()") {
    const Texture2D tex;
    Batch2D a;
    a.image(&tex, {10, 20}, {30, 40}, {0.25f, 0.5f}, {0.75f, 1.0f});
    Batch2D b;
    SpriteDraw d;
    d.position = {10, 20};
    d.size = {30, 40};
    d.pivot = {0, 0};
    d.uvMin = {0.25f, 0.5f};
    d.uvMax = {0.75f, 1.0f};
    b.sprite(&tex, d);
    REQUIRE(a.vertices().size() == b.vertices().size());
    for (std::size_t i = 0; i < a.vertices().size(); ++i) {
        CHECK(a.vertices()[i].position == b.vertices()[i].position);
        CHECK(a.vertices()[i].uv == b.vertices()[i].uv);
    }
}

TEST_CASE("Batch2D: sprite rotates 90 degrees clockwise around its centre") {
    const Texture2D tex;
    Batch2D batch;
    SpriteDraw d;
    d.position = {100, 100}; // Centre (pivot 0.5)
    d.size = {20, 10};
    d.rotation = glm::radians(90.0f);
    batch.sprite(&tex, d);
    const auto c = spriteCorners(batch);
    // Unrotated top-left (-10, -5) turns clockwise (y down) to (+5, -10)
    checkPos(c[0], 105, 90);
    checkPos(c[1], 105, 110); // Top-right (+10, -5) -> (+5, +10)
    checkPos(c[2], 95, 110);  // Bottom-right (+10, +5) -> (-5, +10)
    checkPos(c[3], 95, 90);   // Bottom-left (-10, +5) -> (-5, -10)
}

TEST_CASE("Batch2D: sprite pivot (0, 0) rotates around the top-left, scale grows from the pivot") {
    const Texture2D tex;
    Batch2D batch;
    SpriteDraw d;
    d.position = {50, 50};
    d.size = {10, 10};
    d.pivot = {0, 0};
    d.rotation = glm::radians(90.0f);
    batch.sprite(&tex, d);
    auto c = spriteCorners(batch);
    checkPos(c[0], 50, 50); // The pivot itself does not move
    checkPos(c[1], 50, 60); // Right edge now points down
    checkPos(c[3], 40, 50);

    batch.clear();
    d.rotation = 0.0f;
    d.scale = {2.0f, 3.0f};
    batch.sprite(&tex, d);
    c = spriteCorners(batch);
    checkPos(c[0], 50, 50);
    checkPos(c[2], 70, 80);
}

TEST_CASE("Batch2D: flipX swaps u, flipY swaps v") {
    const Texture2D tex;
    Batch2D batch;
    SpriteDraw d;
    d.size = {8, 8};
    batch.sprite(&tex, d);
    d.flipX = true;
    batch.sprite(&tex, d);
    d.flipX = false;
    d.flipY = true;
    batch.sprite(&tex, d);
    const auto normal = spriteCorners(batch, 0);
    const auto flippedX = spriteCorners(batch, 1);
    const auto flippedY = spriteCorners(batch, 2);
    for (int i = 0; i < 4; ++i) {
        CHECK(flippedX[static_cast<std::size_t>(i)].uv.x ==
              doctest::Approx(1.0f - normal[static_cast<std::size_t>(i)].uv.x));
        CHECK(flippedX[static_cast<std::size_t>(i)].uv.y ==
              doctest::Approx(normal[static_cast<std::size_t>(i)].uv.y));
        CHECK(flippedY[static_cast<std::size_t>(i)].uv.y ==
              doctest::Approx(1.0f - normal[static_cast<std::size_t>(i)].uv.y));
    }
    CHECK(normal[0].uv == glm::vec2(0.0f, 1.0f)); // Screen top-left = (uMin, vMax), as image()
}

TEST_CASE("Batch2D: sprites with the same texture share one draw command, zero size draws nothing") {
    const Texture2D tex;
    Batch2D batch;
    SpriteDraw d;
    d.size = {16, 16};
    for (int i = 0; i < 50; ++i) {
        d.position = {float(i) * 20.0f, 0.0f};
        d.rotation = float(i) * 0.3f;
        batch.sprite(&tex, d);
    }
    batch.image(&tex, {0, 100}, {16, 16});
    CHECK(batch.commands().size() == 1);
    CHECK(batch.quadCount() == 51);
    d.size = {0, 16};
    batch.sprite(&tex, d);
    CHECK(batch.quadCount() == 51);
}

TEST_CASE("Batch2D: sortLayers draws lower layers first and keeps submission order within a layer (#216)") {
    const Texture2D a;
    const Texture2D b;
    Batch2D batch;
    batch.setLayer(2);
    batch.rect({0, 0}, {1, 1}, {1, 0, 0, 1}); // HUD
    batch.setLayer(0);
    batch.image(&a, {1, 0}, {1, 1}); // Background
    batch.setLayer(1);
    batch.image(&b, {2, 0}, {1, 1}); // Actor
    batch.setLayer(0);
    batch.image(&a, {3, 0}, {1, 1}); // Background again
    REQUIRE(batch.quadCount() == 4);
    batch.sortLayers();
    REQUIRE(batch.quadCount() == 4);
    // Quad order by x of the first vertex: layer 0 (x 1, x 3), layer 1 (x 2), layer 2 (x 0)
    const auto x = [&](std::size_t quad) { return batch.vertices()[quad * 6].position.x; };
    CHECK(x(0) == 1.0f);
    CHECK(x(1) == 3.0f);
    CHECK(x(2) == 2.0f);
    CHECK(x(3) == 0.0f);
    // The two background quads merge into one command; the untextured HUD rect joins the actor batch
    REQUIRE(batch.commands().size() == 2);
    CHECK(batch.commands()[0].texture == &a);
    CHECK(batch.commands()[0].firstVertex == 0);
    CHECK(batch.commands()[0].vertexCount == 12);
    CHECK(batch.commands()[1].texture == &b);
    CHECK(batch.commands()[1].firstVertex == 12);
    CHECK(batch.commands()[1].vertexCount == 12);
    CHECK(batch.vertices()[18].uv.x == Batch2D::kNoTexture);
    // Sorting again is a no-op; clear() resets the layer
    batch.sortLayers();
    CHECK(batch.commands().size() == 2);
    batch.clear();
    CHECK(batch.layer() == 0);
}

TEST_CASE("Batch2D: sortLayers keeps each quad's clip rect") {
    const Texture2D tex;
    Batch2D batch;
    batch.setLayer(1);
    batch.pushClip({{0, 0}, {10, 10}});
    batch.image(&tex, {0, 0}, {4, 4});
    batch.popClip();
    batch.setLayer(0);
    batch.image(&tex, {5, 5}, {4, 4});
    batch.sortLayers();
    REQUIRE(batch.commands().size() == 2);
    CHECK_FALSE(batch.commands()[0].clip.has_value());
    REQUIRE(batch.commands()[1].clip.has_value());
    CHECK(*batch.commands()[1].clip == Rect2D{{0, 0}, {10, 10}});
    CHECK(batch.vertices()[0].position.x == 5.0f);
}

// --- Renderer2D (#42): on the GPU ---

namespace {
    mge_test::Image drawUi(GpuDevice& device, std::uint32_t width, std::uint32_t height, float scale,
                           const std::function<void(Renderer2D&)>& build,
                           std::uint32_t* drawCalls = nullptr) {
        Renderer2D ui(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
        REQUIRE(ui.valid());
        GpuTexture target = device.createRenderTarget(width, height);
        CommandBuffer cmd = device.acquireCommandBuffer();
        {
            ColorTarget clear;
            clear.texture = target.get();
            clear.clearColor = {0.08f, 0.09f, 0.12f, 1.0f};
            RenderPass pass = cmd.beginRenderPass(clear); // Background "scene"
        }
        ui.begin(width, height, scale);
        build(ui);
        ui.flush(cmd, target.get());
        if (drawCalls) *drawCalls = ui.drawCalls();
        REQUIRE(cmd.submitAndWait());
        return {width, height, device.downloadTexture(target, width, height)};
    }
}

TEST_CASE("Render: pixel-space 2D UI (rects, outlines, lines, 1x/2x text, and clipping) (#42)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    std::uint32_t drawCalls = 0;
    const mge_test::Image image = drawUi(
        gpu.device(), 160, 120, 1.0f,
        [](Renderer2D& ui) {
            ui.rect({4, 4}, {72, 30}, {0.0f, 0.0f, 0.0f, 0.6f});
            ui.rectOutline({4, 4}, {72, 30}, {1.0f, 0.8f, 0.2f, 1.0f});
            ui.text({8, 8}, "FPS: 60", {1.0f, 0.9f, 0.3f, 1.0f});
            ui.text({8, 18}, "Hola mge!", {0.6f, 1.0f, 0.6f, 1.0f});
            ui.text({4, 40}, "2x", {1, 1, 1, 1}, 2.0f);
            ui.line({4, 64}, {150, 100}, {0.3f, 0.7f, 1.0f, 1.0f}, 2.0f);
            for (int i = 0; i < 12; i++)
                ui.rect({90.0f + float(i % 4) * 16.0f, 6.0f + float(i / 4) * 16.0f}, {12, 12},
                        {float(i) / 12.0f, 0.4f, 1.0f - float(i) / 12.0f, 1.0f});
            ui.pushClip({{40, 80}, {60, 10}}); // Only a horizontal strip of the text
            ui.text({36, 78}, "RECORTADO", {1.0f, 0.4f, 0.4f, 1.0f}, 2.0f);
            ui.popClip();
        },
        &drawCalls);
    CHECK(drawCalls == 2); // Everything except clipped text in a single batch

    // Top-left corner: yellow border is at the top (y = 4), not the bottom
    const std::uint8_t* border = image.pixel(30, 4);
    CHECK(border[0] > 200);
    CHECK(border[1] > 150);
    CHECK(border[2] < 100);
    // Outside the clip rect there is no red from the text (y = 95 is below the 80..90 strip)
    for (std::uint32_t x = 36; x < 150; x++) CHECK(image.pixel(x, 95)[0] < 150);

    const mge_test::GoldenResult result = mge_test::compareWithGolden("ui_batch", image);
    if (!result.message.empty()) MESSAGE(result.message);
    CHECK(result.passed);
}

TEST_CASE("Render: DPI scale enlarges UI in physical pixels without shifting origin (#42)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    const auto build = [](Renderer2D& ui) {
        ui.rect({2, 2}, {10, 10}, {1, 0, 0, 1});
        CHECK(ui.size() == glm::vec2(64.0f / ui.scale()));
    };
    const mge_test::Image x1 = drawUi(gpu.device(), 64, 64, 1.0f, build);
    const mge_test::Image x2 = drawUi(gpu.device(), 64, 64, 2.0f, build);
    CHECK(x1.pixel(10, 10)[0] > 200);
    CHECK(x1.pixel(15, 15)[0] < 100);
    CHECK(x2.pixel(20, 20)[0] > 200); // Rect from 4..24 physical px
    CHECK(x2.pixel(26, 26)[0] < 100);
    CHECK(x2.pixel(3, 3)[0] < 100);
}

// --- Fonts with distances (#533) ---

TEST_CASE("Batch2D: outlines and shadows are drawn behind all letters (#533)") {
    Font font = Font::builtin();
    const Texture2D atlas;
    const glm::vec4 white(1.0f);
    TextEffects effects;
    effects.outline = 2.0f;
    effects.outlineColor = {1, 0, 0, 1};
    effects.shadow = {3, 4};
    effects.shadowSoftness = 1.0f;
    effects.shadowColor = {0, 0, 1, 0.5f};

    // With distances: shadow, outline, letters
    font.setDistanceRange(8.0f);
    Batch2D batch;
    batch.text(font, &atlas, {10, 20}, "ab", {1, 1, 1, 0.5f}, 2.0f, effects);
    CHECK(batch.quadCount() == 6);
    REQUIRE(batch.commands().size() == 3);
    CHECK(batch.commands()[0].text == TextDistances{8.0f, 1.0f, 0.5f}); // Pixels of the font
    CHECK(batch.commands()[1].text == TextDistances{8.0f, 1.0f, 0.0f});
    CHECK(batch.commands()[2].text == TextDistances{8.0f, 0.0f, 0.0f});
    CHECK(batch.vertices()[0].color == glm::vec4(0, 0, 1, 0.25f)); // They fade with the text
    CHECK(batch.vertices()[12].color == glm::vec4(1, 0, 0, 0.5f));
    CHECK(glm::vec2(batch.vertices()[0].position - batch.vertices()[24].position) == glm::vec2(3, 4));

    // Never wider than what the atlas has
    batch.clear();
    effects.outline = 100.0f;
    batch.text(font, &atlas, {0, 0}, "a", white, 1.0f, effects);
    CHECK(batch.commands()[1].text.grow == doctest::Approx(3.0f));

    // Without effects, one command
    batch.clear();
    batch.text(font, &atlas, {0, 0}, "ab", white);
    batch.rect({0, 0}, {5, 5}, white);
    CHECK(batch.commands().size() == 1);

    // Layers keep what each command is
    batch.clear();
    batch.setLayer(1);
    batch.text(font, &atlas, {0, 0}, "a", white);
    batch.setLayer(0);
    batch.image(&atlas, {0, 0}, {4, 4});
    batch.sortLayers();
    REQUIRE(batch.commands().size() == 2);
    CHECK(batch.commands()[0].text == TextDistances{});
    CHECK(batch.commands()[1].text.range == doctest::Approx(8.0f));

    // A font of pixels: copies around the letter, all with the same texture
    font.setDistanceRange(0.0f);
    batch.clear();
    effects.outline = 1.0f;
    batch.text(font, &atlas, {0, 0}, "a", white, 1.0f, effects);
    CHECK(batch.quadCount() == 8 + 8 + 1);
    CHECK(batch.commands().size() == 1);
}

namespace {
    float coverage(const mge_test::Image& image) {
        float sum = 0.0f;
        for (std::uint32_t y = 0; y < image.height; ++y)
            for (std::uint32_t x = 0; x < image.width; ++x) sum += float(image.pixel(x, y)[0]) / 255.0f;
        return sum;
    }

    std::uint32_t greyPixels(const mge_test::Image& image, std::uint32_t y) {
        std::uint32_t count = 0;
        for (std::uint32_t x = 0; x < image.width; ++x) {
            const std::uint8_t value = image.pixel(x, y)[0];
            if (value > 12 && value < 243) ++count;
        }
        return count;
    }
}

TEST_CASE("Render: fonts with distances are sharp at any size (#533)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    const GpuFont inter = GpuFont::create(gpu.device(), loadFontAtlas("fonts/inter.json"));
    REQUIRE(inter.valid());

    // The area grows with the square of the size, from 10 to 320 pixels, and edges don't get wider
    const auto letters = [&](float pixels) {
        const auto size = std::uint32_t(pixels * 2.0f);
        return drawUi(gpu.device(), size, size, 1.0f, [&](Renderer2D& ui) {
            ui.rect({0, 0}, {float(size), float(size)}, {0, 0, 0, 1});
            ui.text(inter, glm::vec2(pixels * 0.2f), "HI", {1, 1, 1, 1}, pixels / inter.font.size());
        });
    };
    const float unit = coverage(letters(320.0f)) / (320.0f * 320.0f);
    CHECK(unit > 0.2f);
    for (const float pixels : {10.0f, 20.0f, 40.0f, 90.0f}) {
        CAPTURE(pixels);
        CHECK(coverage(letters(pixels)) / (pixels * pixels) == doctest::Approx(unit).epsilon(0.06));
    }
    // A row through the legs of H and I: six edges
    CHECK(greyPixels(letters(320.0f), 180) <= 12);

    TextEffects title;
    title.outline = 2.0f;
    title.outlineColor = {0.1f, 0.05f, 0.3f, 1.0f};
    title.shadow = {4.0f, 5.0f};
    title.shadowSoftness = 3.0f;
    const mge_test::Image image = drawUi(gpu.device(), 400, 330, 1.0f, [&](Renderer2D& ui) {
        ui.rect({0, 0}, {400, 330}, {0.85f, 0.8f, 0.65f, 1.0f});
        const float unitScale = 1.0f / inter.font.size();
        const glm::vec4 ink(0.1f, 0.1f, 0.15f, 1.0f);
        float y = 6.0f;
        for (const float pixels : {9.0f, 12.0f, 16.0f, 24.0f, 40.0f}) {
            ui.text(inter, {8, y}, "AV To: \u00BFQu\u00E9 a\u00F1o? 0123 &@%", ink, pixels * unitScale);
            y += pixels * 1.25f;
        }
        ui.text(inter, {8, y}, "Rg&", {1.0f, 0.8f, 0.2f, 1.0f}, 120.0f * unitScale, title);
        TextEffects glow;
        glow.shadowSoftness = 5.0f;
        glow.shadowColor = {0.0f, 0.4f, 1.0f, 1.0f};
        ui.text(inter, {290, y + 20.0f}, "Glow", {1, 1, 1, 1}, 44.0f * unitScale, glow);
        TextEffects pixel;
        pixel.outline = 1.0f;
        pixel.shadow = {2, 2};
        ui.text({300, y + 90.0f}, "8x8 font", {1, 1, 1, 1}, 1.0f, pixel);
    });
    const mge_test::GoldenResult result = mge_test::compareWithGolden("text_distances", image);
    if (!result.message.empty()) MESSAGE(result.message);
    CHECK(result.passed);
}

// --- DebugOverlay (#43) ---

TEST_CASE("DebugOverlay: FPS over last ~0.5 s, average, max, and wait time from history") {
    DebugOverlay overlay;
    CHECK(overlay.fps() == doctest::Approx(0.0f));
    CHECK(overlay.averageMs() == doctest::Approx(0.0f));
    for (int i = 0; i < 100; i++) overlay.addFrame(10.0f, 4.0f); // 100 FPS
    CHECK(overlay.fps() == doctest::Approx(100.0f));
    for (int i = 0; i < 30; i++) overlay.addFrame(20.0f); // Last 0.5 s at 50 FPS
    CHECK(overlay.fps() == doctest::Approx(50.0f).epsilon(0.05));
    CHECK(overlay.maxMs() == doctest::Approx(20.0f));
    CHECK(overlay.averageMs() == doctest::Approx((100 * 10.0f + 30 * 20.0f) / 130.0f));
    CHECK(overlay.averageWaitMs() == doctest::Approx(100 * 4.0f / 130.0f));

    // Ring buffer history: only the last kHistory frames remain
    for (std::size_t i = 0; i < DebugOverlay::kHistory; i++) overlay.addFrame(5.0f, 50.0f);
    CHECK(overlay.sampleCount() == DebugOverlay::kHistory);
    CHECK(overlay.maxMs() == doctest::Approx(5.0f));
    CHECK(overlay.averageWaitMs() == doctest::Approx(5.0f)); // Wait time is clamped to frame time
}

TEST_CASE("DebugOverlay: counters preserve insertion order, update in place, and can be removed") {
    DebugOverlay overlay;
    overlay.setCounter("chunks", "10");
    overlay.setCounter("memoria", "3 MB");
    overlay.setCounter("chunks", "12");
    REQUIRE(overlay.counters().size() == 2);
    CHECK(overlay.counters()[0].first == "chunks");
    CHECK(overlay.counters()[0].second == "12");
    overlay.removeCounter("chunks");
    REQUIRE(overlay.counters().size() == 1);
    CHECK(overlay.counters()[0].first == "memoria");
}

TEST_CASE("DebugOverlay: panel is a single batch with one bar per frame in the graph") {
    const Font font = Font::builtin();
    const Texture2D atlas;
    const auto quads = [&](int frames, bool counter) {
        DebugOverlay overlay;
        for (int i = 0; i < frames; i++) overlay.addFrame(16.0f);
        if (counter) overlay.setCounter("chunks", "10");
        Batch2D batch;
        const glm::vec2 size = overlay.build(batch, font, &atlas, {8, 8});
        CHECK(size.x >= float(DebugOverlay::kHistory));
        CHECK(size.y > DebugOverlay::kGraphHeight + 2 * font.lineHeight());
        CHECK(batch.commands().size() == 1); // Everything in one draw call
        return batch.quadCount();
    };
    CHECK(quads(61, false) == quads(60, false) + 1); // One more bar (same text: 63 FPS, 16.0 ms)
    CHECK(quads(60, true) == quads(60, false) + 9);  // "chunks: 10" = 9 visible glyphs
}

TEST_CASE("DebugOverlay: setProfile copies entries and indents them in build()") {
    Profiler profiler;
    profiler.beginFrame();
    {
        MGE_PROFILE_SCOPE(profiler, "frame");
        { MGE_PROFILE_SCOPE(profiler, "update"); }
    }
    profiler.endFrame();

    DebugOverlay overlay;
    overlay.setProfile(profiler);

    REQUIRE(overlay.profileEntries().size() == 2);
    CHECK(overlay.profileEntries()[0].name == "frame");
    CHECK(overlay.profileEntries()[0].depth == 0);
    CHECK(overlay.profileEntries()[1].name == "update");
    CHECK(overlay.profileEntries()[1].depth == 1);

    const Font font = Font::builtin();
    Batch2D batchWithoutProfile;
    DebugOverlay overlayWithoutProfile;
    const glm::vec2 sizeWithout = overlayWithoutProfile.build(batchWithoutProfile, font, nullptr);

    Batch2D batchWithProfile;
    const glm::vec2 sizeWith = overlay.build(batchWithProfile, font, nullptr);

    CHECK(sizeWith.y > sizeWithout.y);
    CHECK(batchWithProfile.vertices().size() > batchWithoutProfile.vertices().size());
}

TEST_CASE("Render: performance overlay with fixed frame timings (#43)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    DebugOverlay overlay;
    // 60 FPS with occasional 25 ms (yellow) and 45 ms (red) spikes
    for (std::size_t i = 0; i < DebugOverlay::kHistory; i++)
        overlay.addFrame(i % 60 == 30 ? 45.0f : i % 20 == 10 ? 25.0f : 15.0f + float(i % 7) * 0.2f, 9.0f);
    overlay.setCounter("dibujo", "312 llamadas, 845k triangulos");
    overlay.setCounter("chunks", "248 cargados, 162 mallados");
    overlay.setCounter("", "F1 panel  F3 chunks");
    const mge_test::Image image =
        drawUi(gpu.device(), 320, 180, 1.0f, [&](Renderer2D& ui) { overlay.draw(ui); });

    const mge_test::GoldenResult result = mge_test::compareWithGolden("debug_overlay", image);
    if (!result.message.empty()) MESSAGE(result.message);
    CHECK(result.passed);
}

// --- #44: regression guard for old HUD bugs (invisible, upside-down, and colorless labels) ---

TEST_CASE("Render: HUD text renders in pixels, upright, in the requested color, regardless of winding "
          "(#44)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    constexpr float kScale = 2.0f;
    const glm::vec4 yellow(1.0f, 0.9f, 0.2f, 1.0f);
    const mge_test::Image image = drawUi(gpu.device(), 64, 40, 1.0f, [&](Renderer2D& ui) {
        ui.text({0, 0}, "F", yellow, kScale); // Top-left, in pixels (KI#1)
        ui.line({60, 36}, {20, 36}, yellow,
                2.0f); // Right-to-left: opposite triangle winding (KI#2)
    });
    // Every pixel of 'F' in the glyph table, scaled 2x, must be in place: upright (KI#18) and yellow
    // (KI#19); unlit pixels must match the background
    const unsigned char* bits = builtinFontGlyphBits(U'F');
    REQUIRE(bits != nullptr);
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++) {
            CAPTURE(x);
            CAPTURE(y);
            const std::uint8_t* p = image.pixel(std::uint32_t(x * 2 + 1), std::uint32_t(y * 2 + 1));
            if (bits[y] >> x & 1u) {
                CHECK(p[0] > 230);
                CHECK(p[1] > 200);
                CHECK(p[2] < 80);
            } else {
                CHECK(p[0] < 60);
            }
        }
    const std::uint8_t* line = image.pixel(40, 36);
    CHECK(line[0] > 230);
}

// --- 2D Platformer (#45): full 2D pipeline (levels from assets/levels + Renderer2D) ---

TEST_CASE("Render: 2D platformer, level 4 (ice, snow, water, bridge) (#45)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    std::string error;
    auto level = platformer::loadLevel("levels/level4.txt", &error);
    REQUIRE_MESSAGE(level.has_value(), error);
    platformer::Platformer game(std::move(*level));
    // Walk right a bit and land on the ground: camera follows
    for (int i = 0; i < 90; i++) game.step({0.6f, false}, 1.0f / 60.0f);
    const mge_test::Image image =
        drawUi(gpu.device(), 960, 384, 1.0f, [&](Renderer2D& ui) { platformer::drawScene(ui, game, 4); });
    const mge_test::GoldenResult result = mge_test::compareWithGolden("platformer_level4", image);
    if (!result.message.empty()) MESSAGE(result.message);
    CHECK(result.passed);

    // At night, with lights (#529)
    platformer::NightLook night(gpu.device());
    const mge_test::Image dark = drawUi(gpu.device(), 960, 384, 1.0f,
                                        [&](Renderer2D& ui) { platformer::drawScene(ui, game, 4, &night); });
    const mge_test::GoldenResult darkResult = mge_test::compareWithGolden("platformer_level4_night", dark);
    if (!darkResult.message.empty()) MESSAGE(darkResult.message);
    CHECK(darkResult.passed);
}

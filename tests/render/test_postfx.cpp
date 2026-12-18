// Post-processing chain (#215): HDR scene target, bloom, tonemapping, grading, vignette, FXAA, low-res +
// palette quantization, custom passes
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/graphics/PostProcess.h>
#include <mge/procgen/Primitives.h>
#include <shaders/post_invert_frag.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <set>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    constexpr std::uint32_t kSize = 96;
    constexpr int kN = static_cast<int>(kSize);
    constexpr SDL_GPUTextureFormat kOutput = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;

    // A grey floor, an over-bright white box (sun 1.8, boxes turned so edges are diagonal: HDR values for
    // bloom) and a red box
    struct Scene {
        GpuMesh floor;
        GpuMesh white;
        GpuMesh red;

        explicit Scene(GpuDevice& device)
            : floor(device.uploadMesh(primitives::plane(10.0f, 10.0f, 1, 1, {0.25f, 0.27f, 0.3f, 1.0f}))),
              white(device.uploadMesh(primitives::box(glm::vec3(1.2f), {1.0f, 1.0f, 1.0f, 1.0f}))),
              red(device.uploadMesh(primitives::box(glm::vec3(1.0f), {0.9f, 0.15f, 0.1f, 1.0f}))) {}

        void draw(MeshRenderer& renderer, std::uint32_t width, std::uint32_t height) const {
            const glm::vec3 eye(1.5f, 3.0f, 6.0f);
            const glm::mat4 viewProj =
                glm::perspectiveRH_ZO(glm::radians(50.0f), float(width) / float(height), 0.1f, 50.0f) *
                glm::lookAt(eye, glm::vec3(0.0f, 0.6f, 0.0f), glm::vec3(0, 1, 0));
            Lighting lighting = Lighting::unlit();
            lighting.sunDirection = glm::normalize(glm::vec3(-0.4f, -1.0f, -0.6f));
            lighting.sunColor = glm::vec3(1.8f);
            lighting.skyAmbient = lighting.groundAmbient = glm::vec3(0.25f);
            renderer.setCamera(viewProj, eye);
            renderer.setLighting(lighting);
            renderer.draw(floor, glm::mat4(1.0f));
            renderer.draw(white, glm::rotate(glm::translate(glm::mat4(1.0f), glm::vec3(-1.0f, 0.6f, 0.0f)),
                                             0.6f, glm::vec3(0, 1, 0)));
            renderer.draw(red, glm::rotate(glm::translate(glm::mat4(1.0f), glm::vec3(1.2f, 0.5f, 0.5f)),
                                           -0.4f, glm::vec3(0, 1, 0)));
        }
    };

    struct Fixture {
        GpuTestContext gpu;
        std::unique_ptr<MeshRenderer> hdr; // Scene format
        std::unique_ptr<MeshRenderer> ldr; // Straight to RGBA8 (reference without post)
        std::unique_ptr<PostProcess> post;
        std::unique_ptr<Scene> scene;

        bool ready() {
            if (!gpu.available()) return false;
            hdr = std::make_unique<MeshRenderer>(gpu.device(), PostProcess::kSceneFormat);
            ldr = std::make_unique<MeshRenderer>(gpu.device(), kOutput);
            post = std::make_unique<PostProcess>(gpu.device(), kOutput);
            scene = std::make_unique<Scene>(gpu.device());
            REQUIRE(hdr->valid());
            REQUIRE(post->valid());
            return true;
        }

        mge_test::Image direct(std::uint32_t size = kSize) {
            GpuDevice& device = gpu.device();
            GpuTexture target = device.createRenderTarget(size, size, kOutput);
            CommandBuffer cmd = device.acquireCommandBuffer();
            if (ldr->begin(cmd, target.get(), size, size, {0.2f, 0.25f, 0.35f, 1.0f})) {
                scene->draw(*ldr, size, size);
                ldr->end();
            }
            cmd.submitAndWait();
            return {size, size, device.downloadTexture(target, size, size)};
        }

        // 4×4 supersampled reference (box filter), the ideal an antialiasing filter approaches
        mge_test::Image supersampled() {
            constexpr std::uint32_t kFactor = 4;
            const mge_test::Image big = direct(kSize * kFactor);
            mge_test::Image out{kSize, kSize, std::vector<std::uint8_t>(std::size_t(kSize) * kSize * 4, 255)};
            for (std::uint32_t y = 0; y < kSize; ++y)
                for (std::uint32_t x = 0; x < kSize; ++x)
                    for (int c = 0; c < 3; ++c) {
                        int sum = 0;
                        for (std::uint32_t j = 0; j < kFactor; ++j)
                            for (std::uint32_t i = 0; i < kFactor; ++i)
                                sum += big.rgba[((std::size_t(y * kFactor + j) * kSize * kFactor) +
                                                 x * kFactor + i) *
                                                    4 +
                                                std::size_t(c)];
                        out.rgba[(std::size_t(y) * kSize + x) * 4 + std::size_t(c)] =
                            std::uint8_t(sum / int(kFactor * kFactor));
                    }
            return out;
        }

        mge_test::Image withPost(const PostSettings& settings) {
            GpuDevice& device = gpu.device();
            post->setSettings(settings);
            GpuTexture target = device.createRenderTarget(kSize, kSize, kOutput);
            CommandBuffer cmd = device.acquireCommandBuffer();
            SDL_GPUTexture* sceneTarget = post->beginScene(kSize, kSize);
            REQUIRE(sceneTarget);
            if (hdr->begin(cmd, sceneTarget, post->sceneWidth(), post->sceneHeight(),
                           {0.2f, 0.25f, 0.35f, 1.0f})) {
                scene->draw(*hdr, post->sceneWidth(), post->sceneHeight());
                hdr->end();
            }
            post->apply(cmd, target.get(), 1.0f);
            cmd.submitAndWait();
            return {kSize, kSize, device.downloadTexture(target, kSize, kSize)};
        }
    };

    const std::uint8_t* pixel(const mge_test::Image& image, int x, int y) {
        return &image.rgba[(std::size_t(y) * kSize + std::size_t(x)) * 4];
    }
    int brightness(const mge_test::Image& image, int x, int y) {
        const std::uint8_t* p = pixel(image, x, y);
        return (int(p[0]) + int(p[1]) + int(p[2])) / 3;
    }
    int maxDifference(const mge_test::Image& a, const mge_test::Image& b) {
        int worst = 0;
        for (std::size_t i = 0; i < a.rgba.size(); ++i)
            if (i % 4 != 3) worst = std::max(worst, std::abs(int(a.rgba[i]) - int(b.rgba[i])));
        return worst;
    }
    void checkGolden(const char* name, const mge_test::Image& image) {
        const mge_test::GoldenResult golden = mge_test::compareWithGolden(name, image);
        CHECK_MESSAGE(golden.passed, golden.message);
    }
} // namespace

TEST_CASE("Post: colour grading LUT is the identity by default and greys out at saturation 0 (#215)") {
    const ColorGrade identity;
    const std::vector<std::uint8_t> lut = buildGradingLut(identity, 4);
    REQUIRE(lut.size() == std::size_t(16 * 4 * 4));
    // Pixel (r + b·size, g) holds the graded (r, g, b)/(size − 1)
    for (int g = 0; g < 4; ++g)
        for (int b = 0; b < 4; ++b)
            for (int r = 0; r < 4; ++r) {
                const std::uint8_t* p = &lut[(std::size_t(g) * 16 + std::size_t(r + b * 4)) * 4];
                CHECK(p[0] == r * 85);
                CHECK(p[1] == g * 85);
                CHECK(p[2] == b * 85);
            }
    ColorGrade grey;
    grey.saturation = 0.0f;
    const glm::vec3 c = applyColorGrade(grey, {0.9f, 0.2f, 0.1f});
    CHECK(c.r == doctest::Approx(c.g));
    CHECK(c.g == doctest::Approx(c.b));
    ColorGrade warm;
    warm.temperature = 1.0f;
    const glm::vec3 w = applyColorGrade(warm, glm::vec3(0.5f));
    CHECK(w.r > w.b);
}

TEST_CASE("Post: the SMAA area texture covers the orthogonal patterns symmetrically (#369)") {
    const std::vector<std::uint8_t> area = buildSmaaAreaTexture();
    REQUIRE(area.size() == std::size_t(kSmaaAreaSize * kSmaaAreaSize * 2));
    // No crossing edges: nothing to blend
    CHECK(smaaOrthoArea(0, 0, 3.0f, 5.0f) == glm::vec2(0.0f));
    CHECK(smaaOrthoArea(4, 4, 3.0f, 5.0f) == glm::vec2(0.0f));
    // An L that turns towards the near side blends the near pixel only, most at the corner
    const glm::vec2 corner = smaaOrthoArea(3, 0, 0.0f, 9.0f);
    CHECK(corner.x > 0.3f);
    CHECK(corner.y == 0.0f);
    CHECK(smaaOrthoArea(3, 0, 4.0f, 5.0f).x < corner.x);
    // Mirror images: the same pattern seen from the other end
    for (const float left : {0.0f, 1.0f, 4.0f})
        for (const float right : {0.0f, 2.0f, 9.0f}) {
            const glm::vec2 a = smaaOrthoArea(3, 0, left, right), b = smaaOrthoArea(0, 3, right, left);
            CHECK(a.x == doctest::Approx(b.x));
            CHECK(a.y == doctest::Approx(b.y));
            // A Z shape is point-symmetric: the far half mirrors the near half
            const glm::vec2 z = smaaOrthoArea(1, 3, left, right), mirrored = smaaOrthoArea(1, 3, right, left);
            CHECK(z.x == doctest::Approx(mirrored.y));
        }
    // The full pixel's area stays within one pixel
    for (std::size_t i = 0; i < area.size(); i += 2) CHECK(int(area[i]) + int(area[i + 1]) <= 255);
}

TEST_CASE("Render: post-processing off matches direct rendering; each pass changes what it should (#215)") {
    Fixture f;
    if (!f.ready()) return;
    const mge_test::Image reference = f.direct();

    // Neutral settings: one composite pass, the same image as rendering straight to the output
    const mge_test::Image neutral = f.withPost(PostSettings{});
    CHECK(f.post->lastPassCount() == 1);
    CHECK(maxDifference(neutral, reference) <= 2);

    SUBCASE("bloom spreads light around the over-bright box") {
        PostSettings s;
        s.bloom = true;
        s.bloomIntensity = 1.0f;
        const mge_test::Image image = f.withPost(s);
        CHECK(f.post->lastPassCount() == 1 + 5 + 4); // Composite + 5 down + 4 up
        int brighter = 0;
        for (int i = 0; i < kN * kN; ++i)
            if (brightness(image, i % kSize, i / kSize) > brightness(neutral, i % kSize, i / kSize) + 4)
                ++brighter;
        CHECK(brighter > kN * kN / 20);
        checkGolden("postfx_bloom", image);
    }
    SUBCASE("ACES and AgX tonemapping compress the highlights differently") {
        PostSettings s;
        s.tonemap = Tonemap::Aces;
        const mge_test::Image aces = f.withPost(s);
        s.tonemap = Tonemap::AgX;
        const mge_test::Image agx = f.withPost(s);
        CHECK(maxDifference(aces, neutral) > 10);
        CHECK(maxDifference(agx, aces) > 10);
        checkGolden("postfx_aces", aces);
        checkGolden("postfx_agx", agx);
    }
    SUBCASE("colour grading at saturation 0 is greyscale") {
        PostSettings s;
        s.colorGrading = true;
        s.grade.saturation = 0.0f;
        const mge_test::Image image = f.withPost(s);
        for (int i = 0; i < kN * kN; i += 7) {
            const std::uint8_t* p = pixel(image, i % kSize, i / kSize);
            CHECK(std::abs(int(p[0]) - int(p[1])) <= 3);
            CHECK(std::abs(int(p[1]) - int(p[2])) <= 3);
        }
        s.grade = ColorGrade{};
        s.grade.temperature = 1.0f;
        s.grade.contrast = 1.2f;
        checkGolden("postfx_grade_warm", f.withPost(s));
    }
    SUBCASE("vignette darkens the corners, not the centre") {
        PostSettings s;
        s.vignette = 1.0f;
        const mge_test::Image image = f.withPost(s);
        CHECK(brightness(image, 1, 1) < brightness(neutral, 1, 1) - 20);
        CHECK(std::abs(brightness(image, kSize / 2, kSize / 2) - brightness(neutral, kSize / 2, kSize / 2)) <=
              2);
        checkGolden("postfx_vignette", image);
    }
    SUBCASE("FXAA smooths edges and leaves flat areas alone") {
        PostSettings s;
        s.fxaa = true;
        const mge_test::Image image = f.withPost(s);
        CHECK(f.post->lastPassCount() == 2);
        CHECK(maxDifference(image, neutral) > 10);
        CHECK(std::abs(brightness(image, 2, 2) - brightness(neutral, 2, 2)) <= 1); // Flat background
        checkGolden("postfx_fxaa", image);
    }
    SUBCASE("SMAA moves edges towards the supersampled image and leaves flat areas alone (#369)") {
        const mge_test::Image ideal = f.supersampled();
        // Mean error on the pixels where the aliased image and the ideal differ (the edges)
        const auto edgeError = [&](const mge_test::Image& image) {
            double sum = 0.0;
            int count = 0;
            for (int y = 0; y < kN; ++y)
                for (int x = 0; x < kN; ++x) {
                    if (std::abs(brightness(neutral, x, y) - brightness(ideal, x, y)) < 12) continue;
                    sum += std::abs(brightness(image, x, y) - brightness(ideal, x, y));
                    ++count;
                }
            return count ? sum / count : 0.0;
        };
        PostSettings smaa;
        smaa.antialiasing = Antialiasing::Smaa;
        const mge_test::Image image = f.withPost(smaa);
        CHECK(f.post->lastPassCount() == 4); // Composite, edges, weights, blend
        PostSettings fxaa;
        fxaa.antialiasing = Antialiasing::Fxaa;
        const mge_test::Image fxaaImage = f.withPost(fxaa);
        const double none = edgeError(neutral), withSmaa = edgeError(image), withFxaa = edgeError(fxaaImage);
        MESSAGE("mean edge error vs 4x4 supersampling: none ", none, ", FXAA ", withFxaa, ", SMAA ",
                withSmaa);
        CHECK(withSmaa < none * 0.75);
        CHECK(std::abs(brightness(image, 2, 2) - brightness(neutral, 2, 2)) <= 1); // Flat background
        checkGolden("postfx_smaa", image);
        // The legacy flag still selects FXAA
        PostSettings legacy;
        legacy.fxaa = true;
        CHECK(maxDifference(f.withPost(legacy), fxaaImage) == 0);
    }
    SUBCASE("low-res render scale and quantization (PS1 look)") {
        PostSettings s;
        s.renderScale = 0.25f;
        s.quantizeLevels = 4;
        s.dither = false;
        const mge_test::Image image = f.withPost(s);
        CHECK(f.post->sceneWidth() == kSize / 4);
        std::set<int> levels;
        for (std::size_t i = 0; i < image.rgba.size(); ++i)
            if (i % 4 != 3) levels.insert(image.rgba[i]);
        CHECK(levels.size() <= 4);
        // Nearest upscale: 4×4 blocks of one colour
        int mismatches = 0;
        for (int y = 0; y < kN; ++y)
            for (int x = 0; x < kN; ++x)
                if (std::memcmp(pixel(image, x, y), pixel(image, x / 4 * 4, y / 4 * 4), 3) != 0) ++mismatches;
        CHECK(mismatches == 0);
        checkGolden("postfx_ps1", f.withPost(PostSettings::ps1()));
        checkGolden("postfx_modern", f.withPost(PostSettings::modern()));
    }
    SUBCASE("a custom pass runs last, with its parameters") {
        const int invert = f.post->addPass(shaders::kPostInvertFrag);
        REQUIRE(invert == 0);
        f.post->setPassParams(invert, {glm::vec4(1.0f), glm::vec4(0.0f), glm::vec4(0.0f), glm::vec4(0.0f)});
        const mge_test::Image image = f.withPost(PostSettings{});
        CHECK(f.post->lastPassCount() == 2);
        for (int i = 0; i < kN * kN; i += 5) {
            const std::uint8_t* a = pixel(image, i % kSize, i / kSize);
            const std::uint8_t* b = pixel(neutral, i % kSize, i / kSize);
            CHECK(std::abs(int(a[0]) - (255 - int(b[0]))) <= 2);
        }
        f.post->setPassEnabled(invert, false);
        CHECK(maxDifference(f.withPost(PostSettings{}), neutral) <= 1);
    }
}

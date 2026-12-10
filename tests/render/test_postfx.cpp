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

        mge_test::Image direct() {
            GpuDevice& device = gpu.device();
            GpuTexture target = device.createRenderTarget(kSize, kSize, kOutput);
            CommandBuffer cmd = device.acquireCommandBuffer();
            if (ldr->begin(cmd, target.get(), kSize, kSize, {0.2f, 0.25f, 0.35f, 1.0f})) {
                scene->draw(*ldr, kSize, kSize);
                ldr->end();
            }
            cmd.submitAndWait();
            return {kSize, kSize, device.downloadTexture(target, kSize, kSize)};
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

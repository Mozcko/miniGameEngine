// Several cameras in one frame (#528): textures that are drawn into, split screen and mirrors
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/graphics/DayNight.h>
#include <mge/graphics/RenderTexture.h>
#include <mge/graphics/SceneViews.h>
#include <mge/graphics/Sky.h>
#include <mge/procgen/Primitives.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    constexpr SDL_GPUTextureFormat kFormat = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    constexpr std::uint32_t kSize = 128;

    // Two triangles from (-1, -1) to (1, 1) that look to +z
    MeshData quad() {
        MeshData mesh;
        mesh.positions = {{-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, 1, 0}};
        mesh.uvs = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
        mesh.normals.assign(4, {0, 0, 1});
        mesh.colors.assign(4, glm::vec4(1.0f));
        mesh.indices = {0, 1, 2, 0, 2, 3};
        return mesh;
    }

    struct Box {
        glm::vec3 position;
        glm::vec3 size;
        glm::vec4 color;
    };

    // Of the pixels, how many differ by more than 40 of 255 in some channel
    float different(const mge_test::Image& a, const mge_test::Image& b) {
        std::size_t count = 0;
        for (std::uint32_t y = 0; y < a.height; y++) {
            for (std::uint32_t x = 0; x < a.width; x++) {
                bool differs = false;
                for (int c = 0; c < 3; c++)
                    differs = differs || std::abs(int(a.pixel(x, y)[c]) - int(b.pixel(x, y)[c])) > 40;
                count += differs ? 1 : 0;
            }
        }
        return float(count) / float(a.width * a.height);
    }

    bool reddish(const std::uint8_t* pixel) {
        return pixel[0] > 200 && pixel[1] < 50 && pixel[2] < 50;
    }
    bool greenish(const std::uint8_t* pixel) {
        return pixel[0] < 50 && pixel[1] > 200 && pixel[2] < 50;
    }
    bool bluish(const std::uint8_t* pixel) {
        return pixel[0] < 50 && pixel[1] < 50 && pixel[2] > 200;
    }
} // namespace

TEST_CASE("Render: a RenderTexture shows its image the right way round on a mesh (#528)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, kFormat);
    RenderTexture view(device, 64, 64, true);
    REQUIRE(view);
    CHECK(view.texture().levels() == 7);
    const Texture2D* address = &view.texture();
    const GpuMesh plane = device.uploadMesh(quad());
    const std::uint8_t redPixel[4] = {255, 0, 0, 255}, greenPixel[4] = {0, 255, 0, 255};
    const Texture2D red = Texture2D::fromPixels(device, 1, 1, redPixel);
    const Texture2D green = Texture2D::fromPixels(device, 1, 1, greenPixel);
    GpuTexture target = device.createRenderTarget(kSize, kSize, kFormat);

    for (const bool mirrored : {false, true}) {
        CAPTURE(mirrored);
        CommandBuffer cmd = device.acquireCommandBuffer();
        // Red in the upper left corner, green in the lower right one, on blue
        REQUIRE(renderer.begin(cmd, view, {0.0f, 0.0f, 1.0f, 1.0f}));
        CHECK(renderer.depthTexture() == view.depth());
        renderer.setCamera(glm::mat4(1.0f));
        const auto corner = [](float x, float y) {
            return glm::translate(glm::mat4(1.0f), {x, y, 0.5f}) *
                   glm::scale(glm::mat4(1.0f), glm::vec3(0.5f, 0.5f, 1.0f));
        };
        renderer.draw(plane, corner(-0.5f, 0.5f), &red);
        renderer.draw(plane, corner(0.5f, -0.5f), &green);
        renderer.end();
        view.finish(cmd, mirrored);
        REQUIRE(renderer.begin(cmd, target.get(), kSize, kSize, {0, 0, 0, 1}));
        CHECK(renderer.depthTexture() != view.depth());
        renderer.setCamera(glm::mat4(1.0f));
        renderer.draw(plane, glm::translate(glm::mat4(1.0f), {0.0f, 0.0f, 0.5f}), &view.texture());
        renderer.end();
        REQUIRE(cmd.submitAndWait());

        const mge_test::Image image{kSize, kSize, device.downloadTexture(target, kSize, kSize)};
        const std::uint32_t left = kSize / 4, right = kSize * 3 / 4;
        CHECK(reddish(image.pixel(mirrored ? right : left, left)));
        CHECK(greenish(image.pixel(mirrored ? left : right, right)));
        CHECK(bluish(image.pixel(mirrored ? left : right, left)));
        CHECK(bluish(image.pixel(mirrored ? right : left, right)));
    }
    CHECK(&view.texture() == address);

    // It takes the format of the renderer, and is black until something is finished
    REQUIRE(view.setFormat(SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT));
    CHECK(view.format() == SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT);
    CHECK(view.texture().levels() == 7);
    CommandBuffer cmd = device.acquireCommandBuffer();
    REQUIRE(renderer.begin(cmd, target.get(), kSize, kSize, {1, 1, 1, 1}));
    renderer.draw(plane, glm::translate(glm::mat4(1.0f), {0.0f, 0.0f, 0.5f}), &view.texture());
    renderer.end();
    REQUIRE(cmd.submitAndWait());
    const mge_test::Image black{kSize, kSize, device.downloadTexture(target, kSize, kSize)};
    CHECK(int(black.pixel(50, 50)[0]) == 0);
    CHECK(int(black.pixel(50, 50)[2]) == 0);

    RenderTexture none;
    CHECK_FALSE(none);
    CommandBuffer unused = device.acquireCommandBuffer();
    CHECK_FALSE(renderer.begin(unused, none, glm::vec4(0.0f)));
    none.finish(unused);
    CHECK_FALSE(RenderTexture(device, 0, 10));
}

TEST_CASE("Render: every view of a split screen is the image it would be alone (#528)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, kFormat);
    SkyRenderer skyRenderer(device, kFormat, device.depthFormat());
    const SkySettings sky = DayNight{16.0f}.sky();
    const GpuMesh floor = device.uploadMesh(primitives::box({12.0f, 0.2f, 12.0f}, {0.6f, 0.6f, 0.5f, 1.0f}));
    const GpuMesh box = device.uploadMesh(primitives::box(glm::vec3(1.0f), {0.8f, 0.3f, 0.2f, 1.0f}));
    const std::vector<glm::vec3> boxes = {{0, 0.6f, 0}, {2, 0.6f, 1}, {-2, 1.6f, -1}, {1, 0.6f, -3}};

    SceneViews views(device);
    views.shadows.enabled = true;
    views.shadows.resolution = 512;
    views.shadows.maxDistance = 25.0f;
    SceneFrame frame;
    frame.width = kSize;
    frame.height = kSize;
    frame.lighting.sunDirection = glm::normalize(glm::vec3(-0.6f, -1.0f, -0.3f));
    frame.lighting.sunColor = glm::vec3(0.9f);
    frame.lighting.skyAmbient = frame.lighting.groundAmbient = glm::vec3(0.3f);
    frame.localLights = {LocalLight::point({1.0f, 2.0f, 2.0f}, {0.2f, 0.4f, 1.0f}, 1.0f, 4.0f)};
    frame.localLights[0].castsShadow = true;
    frame.skyRenderer = &skyRenderer;
    frame.sky = &sky;

    const auto drawn = [&](const std::vector<SceneView>& list, const glm::uvec2& size) {
        GpuTexture target = device.createRenderTarget(size.x, size.y, kFormat);
        CommandBuffer cmd = device.acquireCommandBuffer();
        frame.cmd = &cmd;
        frame.target = target.get();
        frame.width = size.x;
        frame.height = size.y;
        CHECK(views.render(
            renderer, frame, list,
            [&](MeshRenderer& r, const SceneView& view) {
                r.draw(floor, glm::mat4(1.0f));
                if (view.layers & 1u)
                    for (const glm::vec3& p : boxes) r.draw(box, glm::translate(glm::mat4(1.0f), p));
            },
            [&](ShadowPass& pass, const SceneView& view) {
                if (view.layers & 1u)
                    for (const glm::vec3& p : boxes) pass.draw(box, glm::translate(glm::mat4(1.0f), p));
            }));
        REQUIRE(cmd.submitAndWait());
        return mge_test::Image{size.x, size.y, device.downloadTexture(target, size.x, size.y)};
    };

    const glm::uvec2 size(200, 160);
    std::vector<SceneView> list(4);
    for (int i = 0; i < 4; i++) {
        SceneView& view = list[std::size_t(i)];
        view.rect = splitScreen(4, i);
        CHECK(view.size(size) == glm::uvec2(100, 80));
        const float angle = 0.4f + 1.3f * float(i);
        const glm::mat4 lookAt =
            glm::lookAt(glm::vec3(8.0f * std::sin(angle), 2.0f + float(i), 8.0f * std::cos(angle)),
                        glm::vec3(0.0f), glm::vec3(0, 1, 0));
        view.camera = viewCamera(lookAt, glm::perspectiveRH_ZO(0.9f, 1.25f, 0.1f, 100.0f));
    }
    // From above, without boxes; the sky is off
    const glm::mat4 above = glm::lookAt(glm::vec3(0, 20, 0), glm::vec3(0), glm::vec3(0, 0, -1));
    list[2].camera = viewCamera(above, glm::orthoRH_ZO(-10.0f, 10.0f, -8.0f, 8.0f, 1.0f, 40.0f));
    list[2].sky = false;
    list[3].layers = ~1u;

    const mge_test::Image together = drawn(list, size);
    CHECK(views.stats().totalDrawCalls() == 5 + 5 + 5 + 1);
    for (std::uint32_t i = 0; i < 4; i++) {
        CAPTURE(i);
        SceneView single = list[i];
        single.rect = {};
        const mge_test::Image alone = drawn({single}, {100, 80});
        mge_test::Image part{100, 80, {}};
        for (std::uint32_t y = 0; y < 80; y++) {
            const std::uint8_t* row = together.pixel(i % 2 * 100, i / 2 * 80 + y);
            part.rgba.insert(part.rgba.end(), row, row + 400);
        }
        CHECK(different(part, alone) < 0.002f);
    }
    const mge_test::GoldenResult result = mge_test::compareWithGolden("split_screen", together);
    if (!result.message.empty()) MESSAGE(result.message);
    CHECK(result.passed);

    // No views: only the background
    const mge_test::Image empty = drawn({}, size);
    CHECK(int(empty.pixel(3, 3)[0]) == 0);
    CHECK(views.stats().totalDrawCalls() == 0);
}

TEST_CASE("Render: a mirror shows the same as a hole with a mirrored room behind it (#528)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, kFormat);
    const std::vector<Box> room = {{{0.0f, -1.6f, 3.0f}, {8.0f, 0.2f, 6.0f}, {0.5f, 0.5f, 0.4f, 1.0f}},
                                   {{-1.2f, -0.5f, 1.5f}, {0.6f, 2.0f, 0.6f}, {0.9f, 0.2f, 0.1f, 1.0f}},
                                   {{1.0f, -1.0f, 2.5f}, {1.0f, 1.0f, 1.0f}, {0.1f, 0.7f, 0.2f, 1.0f}},
                                   {{0.2f, 1.2f, 4.5f}, {0.8f, 0.4f, 0.4f}, {0.2f, 0.3f, 0.9f, 1.0f}}};
    std::vector<GpuMesh> meshes;
    for (const Box& b : room) meshes.push_back(device.uploadMesh(primitives::box(b.size, b.color)));
    const GpuMesh plane = device.uploadMesh(quad());
    const GpuMesh wall = device.uploadMesh(primitives::box({4.0f, 3.0f, 0.2f}, {0.9f, 0.9f, 0.1f, 1.0f}));
    ViewWindow mirror;
    mirror.right = {1.6f, 0.0f, 0.0f};
    mirror.up = {0.0f, 1.2f, 0.0f};
    const glm::mat4 mirrorModel = glm::scale(glm::mat4(1.0f), glm::vec3(1.6f, 1.2f, 1.0f));

    const glm::vec3 eye(1.1f, 0.6f, 5.5f);
    SceneView main;
    main.camera = viewCamera(glm::lookAt(eye, glm::vec3(0.0f), glm::vec3(0, 1, 0)),
                             glm::perspectiveRH_ZO(0.7f, 1.0f, 0.1f, 100.0f));
    RenderTexture glass(device, 512, 384);
    SceneView reflected;
    const std::optional<CameraMatrices> camera = mirrorCamera(eye, mirror);
    REQUIRE(camera);
    reflected.camera = *camera;
    reflected.texture = &glass;
    reflected.mirrored = true;
    CHECK(reflected.size({kSize, kSize}) == glm::uvec2(512, 384));

    SceneViews views(device);
    GpuTexture target = device.createRenderTarget(kSize, kSize, kFormat);
    const auto image = [&](const std::vector<SceneView>& list, bool hole) {
        CommandBuffer cmd = device.acquireCommandBuffer();
        SceneFrame frame;
        frame.cmd = &cmd;
        frame.target = target.get();
        frame.width = frame.height = kSize;
        frame.clearColor = {0.7f, 0.8f, 0.9f, 1.0f};
        frame.lighting = Lighting::unlit();
        CHECK(views.render(renderer, frame, list, [&](MeshRenderer& r, const SceneView& view) {
            for (std::size_t i = 0; i < room.size(); i++) {
                r.draw(meshes[i], glm::translate(glm::mat4(1.0f), room[i].position));
                // The room behind the mirror
                if (hole)
                    r.draw(meshes[i],
                           glm::translate(glm::mat4(1.0f), room[i].position * glm::vec3(1, 1, -1)));
            }
            if (hole) return;
            // What the mirror hangs on is between the camera and the glass, but not in the image
            r.draw(wall, glm::translate(glm::mat4(1.0f), {0.0f, 0.0f, -0.15f}));
            if (!view.texture) r.draw(plane, mirrorModel, &glass.texture());
        }));
        REQUIRE(cmd.submitAndWait());
        return mge_test::Image{kSize, kSize, device.downloadTexture(target, kSize, kSize)};
    };

    const mge_test::Image mirrored = image({main, reflected}, false); // Textures come first in any order
    const mge_test::Image expected = image({main}, true);
    // Only inside of the mirror are they the same
    std::size_t compared = 0, wrong = 0;
    for (std::uint32_t y = 0; y < kSize; y++) {
        for (std::uint32_t x = 0; x < kSize; x++) {
            const glm::vec4 ndc(2.0f * (float(x) + 0.5f) / float(kSize) - 1.0f,
                                1.0f - 2.0f * (float(y) + 0.5f) / float(kSize), 1.0f, 1.0f);
            glm::vec4 end = glm::inverse(main.camera.viewProjection) * ndc;
            end /= end.w;
            const glm::vec3 direction = glm::vec3(end) - eye;
            const glm::vec3 at = eye + direction * (-eye.z / direction.z);
            if (std::abs(at.x) > 1.55f || std::abs(at.y) > 1.15f) continue;
            compared++;
            for (int c = 0; c < 3; c++) {
                if (std::abs(int(mirrored.pixel(x, y)[c]) - int(expected.pixel(x, y)[c])) > 40) {
                    wrong++;
                    break;
                }
            }
        }
    }
    MESSAGE(wrong, " of ", compared, " pixels differ");
    CHECK(compared > 3000);
    CHECK(float(wrong) < 0.02f * float(compared)); // Along the edges
    const mge_test::GoldenResult result = mge_test::compareWithGolden("mirror", mirrored);
    if (!result.message.empty()) MESSAGE(result.message);
    CHECK(result.passed);
}

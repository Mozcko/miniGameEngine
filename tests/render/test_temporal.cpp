// Motion vectors, temporal antialiasing and motion blur (#523)
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/core/View.h>
#include <mge/graphics/GpuScene.h>
#include <mge/graphics/JointPalette.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/graphics/MorphTargets.h>
#include <mge/graphics/MotionVectors.h>
#include <mge/graphics/PostProcess.h>
#include <mge/graphics/RenderQueue.h>
#include <mge/graphics/SceneViews.h>
#include <mge/procgen/Primitives.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/packing.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <vector>

using namespace mge;
using mge_test::GpuTestContext;
using mge_test::Image;

namespace {
    constexpr std::uint32_t kSize = 128;
    constexpr SDL_GPUTextureFormat kOutput = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;

    CameraMatrices lookFrom(const glm::vec3& eye, const glm::vec3& at) {
        return viewCamera(glm::lookAt(eye, at, glm::vec3(0, 1, 0)),
                          glm::perspectiveRH_ZO(glm::radians(50.0f), 1.0f, 0.1f, 60.0f));
    }

    glm::mat4 moved(const glm::vec3& by) {
        return glm::translate(glm::mat4(1.0f), by);
    }

    // In pixels, from the top-left corner
    glm::vec2 onImage(const CameraMatrices& camera, const glm::vec3& world) {
        const glm::vec4 clip = camera.viewProjection * glm::vec4(world, 1.0f);
        return (glm::vec2(clip) / clip.w * glm::vec2(0.5f, -0.5f) + 0.5f) * float(kSize);
    }

    struct Stage {
        explicit Stage(GpuDevice& d)
            : device(d), renderer(d, PostProcess::kSceneFormat), post(d, kOutput),
              output(d.createRenderTarget(kSize, kSize, kOutput)) {
            lighting.sunDirection = glm::normalize(glm::vec3(-0.4f, -1.0f, -0.6f));
            lighting.sunColor = glm::vec3(0.6f);
            lighting.skyAmbient = glm::vec3(0.4f);
            lighting.groundAmbient = glm::vec3(0.3f);
            post.setJitter(false);
        }
        GpuDevice& device;
        MeshRenderer renderer;
        PostProcess post;
        GpuTexture output;
        Lighting lighting = Lighting::unlit();
        CameraMatrices camera = lookFrom({0.0f, 2.0f, 6.0f}, {0.0f, 0.5f, 0.0f});
        bool depth = true;

        void frame(const std::function<void(MeshRenderer&)>& draw) {
            CommandBuffer cmd = device.acquireCommandBuffer();
            SDL_GPUTexture* scene = post.beginScene(kSize, kSize);
            const CameraMatrices drawn = post.setCamera(camera);
            REQUIRE(
                renderer.begin(cmd, scene, post.sceneWidth(), post.sceneHeight(), {0.05f, 0.06f, 0.1f, 1}));
            renderer.setMotion(post.motion());
            renderer.setCamera(drawn.viewProjection, drawn.position);
            renderer.setLighting(lighting);
            draw(renderer);
            renderer.end();
            post.setDepth(depth ? renderer.depthTexture() : nullptr, camera.projection);
            post.apply(cmd, output.get());
            REQUIRE(cmd.submitAndWait());
        }
        Image image() { return {kSize, kSize, device.downloadTexture(output, kSize, kSize)}; }
        // Of the last frame, in pixels
        std::vector<glm::vec2> motions() {
            const std::vector<std::uint8_t> bytes =
                device.downloadTexture(post.motion()->texture(), kSize, kSize, 4);
            REQUIRE(bytes.size() == kSize * kSize * 4);
            std::vector<glm::vec2> result(kSize * kSize);
            for (std::size_t i = 0; i < result.size(); i++) {
                std::uint32_t packed = 0;
                std::memcpy(&packed, &bytes[i * 4], 4);
                result[i] = glm::unpackHalf2x16(packed) * float(kSize);
            }
            return result;
        }
    };

    PostSettings with(Antialiasing antialiasing, float motionBlur = 0.0f) {
        PostSettings settings;
        settings.antialiasing = antialiasing;
        settings.motionBlur = motionBlur;
        return settings;
    }

    int difference(const Image& a, const Image& b, std::uint32_t x, std::uint32_t y) {
        int most = 0;
        for (int i = 0; i < 3; i++) most = std::max(most, std::abs(a.pixel(x, y)[i] - b.pixel(x, y)[i]));
        return most;
    }
    int differentPixels(const Image& a, const Image& b, int tolerance) {
        int count = 0;
        for (std::uint32_t y = 0; y < a.height; y++)
            for (std::uint32_t x = 0; x < a.width; x++) count += difference(a, b, x, y) > tolerance ? 1 : 0;
        return count;
    }
    double rms(const Image& a, const Image& b) {
        double sum = 0.0;
        for (std::size_t i = 0; i < a.rgba.size(); i++) {
            const double d = double(a.rgba[i]) - double(b.rgba[i]);
            sum += d * d;
        }
        return std::sqrt(sum / double(a.rgba.size()));
    }
} // namespace

TEST_CASE("Render: motion vectors of the camera and of all kinds of meshes (#523)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    Stage stage(device);
    REQUIRE(stage.post.valid());
    CHECK(stage.post.motion() == nullptr); // Nobody needs them
    stage.post.setSettings(with(Antialiasing::Taa));
    REQUIRE(stage.post.motion());

    const glm::vec4 white(1.0f);
    const GpuMesh floor = device.uploadMesh(primitives::box({20.0f, 0.1f, 20.0f}, white));
    const MeshData boxData = primitives::box(glm::vec3(0.8f), white);
    const GpuMesh box = device.uploadMesh(boxData);
    // Morph: up. Joints: two
    std::vector<MorphTarget> targets(2);
    targets[0].positions.assign(boxData.positions.size(), glm::vec3(0.0f, 1.0f, 0.0f));
    targets[1].positions.assign(boxData.positions.size(), glm::vec3(0.0f, 0.0f, 1.0f));
    const GpuMorphTargets morphTargets = uploadMorphTargets(device, targets, boxData.positions.size());
    const GpuSkinnedMesh skinned =
        device.uploadSkinnedMesh(boxData, std::vector<glm::u16vec4>(boxData.positions.size(), {0, 1, 0, 0}),
                                 std::vector<glm::vec4>(boxData.positions.size(), {0.5f, 0.5f, 0.0f, 0.0f}));
    JointPalette palette(device);
    std::vector<std::uint8_t> holes(2 * 1 * 4, 255);
    holes[7] = 0; // The right half of each face
    const Texture2D cutout = Texture2D::fromPixels(device, 2, 1, holes.data());
    GpuScene retained(device);

    // From one frame to the next
    const glm::vec3 behind(0.0f, 0.0f, -2.0f);
    const auto place = [&](int slot) { return glm::vec3(-2.0f + 1.4f * float(slot), 0.6f, 0.0f); };
    const glm::vec3 step(0.3f, 0.05f, 0.1f);
    GpuScene::Id object = GpuScene::kNoObject;
    const auto draw = [&](int frame, bool useGpuScene) {
        const glm::vec3 now = step * float(frame);
        const float half = 0.3f * float(frame);
        palette.clear();
        const std::uint32_t first = palette.add(std::vector<glm::mat4>(2, moved(now)));
        REQUIRE(palette.upload());
        // The queue: in another order each time, and with something new in it
        RenderQueue queue;
        DrawItem item{&box, moved(place(0) + now)};
        item.center = place(0);
        item.object = 7;
        DrawItem still{&box, moved(place(0) + behind), nullptr, MeshPass::Opaque, place(0) + behind};
        still.object = 8;
        if (frame == 1) {
            queue.add({&box, moved({0.0f, 0.0f, -8.0f})});
            queue.add(still);
            queue.add(item);
        } else {
            queue.add(item);
            queue.add(still);
        }
        queue.sort(stage.camera.position, {0.0f, 0.0f, frame == 1 ? -1.0f : 1.0f});
        stage.frame([&](MeshRenderer& r) {
            r.draw(floor, glm::mat4(1.0f));
            r.setGpuScene(useGpuScene ? &retained : nullptr);
            if (useGpuScene) {
                if (object == GpuScene::kNoObject) object = retained.add({&box, moved(place(0) + now)});
                retained.setModel(object, moved(place(0) + now));
                CHECK(r.submit(retained));
            } else {
                r.submit(queue);
            }
            r.drawSkinned(skinned, palette, first, 2, moved(place(1)));
            r.drawMorphed(box, MorphDraw::select(morphTargets, {half, 0.0f}), moved(place(2)));
            r.drawSkinnedMorphed(skinned.mesh, skinned.skin, palette, first, 2,
                                 MorphDraw::select(morphTargets, {half, 0.0f}), moved(place(3)));
            r.draw(box, moved(glm::vec3(0.0f, 2.2f, 0.0f) + now), &cutout, MeshPass::Cutout);
            r.setGpuScene(nullptr);
        });
    };

    for (const bool useGpuScene : {false, true}) {
        CAPTURE(useGpuScene);
        stage.post.resetHistory();
        const CameraMatrices before = lookFrom({0.1f, 2.0f, 6.0f}, {0.0f, 0.6f, 0.0f});
        const CameraMatrices now = lookFrom({-0.1f, 2.1f, 5.9f}, {0.05f, 0.65f, 0.0f});
        stage.camera = before;
        draw(0, useGpuScene);
        stage.camera = now;
        draw(1, useGpuScene);
        const std::vector<glm::vec2> motions = stage.motions();
        // A point of the image now, and where it was
        const auto check = [&](const char* what, const glm::vec3& worldNow, const glm::vec3& worldBefore) {
            const glm::vec2 at = onImage(now, worldNow);
            const glm::ivec2 pixel(at);
            REQUIRE(pixel.x >= 0);
            REQUIRE(pixel.y >= 0);
            REQUIRE(pixel.x < int(kSize));
            REQUIRE(pixel.y < int(kSize));
            const glm::vec2 expected = at - onImage(before, worldBefore);
            const glm::vec2 found = motions[std::size_t(pixel.y) * kSize + std::size_t(pixel.x)];
            CAPTURE(what);
            CAPTURE(expected.x);
            CAPTURE(expected.y);
            CAPTURE(found.x);
            CAPTURE(found.y);
            CHECK(glm::length(found - expected) < 0.12f); // The point isn't in the middle of the pixel
            return expected;
        };
        const glm::vec3 front(0.0f, 0.0f, 0.4f), up(0.0f, 0.3f, 0.0f);
        check("floor", {0.5f, 0.05f, 2.0f}, {0.5f, 0.05f, 2.0f});
        const glm::vec2 way = check("queue", place(0) + step + front, place(0) + front);
        CHECK(glm::length(way) > 2.0f);
        check("skinned", place(1) + step + front, place(1) + front);
        check("morphed", place(2) + up + front, place(2) + front);
        check("both", place(3) + step + up + front, place(3) + front);
        const glm::vec3 high(0.0f, 2.2f, 0.0f), side(0.2f, 0.0f, 0.0f);
        check("cutout", high + step + front - side, high + front - side);
        // Through its hole one sees the floor or the background, not the box
        const glm::vec2 hole = onImage(now, high + step + front + side);
        const glm::vec2 seen = motions[std::size_t(hole.y) * kSize + std::size_t(hole.x)];
        CHECK(glm::length(seen - (hole - onImage(before, high + front + side))) > 1.0f);
        CHECK(stage.post.motion()->moved() == 5);
        // And when all rest, nothing is drawn
        draw(1, useGpuScene);
        CHECK(stage.post.motion()->moved() == 0);
        for (const glm::vec2& m : stage.motions()) REQUIRE(glm::length(m) < 0.01f);
        // Neither after a cut
        stage.post.resetHistory();
        draw(2, useGpuScene);
        CHECK(stage.post.motion()->moved() == 0);
    }
}

TEST_CASE("Render: TAA leaves a still image as it is, and smooths it with jitter (#523)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    Stage stage(device);
    const GpuMesh floor = device.uploadMesh(primitives::box({20.0f, 0.1f, 20.0f}, {0.3f, 0.35f, 0.3f, 1}));
    const GpuMesh bar = device.uploadMesh(primitives::box({0.05f, 3.0f, 0.05f}, {0.9f, 0.85f, 0.7f, 1}));
    const auto draw = [&](MeshRenderer& r) {
        r.draw(floor, glm::mat4(1.0f));
        for (int i = 0; i < 9; i++)
            r.draw(bar, glm::rotate(moved({-2.0f + 0.5f * float(i), 1.0f, 0.0f}), 0.12f * float(i),
                                    glm::vec3(0, 0, 1)));
    };
    stage.frame(draw);
    const Image plain = stage.image();

    // As under MGE_DETERMINISTIC=1
    stage.post.setSettings(with(Antialiasing::Taa));
    for (int i = 0; i < 5; i++) stage.frame(draw);
    CHECK(differentPixels(stage.image(), plain, 1) == 0);

    // The truth: 8 × 8 samples per pixel
    Image exact{kSize, kSize, std::vector<std::uint8_t>(kSize * kSize * 4)};
    {
        constexpr std::uint32_t kFine = kSize * 8;
        PostProcess post(device, kOutput);
        const GpuTexture output = device.createRenderTarget(kFine, kFine, kOutput);
        CommandBuffer cmd = device.acquireCommandBuffer();
        SDL_GPUTexture* scene = post.beginScene(kFine, kFine);
        REQUIRE(stage.renderer.begin(cmd, scene, kFine, kFine, {0.05f, 0.06f, 0.1f, 1}));
        stage.renderer.setMotion(nullptr);
        stage.renderer.setCamera(stage.camera.viewProjection, stage.camera.position);
        draw(stage.renderer);
        stage.renderer.end();
        post.apply(cmd, output.get());
        REQUIRE(cmd.submitAndWait());
        const std::vector<std::uint8_t> fine = device.downloadTexture(output, kFine, kFine);
        for (std::uint32_t y = 0; y < kSize; y++)
            for (std::uint32_t x = 0; x < kSize; x++)
                for (std::uint32_t c = 0; c < 4; c++) {
                    std::uint32_t sum = 32;
                    for (std::uint32_t s = 0; s < 64; s++)
                        sum += fine[((y * 8 + s / 8) * kFine + x * 8 + s % 8) * 4 + c];
                    exact.rgba[(y * kSize + x) * 4 + c] = static_cast<std::uint8_t>(sum / 64);
                }
    }
    stage.post.setSettings(with(Antialiasing::Fxaa));
    stage.frame(draw);
    const double fxaa = rms(stage.image(), exact);
    stage.post.setSettings(with(Antialiasing::Taa));
    stage.post.setJitter(true);
    for (int i = 0; i < 24; i++) stage.frame(draw);
    const Image smooth = stage.image();
    const double none = rms(plain, exact), taa = rms(smooth, exact);
    CAPTURE(none);
    CAPTURE(fxaa);
    CAPTURE(taa);
    CHECK(taa < 0.5 * none);
    CHECK(taa < 0.7 * fxaa);
    // It rests: the next frames are the same, but for a little
    stage.frame(draw);
    CHECK(differentPixels(stage.image(), smooth, 24) < 20);
    const auto golden = mge_test::compareWithGolden("taa", smooth);
    CHECK_MESSAGE(golden.passed, golden.message);
}

TEST_CASE("Render: TAA follows what moves, without trails, and forgets it at a cut (#523)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    Stage stage(device);
    const GpuMesh floor = device.uploadMesh(primitives::box({20.0f, 0.1f, 20.0f}, {0.3f, 0.35f, 0.3f, 1}));
    const GpuMesh box = device.uploadMesh(primitives::box(glm::vec3(1.0f), {0.9f, 0.3f, 0.2f, 1}));
    const auto drawAt = [&](float x) {
        return [&, x](MeshRenderer& r) {
            r.draw(floor, glm::mat4(1.0f));
            r.draw(box, moved({x, 0.8f, 0.0f}));
        };
    };
    const auto x = [](int frame) { return -2.0f + 0.15f * float(frame); };
    constexpr int kFrames = 20;
    stage.frame(drawAt(x(kFrames)));
    const Image plain = stage.image();
    stage.post.setJitter(true);
    stage.post.setSettings(with(Antialiasing::Taa));
    for (int i = 0; i <= kFrames; i++) stage.frame(drawAt(x(i)));
    const Image moving = stage.image();
    // Edges differ, but not what it has left behind, nor its face: compare what is even in the plain image
    int compared = 0, wrong = 0;
    for (std::uint32_t py = 2; py < kSize - 2; py++)
        for (std::uint32_t px = 2; px < kSize - 2; px++) {
            bool even = true;
            for (int dy = -2; dy <= 2 && even; dy++)
                for (int dx = -2; dx <= 2 && even; dx++) {
                    const std::uint8_t* a = plain.pixel(px, py);
                    const std::uint8_t* b = plain.pixel(px + std::uint32_t(dx), py + std::uint32_t(dy));
                    even = std::abs(a[0] - b[0]) + std::abs(a[1] - b[1]) + std::abs(a[2] - b[2]) < 12;
                }
            if (!even) continue;
            compared++;
            wrong += difference(plain, moving, px, py) > 6 ? 1 : 0;
        }
    CHECK(compared > 10000);
    CHECK(wrong == 0);
    CHECK(differentPixels(plain, moving, 12) > 20); // The edges are smooth

    // A cut: the first frame is as without TAA, with this frame's jitter at most
    stage.post.setJitter(false);
    stage.camera = lookFrom({0.0f, 2.0f, -6.0f}, {0.0f, 0.5f, 0.0f});
    stage.frame(drawAt(0.0f));
    const Image cut = stage.image();
    stage.post.setSettings({});
    stage.frame(drawAt(0.0f));
    CHECK(differentPixels(cut, stage.image(), 1) == 0);
}

TEST_CASE("Render: TAA without depth or camera is FXAA (#523)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    Stage stage(device);
    const GpuMesh box = device.uploadMesh(primitives::box(glm::vec3(1.0f), {0.9f, 0.3f, 0.2f, 1}));
    const auto draw = [&](MeshRenderer& r) {
        r.draw(box, glm::rotate(moved({0.0f, 0.8f, 0.0f}), 0.4f, glm::vec3(0.3f, 1.0f, 0.2f)));
    };
    stage.post.setSettings(with(Antialiasing::Fxaa));
    stage.frame(draw);
    const Image fxaa = stage.image();
    stage.post.setSettings(with(Antialiasing::Taa, 0.5f));
    stage.depth = false;
    for (int i = 0; i < 3; i++) stage.frame(draw);
    CHECK(differentPixels(stage.image(), fxaa, 0) == 0);

    // SceneViews: one view of the whole window has all that TAA needs, two of them don't
    SceneViews views(device);
    SceneFrame frame;
    frame.lighting = stage.lighting;
    frame.clearColor = {0.05f, 0.06f, 0.1f, 1.0f};
    frame.post = &stage.post;
    const auto render = [&](const std::vector<SceneView>& list) {
        CommandBuffer cmd = device.acquireCommandBuffer();
        frame.cmd = &cmd;
        frame.target = stage.post.beginScene(kSize, kSize);
        frame.width = stage.post.sceneWidth();
        frame.height = stage.post.sceneHeight();
        CHECK(views.render(stage.renderer, frame, list, [&](MeshRenderer& r, const SceneView&) { draw(r); }));
        stage.post.apply(cmd, stage.output.get());
        REQUIRE(cmd.submitAndWait());
        return stage.image();
    };
    SceneView whole;
    whole.camera = stage.camera;
    render({whole});
    const std::uint32_t passes = stage.post.lastPassCount();
    render({whole});
    CHECK(stage.post.lastPassCount() == passes);
    SceneView left = whole;
    left.rect = splitScreen(2, 0);
    SceneView right = whole;
    right.rect = splitScreen(2, 1);
    const Image split = render({left, right});
    CHECK(stage.post.lastPassCount() == 2); // Composite and FXAA
    stage.post.setSettings(with(Antialiasing::Fxaa));
    CHECK(differentPixels(split, render({left, right}), 0) == 0);
}

TEST_CASE("Render: motion blur of what moves, and only of that (#523)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    Stage stage(device);
    const GpuMesh floor = device.uploadMesh(primitives::box({20.0f, 0.1f, 20.0f}, {0.3f, 0.35f, 0.3f, 1}));
    const GpuMesh box = device.uploadMesh(primitives::box(glm::vec3(1.0f), {0.9f, 0.3f, 0.2f, 1}));
    float x = 0.0f;
    const auto draw = [&](MeshRenderer& r) {
        r.draw(floor, glm::mat4(1.0f));
        r.draw(box, moved({x, 0.8f, 0.0f}));
        r.draw(box, moved({-1.7f, 0.8f, -3.0f}));
    };
    stage.frame(draw);
    const Image sharp = stage.image();

    stage.post.setSettings(with(Antialiasing::None, 1.0f));
    for (int i = 0; i < 2; i++) stage.frame(draw);
    CHECK(differentPixels(stage.image(), sharp, 0) == 0); // Nothing moves

    x = -0.2f;
    stage.frame(draw);
    x = 0.0f;
    stage.frame(draw);
    const Image blurred = stage.image();
    // 0.2 to the right: about 5 pixels, half of that on each side of its edges
    const glm::vec2 edge = onImage(stage.camera, {0.5f, 0.8f, 0.5f});
    const glm::vec2 perUnit = onImage(stage.camera, {1.5f, 0.8f, 0.5f}) - edge;
    CHECK(perUnit.x * 0.2f > 4.0f);
    const auto row = static_cast<std::uint32_t>(edge.y);
    const auto at = [&](const Image& image, int column) {
        return int(image.pixel(static_cast<std::uint32_t>(column), row)[0]);
    };
    int last = int(edge.x) + 2; // Column of the box
    while (last > int(edge.x) - 3 && at(sharp, last) < 120) last--;
    CHECK(at(sharp, last) > at(sharp, last + 1) + 60);
    CHECK(at(blurred, last + 1) > at(sharp, last + 1) + 20); // It covers this a part of the time
    CHECK(at(blurred, last) < at(sharp, last) - 4);
    CHECK(std::abs(at(blurred, last + 6) - at(sharp, last + 6)) < 2); // Farther than it went
    CHECK(std::abs(at(blurred, last - 7) - at(sharp, last - 7)) < 2);
    // The one that rests stays sharp
    int wrong = 0;
    for (std::uint32_t py = 0; py < kSize; py++)
        for (std::uint32_t px = 0; px < 30; px++) wrong += difference(blurred, sharp, px, py) > 0 ? 1 : 0;
    CHECK(wrong == 0);
    const auto golden = mge_test::compareWithGolden("motion_blur", blurred);
    CHECK_MESSAGE(golden.passed, golden.message);

    // A cut is no motion, whatever moves
    x = 0.3f;
    stage.post.resetHistory();
    stage.frame(draw);
    const Image jumped = stage.image();
    stage.post.setSettings({});
    stage.frame(draw);
    CHECK(differentPixels(jumped, stage.image(), 0) == 0);
    stage.post.setSettings(with(Antialiasing::None, 1.0f));
    for (int i = 0; i < 2; i++) stage.frame(draw);
    stage.camera = lookFrom({0.0f, 2.0f, -6.0f}, {0.0f, 0.5f, 0.0f});
    stage.frame(draw);
    const Image cut = stage.image();
    stage.post.setSettings({});
    stage.frame(draw);
    CHECK(differentPixels(cut, stage.image(), 0) == 0);
}

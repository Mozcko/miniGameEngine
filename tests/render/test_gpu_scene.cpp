// GPU-driven rendering (#521): the same images as the CPU path, and what the GPU leaves out
#include "../InfinitePerspective.h"
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/core/Random.h>
#include <mge/core/math/Geometry.h>
#include <mge/graphics/GpuScene.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/graphics/ShadowMap.h>
#include <mge/procgen/Primitives.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cstdlib>
#include <optional>
#include <vector>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    constexpr std::uint32_t kWidth = 200;
    constexpr std::uint32_t kHeight = 150;
    const glm::vec3 kEye(0.0f, 3.0f, 22.0f);

    CameraMatrices cameraAt(const glm::vec3& eye, const glm::vec3& target = glm::vec3(0.0f)) {
        return viewCamera(
            glm::lookAt(eye, target, glm::vec3(0, 1, 0)),
            glm::perspectiveRH_ZO(glm::radians(55.0f), float(kWidth) / float(kHeight), 0.1f, 80.0f));
    }

    Lighting sunlight() {
        Lighting lighting = Lighting::unlit();
        lighting.sunDirection = glm::normalize(glm::vec3(-0.5f, -1.0f, -0.6f));
        lighting.sunColor = glm::vec3(0.8f);
        lighting.skyAmbient = lighting.groundAmbient = glm::vec3(0.3f);
        return lighting;
    }

    // Meshes and textures of a test. Released before the device
    struct Assets {
        explicit Assets(GpuDevice& device)
            : box(device.uploadMesh(primitives::box(glm::vec3(0.5f), glm::vec4(0.9f, 0.6f, 0.3f, 1.0f)))),
              ball(device.uploadMesh(primitives::uvSphere(0.6f, 12, 8, glm::vec4(0.4f, 0.7f, 0.9f, 1.0f)))),
              leaf(device.uploadMesh(primitives::box(glm::vec3(0.6f), glm::vec4(1.0f)))) {
            std::vector<std::uint8_t> pixels;
            for (int i = 0; i < 64; i++) {
                const bool leafy = (i / 8 + i % 8) % 2 == 0;
                pixels.insert(pixels.end(), {60, std::uint8_t(120 + i), 50, std::uint8_t(leafy ? 255 : 0)});
            }
            holes = Texture2D::fromPixels(device, 8, 8, pixels.data());
            for (std::size_t i = 3; i < pixels.size(); i += 4) pixels[i] = 255;
            solid = Texture2D::fromPixels(device, 8, 8, pixels.data());
        }
        GpuMesh box, ball, leaf;
        Texture2D holes, solid;
    };

    // Objects of every kind that a scene takes, and some it does not
    RenderQueue mixedQueue(const Assets& assets, int count, std::uint32_t seed = 521) {
        Pcg32 random(seed);
        const auto between = [&random](float low, float high) {
            return low + (high - low) * random.nextFloat01();
        };
        RenderQueue queue;
        for (int i = 0; i < count; i++) {
            const float x = between(-16.0f, 16.0f);
            const float y = between(-7.0f, 7.0f);
            const float z = between(-40.0f, 14.0f);
            const float turn = between(0.0f, 6.0f);
            const float scale = between(0.4f, 1.8f);
            DrawItem item;
            item.model = glm::scale(glm::rotate(glm::translate(glm::mat4(1.0f), {x, y, z}), turn,
                                                glm::normalize(glm::vec3(1, 2, 1))),
                                    glm::vec3(scale));
            item.center = {x, y, z};
            item.mesh = i % 3 == 0 ? &assets.ball : &assets.box;
            if (i % 5 == 1) item.texture = &assets.solid;
            if (i % 7 == 2) item.material = MeshMaterial::pbr(0.8f, 0.3f, {0.1f, 0.0f, 0.2f});
            if (i % 7 == 4) item.material.detailStrength = 0.3f;
            if (i % 11 == 5) item.material.flash = {1.0f, 0.1f, 0.1f, 0.5f};
            if (i % 6 == 3) {
                item.mesh = &assets.leaf;
                item.texture = &assets.holes;
                item.pass = MeshPass::Cutout;
                item.material.doubleSided = i % 12 == 3;
            }
            if (i % 23 == 7) {
                item.mesh = &assets.box;
                item.texture = &assets.solid;
                item.pass = MeshPass::Transparent;
            }
            queue.add(item);
        }
        return queue;
    }

    struct Frame {
        mge_test::Image image;
        RenderStats stats;
    };

    Frame render(GpuDevice& device, MeshRenderer& renderer, RenderQueue& queue, const CameraMatrices& camera,
                 ShadowMap* shadows = nullptr) {
        queue.sort(camera.position, -glm::vec3(glm::inverse(camera.view)[2]));
        GpuTexture target = device.createRenderTarget(kWidth, kHeight);
        CommandBuffer cmd = device.acquireCommandBuffer();
        const Lighting lighting = sunlight();
        if (shadows)
            shadows->render(cmd, computeShadowCascades(camera, lighting.sunDirection, shadows->settings()),
                            [&](ShadowPass& pass) { pass.submit(queue); });
        if (renderer.begin(cmd, target.get(), kWidth, kHeight, {0.1f, 0.1f, 0.12f, 1.0f})) {
            renderer.setCamera(camera.viewProjection, camera.position);
            renderer.setLighting(lighting);
            renderer.setShadows(shadows);
            renderer.submit(queue);
            renderer.end();
        }
        cmd.submitAndWait();
        return {{kWidth, kHeight, device.downloadTexture(target, kWidth, kHeight)}, renderer.stats()};
    }

    int differences(const mge_test::Image& a, const mge_test::Image& b, int tolerance = 1) {
        if (a.rgba.empty() || a.rgba.size() != b.rgba.size()) return -1;
        int count = 0;
        for (std::size_t i = 0; i < a.rgba.size(); i += 4) {
            int most = 0;
            for (std::size_t c = 0; c < 4; c++)
                most = std::max(most, std::abs(int(a.rgba[i + c]) - int(b.rgba[i + c])));
            if (most > tolerance) count++;
        }
        return count;
    }
} // namespace

TEST_CASE("RenderQueue: a revision for its items, whatever their order (#521)") {
    GpuMesh mesh;
    mesh.indexCount = 3;
    RenderQueue queue;
    for (int i = 0; i < 3; i++)
        queue.add({&mesh, glm::mat4(1.0f), nullptr, MeshPass::Opaque, {0, 0, float(i)}});
    const std::uint64_t revision = queue.revision();
    CHECK(revision != 0);
    CHECK(queue.revision() == revision);
    queue.sort(glm::vec3(0.0f), {0, 0, -1});
    CHECK(queue.revision() == revision);
    CHECK(queue.items().front().sequence == 2);
    const RenderQueue copy = queue;
    CHECK(copy.revision() == revision);
    queue.add({&mesh});
    CHECK(queue.items().back().sequence == 3);
    CHECK(queue.revision() != revision);
    CHECK(copy.revision() == revision);
    queue.clear();
    queue.add({&mesh});
    CHECK(queue.items().back().sequence == 0);
    CHECK(queue.revision() != revision);
}

TEST_CASE("Render: a GpuScene draws the same image as the CPU (#521)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    const Assets assets(device);
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    ShadowSettings settings;
    settings.enabled = true;
    settings.resolution = 512;
    ShadowMap shadows(device, settings);
    GpuScene scene(device);
    REQUIRE(scene.valid());
    RenderQueue queue = mixedQueue(assets, 900);

    bool withShadows = false;
    SUBCASE("without shadows") {}
    SUBCASE("with shadows") {
        withShadows = true;
    }
    SUBCASE("without occlusion") {
        scene.occlusion = false;
    }
    SUBCASE("with every object as an occluder") {
        scene.occluderSize = 0.0f;
    }
    ShadowMap* const shadowMap = withShadows ? &shadows : nullptr;
    for (const glm::vec3& eye : {kEye, glm::vec3(-15.0f, 6.0f, 5.0f), glm::vec3(2.0f, 0.5f, -10.0f)}) {
        const CameraMatrices camera = cameraAt(eye);
        renderer.setGpuScene(nullptr);
        shadows.setGpuScene(nullptr);
        const Frame cpu = render(device, renderer, queue, camera, shadowMap);
        renderer.setGpuScene(&scene);
        shadows.setGpuScene(&scene);
        const Frame scened = render(device, renderer, queue, camera, shadowMap);
        CHECK(differences(cpu.image, scened.image) == 0);
        CHECK(scened.stats.gpuObjects == scene.size());
        CHECK(cpu.stats.totalDrawCalls() == 900);
        CHECK(scened.stats.drawCalls[0] <= 4); // Two meshes, with and without a texture
        CHECK(scened.stats.drawCalls[1] == 2); // Single and double-sided
        CHECK(scened.stats.drawCalls[2] == cpu.stats.drawCalls[2]);
    }
}

TEST_CASE("Render: a GpuScene culls like Frustum, and hides what is behind a wall (#521)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    const Assets assets(device);
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    GpuScene scene(device);
    renderer.setGpuScene(&scene);
    RenderQueue queue = mixedQueue(assets, 1500, 7);
    const CameraMatrices camera = cameraAt(kEye);

    scene.occlusion = false;
    render(device, renderer, queue, camera);
    int inView = 0;
    std::uint64_t triangles = 0;
    for (const DrawItem& item : queue.items()) {
        if (!GpuScene::accepts(item) || !camera.frustum.intersects(worldBounds(*item.mesh, item.model)))
            continue;
        inView++;
        triangles += item.mesh->indexCount / 3;
    }
    CHECK(inView > 300);
    CHECK(inView < int(scene.size()) - 100);
    CHECK(int(scene.readDrawn().objects) == inView);
    CHECK(scene.readDrawn().triangles == triangles);

    // A wall in front of most of them, with a gap that must stay open
    const auto wall = [&](float x, float width) {
        queue.add({&assets.box, glm::scale(glm::translate(glm::mat4(1.0f), {x, 0.0f, 15.5f}),
                                           {width * 2.0f, 18.0f, 0.4f})});
    };
    wall(-3.1f, 6.0f);
    wall(3.1f, 6.0f);
    renderer.setGpuScene(nullptr);
    const Frame cpu = render(device, renderer, queue, camera);
    renderer.setGpuScene(&scene);
    const Frame all = render(device, renderer, queue, camera);
    CHECK(int(scene.readDrawn().objects) == inView + 2);
    scene.occlusion = true;
    const Frame some = render(device, renderer, queue, camera);
    const int drawn = int(scene.readDrawn().objects);
    MESSAGE(drawn, " of ", inView + 2, " drawn");
    CHECK(drawn < inView / 2);
    CHECK(differences(cpu.image, all.image) == 0);
    CHECK(differences(cpu.image, some.image) == 0);
}

TEST_CASE("Render: a GpuScene follows its objects, and sends only what changed (#521)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    Assets assets(device);
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    GpuScene scene(device);
    const CameraMatrices camera = cameraAt(kEye);

    // The same items as a queue for the CPU and as objects of a scene
    const RenderQueue source = mixedQueue(assets, 600, 3);
    std::vector<DrawItem> items;
    std::vector<GpuScene::Id> ids;
    for (const DrawItem& item : source.items()) {
        if (item.pass == MeshPass::Transparent) {
            CHECK(scene.add(item) == GpuScene::kNoObject);
            continue;
        }
        items.push_back(item);
        ids.push_back(scene.add(item));
    }
    REQUIRE(scene.size() == items.size());
    const auto compare = [&] {
        RenderQueue queue;
        for (std::size_t i = 0; i < items.size(); i++) {
            if (items[i].mesh) queue.add(items[i]);
        }
        const Frame cpu = render(device, renderer, queue, camera);
        GpuTexture target = device.createRenderTarget(kWidth, kHeight);
        CommandBuffer cmd = device.acquireCommandBuffer();
        REQUIRE(renderer.begin(cmd, target.get(), kWidth, kHeight, {0.1f, 0.1f, 0.12f, 1.0f}));
        renderer.setCamera(camera.viewProjection, camera.position);
        CHECK(renderer.submit(scene));
        renderer.end();
        cmd.submitAndWait();
        const mge_test::Image scened{kWidth, kHeight, device.downloadTexture(target, kWidth, kHeight)};
        CHECK(differences(cpu.image, scened) == 0);
        return scene.takeUploads();
    };
    GpuScene::Uploads uploads = compare();
    CHECK(uploads.objects == items.size());
    CHECK(uploads.rebuilds == 1);
    uploads = compare(); // Nothing moved
    CHECK(uploads.objects == 0);
    CHECK(uploads.rebuilds == 0);

    for (const std::size_t i : {std::size_t(4), std::size_t(5), std::size_t(300)}) {
        // Never two faces in the same plane, where the order of the draws decides
        items[i].model = glm::translate(
            glm::mat4(1.0f), {float(i % 7), 1.0f + 0.13f * float(i % 7), 12.0f - 0.17f * float(i % 7)});
        scene.setModel(ids[i], items[i].model);
        scene.setModel(ids[i], items[i].model);
    }
    uploads = compare();
    CHECK(uploads.objects == 3);
    CHECK(uploads.rebuilds == 0);

    // Another colour in the table, without another list of draws
    items[300].material.flash = {0.0f, 1.0f, 0.0f, 1.0f};
    CHECK(scene.set(ids[300], items[300]));
    uploads = compare();
    CHECK(uploads.objects == 1);
    CHECK(uploads.rebuilds == 0);

    // Another mesh and texture, some removed, others in their place
    items[5].mesh = &assets.leaf;
    items[5].texture = &assets.solid;
    CHECK(scene.set(ids[5], items[5]));
    for (std::size_t i = 10; i < 200; i += 3) {
        scene.remove(ids[i]);
        scene.remove(ids[i]); // Again: nothing
        CHECK_FALSE(scene.set(ids[i], items[i]));
        items[i].mesh = nullptr;
    }
    uploads = compare();
    CHECK(uploads.objects == 1);
    CHECK(uploads.rebuilds == 1);
    for (std::size_t i = 10; i < 100; i += 3) {
        items[i] = items[i + 1];
        items[i].model = glm::translate(
            glm::mat4(1.0f), {float(i % 9) - 4.0f, 0.05f * float(i) - 3.0f, 10.0f - 0.03f * float(i)});
        ids[i] = scene.add(items[i]);
        CHECK(ids[i] < items.size()); // The ids of removed ones
    }
    compare();

    // A mesh that changes in place
    assets.box =
        device.uploadMesh(primitives::box(glm::vec3(0.8f, 0.3f, 0.5f), glm::vec4(0.2f, 0.9f, 0.3f, 1.0f)));
    uploads = compare();
    CHECK(uploads.objects == 0);
    CHECK(uploads.rebuilds == 1);

    scene.clear();
    items.clear();
    ids.clear();
    CHECK(scene.size() == 0);
    compare();
    items.push_back(source.items().front());
    scene.add(items.front());
    compare();
}

TEST_CASE("Render: a GpuScene in several views of a frame, while its objects change between them (#521)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    const Assets assets(device);
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    GpuScene scene(device);
    RenderQueue first = mixedQueue(assets, 500, 11);
    RenderQueue second = mixedQueue(assets, 700, 12);
    const CameraMatrices camera = cameraAt(kEye);
    const auto split = [&](GpuScene* gpuScene) {
        renderer.setGpuScene(gpuScene);
        GpuTexture target = device.createRenderTarget(kWidth * 2, kHeight);
        CommandBuffer cmd = device.acquireCommandBuffer();
        REQUIRE(renderer.begin(cmd, target.get(), kWidth * 2, kHeight, {0.0f, 0.0f, 0.0f, 1.0f}));
        renderer.setLighting(sunlight());
        for (const std::uint32_t x : {0u, 1u}) {
            RenderQueue& queue = x == 0 ? first : second;
            queue.sort(camera.position, -glm::vec3(glm::inverse(camera.view)[2]));
            renderer.setViewport({x * kWidth, 0, kWidth, kHeight});
            renderer.setCamera(camera.viewProjection, camera.position);
            renderer.submit(queue);
        }
        renderer.end();
        cmd.submitAndWait();
        return mge_test::Image{kWidth * 2, kHeight, device.downloadTexture(target, kWidth * 2, kHeight)};
    };
    const mge_test::Image cpu = split(nullptr);
    CHECK(differences(cpu, split(&scene)) == 0);
    CHECK(differences(cpu, split(&scene)) == 0);
    // In a frame, the same queue is sent once for all of its views
    scene.takeUploads();
    render(device, renderer, first, camera);
    scene.takeUploads();
    render(device, renderer, first, cameraAt({3, 3, 20}));
    CHECK(scene.takeUploads().objects == 0);
}

TEST_CASE("Render: a GpuScene of any size, with every kind of projection (#521)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    Assets assets(device);
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    GpuScene scene(device);
    const glm::mat4 view = glm::lookAt(kEye, glm::vec3(0.0f), glm::vec3(0, 1, 0));
    const float aspect = float(kWidth) / float(kHeight);
    const CameraMatrices cameras[] = {
        cameraAt(kEye), viewCamera(view, mge_test::infinitePerspective(glm::radians(55.0f), aspect, 0.1f)),
        viewCamera(view, glm::orthoRH_ZO(-12.0f, 12.0f, -9.0f, 9.0f, 0.1f, 80.0f))};
    // Around the 128 objects of a workgroup
    for (const int count : {1, 2, 127, 128, 129, 256, 257}) {
        CAPTURE(count);
        RenderQueue queue = mixedQueue(assets, count, std::uint32_t(count));
        for (const CameraMatrices& camera : cameras) {
            renderer.setGpuScene(nullptr);
            const Frame cpu = render(device, renderer, queue, camera);
            renderer.setGpuScene(&scene);
            const Frame scened = render(device, renderer, queue, camera);
            CHECK(differences(cpu.image, scened.image) == 0);
        }
    }
    // Without bounds it can't be culled, nor does it hide others
    assets.box.boundsRadius = 0.0f;
    RenderQueue behind;
    for (int i = 0; i < 5; i++) {
        DrawItem item;
        item.mesh = &assets.box;
        item.model = glm::translate(glm::mat4(1.0f), {0.0f, 0.0f, 100.0f});
        behind.add(item);
    }
    render(device, renderer, behind, cameras[0]);
    CHECK(scene.readDrawn().objects == 5);
}

// GPU instancing (#214): queue batching on the CPU, and instanced draws identical to single draws
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/graphics/InstanceBuffer.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/procgen/Primitives.h>

#include <glm/gtc/matrix_transform.hpp>

#include <cstdlib>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    constexpr std::uint32_t kSize = 128;
    const glm::vec3 kEye(0.0f, 9.0f, 14.0f);

    glm::mat4 viewProj() {
        return glm::perspectiveRH_ZO(glm::radians(50.0f), 1.0f, 0.1f, 60.0f) *
               glm::lookAt(kEye, glm::vec3(0.0f), glm::vec3(0, 1, 0));
    }

    glm::mat4 cubeModel(int i) {
        const glm::vec3 p(float(i % 10) - 4.5f, 0.0f, float(i / 10) - 4.5f);
        return glm::rotate(glm::translate(glm::mat4(1.0f), p * 1.3f), float(i) * 0.3f, glm::vec3(0, 1, 0));
    }

    template <typename Draw> mge_test::Image render(GpuDevice& device, MeshRenderer& renderer, Draw&& draw) {
        GpuTexture target = device.createRenderTarget(kSize, kSize);
        CommandBuffer cmd = device.acquireCommandBuffer();
        if (renderer.begin(cmd, target.get(), kSize, kSize, {0.1f, 0.1f, 0.12f, 1.0f})) {
            renderer.setCamera(viewProj(), kEye);
            Lighting lighting = Lighting::unlit();
            lighting.sunDirection = glm::normalize(glm::vec3(-0.4f, -1.0f, -0.3f));
            lighting.sunColor = glm::vec3(0.7f);
            lighting.skyAmbient = lighting.groundAmbient = glm::vec3(0.3f);
            renderer.setLighting(lighting);
            draw();
            renderer.end();
        }
        cmd.submitAndWait();
        return {kSize, kSize, device.downloadTexture(target, kSize, kSize)};
    }
} // namespace

TEST_CASE("batchQueue: opaque/cutout items sharing a mesh become one instanced batch (#214)") {
    GpuMesh a, b;
    a.indexCount = b.indexCount = 36;
    a.boundsRadius = b.boundsRadius = 1.0f;
    RenderQueue queue;
    for (int i = 0; i < 5; ++i)
        queue.add({&a, cubeModel(i), nullptr, MeshPass::Opaque, glm::vec3(float(i)), {}});
    for (int i = 0; i < 3; ++i)
        queue.add({&b, cubeModel(i), nullptr, MeshPass::Opaque, glm::vec3(float(i) + 0.5f), {}});
    queue.add({&a, cubeModel(9), nullptr, MeshPass::Cutout, glm::vec3(0.0f), {}});
    queue.add({&a, cubeModel(7), nullptr, MeshPass::Transparent, glm::vec3(1.0f), {}});
    queue.add({&a, cubeModel(8), nullptr, MeshPass::Transparent, glm::vec3(2.0f), {}});
    MeshMaterial detailed;
    detailed.detailStrength = 0.2f;
    queue.add({&a, cubeModel(3), nullptr, MeshPass::Opaque, glm::vec3(0.0f), detailed}); // Different material
    queue.sort(glm::vec3(0.0f, 0.0f, -10.0f), glm::vec3(0, 0, 1));
    std::vector<MeshInstance> instances;
    const std::vector<InstanceBatch> batches = batchQueue(queue, instances);
    // Opaque: {a × 5}, {b × 3}, {a detailed × 1}; cutout: {a × 1}; transparent: 2 single draws
    REQUIRE(batches.size() == 6);
    CHECK(instances.size() == 10);
    int opaque = 0, transparentSingles = 0;
    for (const InstanceBatch& batch : batches) {
        if (batch.pass == MeshPass::Opaque) ++opaque;
        if (!batch.instanced) ++transparentSingles;
    }
    CHECK(opaque == 3);
    CHECK(transparentSingles == 2);
    CHECK(batches.back().pass == MeshPass::Transparent); // Transparent last, in queue (back-to-front) order
    std::uint32_t total = 0;
    for (const InstanceBatch& batch : batches)
        if (batch.instanced) total += batch.count;
    CHECK(total == 10);
    // worldBounds scales the radius with the model
    const Sphere s = worldBounds(a, glm::scale(glm::translate(glm::mat4(1.0f), {3, 0, 0}), glm::vec3(2.0f)));
    CHECK(s.center == glm::vec3(3, 0, 0));
    CHECK(s.radius == doctest::Approx(2.0f));
}

TEST_CASE("batchQueue: cellSize splits a group by world cell, so a batch stays local for its lights (#452)") {
    GpuMesh a;
    a.indexCount = 36;
    a.boundsRadius = 1.0f;
    RenderQueue queue;
    const auto at = [](float x, float z) { return glm::translate(glm::mat4(1.0f), {x, 0.0f, z}); };
    // Two clusters 100 m apart, three items each (the first two of each share a 10 m cell)
    for (const glm::vec2 c : {glm::vec2(0.0f), glm::vec2(100.0f, 0.0f)}) {
        queue.add({&a, at(c.x + 1.0f, c.y + 1.0f), nullptr, MeshPass::Opaque, glm::vec3(0.0f), {}});
        queue.add({&a, at(c.x + 4.0f, c.y + 2.0f), nullptr, MeshPass::Opaque, glm::vec3(0.0f), {}});
        queue.add({&a, at(c.x + 15.0f, c.y + 2.0f), nullptr, MeshPass::Opaque, glm::vec3(0.0f), {}});
    }
    std::vector<MeshInstance> instances;
    CHECK(batchQueue(queue, instances).size() == 1); // Default: one batch across 115 m
    instances.clear();
    const std::vector<InstanceBatch> batches = batchQueue(queue, instances, 10.0f);
    REQUIRE(batches.size() == 4); // {0,0}: 2, {1,0}: 1, {10,0}: 2, {11,0}: 1
    CHECK(instances.size() == 6);
    for (const InstanceBatch& batch : batches) {
        glm::vec3 lo(1e9f), hi(-1e9f);
        for (std::uint32_t i = batch.first; i < batch.first + batch.count; ++i) {
            lo = glm::min(lo, glm::vec3(instances[i].model[3]));
            hi = glm::max(hi, glm::vec3(instances[i].model[3]));
        }
        CHECK(glm::length(hi - lo) < 10.0f); // Every batch fits in a cell
    }
    // Negative coordinates fall in their own cells too (floor, not truncation)
    RenderQueue around;
    around.add({&a, at(-1.0f, 0.0f), nullptr, MeshPass::Opaque, glm::vec3(0.0f), {}});
    around.add({&a, at(1.0f, 0.0f), nullptr, MeshPass::Opaque, glm::vec3(0.0f), {}});
    instances.clear();
    CHECK(batchQueue(around, instances, 10.0f).size() == 2);
}

TEST_CASE(
    "Render: 100 instanced cubes look exactly like 100 single draws; culling drops off-screen ones (#214)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    InstanceBuffer instances(device);
    REQUIRE(renderer.valid());
    REQUIRE(instances.valid());
    const GpuMesh cube = device.uploadMesh(primitives::box(glm::vec3(1.0f), {0.85f, 0.6f, 0.3f, 1.0f}));

    const mge_test::Image singles = render(device, renderer, [&] {
        for (int i = 0; i < 100; ++i) renderer.draw(cube, cubeModel(i));
    });
    CHECK(renderer.drawCalls() == 100);

    const Frustum frustum = Frustum::fromViewProjection(viewProj());
    instances.clear();
    for (int i = 0; i < 100; ++i) CHECK(instances.addCulled(frustum, cube, cubeModel(i)));
    CHECK_FALSE(instances.addCulled(frustum, cube, glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, 40))));
    CHECK(instances.size() == 100);
    REQUIRE(instances.upload());
    const mge_test::Image instanced =
        render(device, renderer, [&] { renderer.drawInstanced(cube, instances, 0, 100); });
    CHECK(renderer.drawCalls() == 1);
    CHECK(renderer.stats().instances == 100);
    int different = 0;
    for (std::size_t i = 0; i < singles.rgba.size(); ++i)
        different += std::abs(int(singles.rgba[i]) - int(instanced.rgba[i])) > 1;
    CHECK(different == 0);
    const mge_test::GoldenResult golden = mge_test::compareWithGolden("instanced_cubes", instanced);
    CHECK_MESSAGE(golden.passed, golden.message);

    // Tint per instance, and the queue path
    RenderQueue queue;
    for (int i = 0; i < 100; ++i)
        queue.add({&cube, cubeModel(i), nullptr, MeshPass::Opaque, glm::vec3(cubeModel(i)[3]), {}});
    queue.sort(kEye, glm::normalize(-kEye));
    instances.clear();
    const std::vector<InstanceBatch> batches = batchQueue(queue, instances.instances());
    REQUIRE(instances.upload());
    const mge_test::Image viaQueue = render(device, renderer, [&] { renderer.submit(batches, instances); });
    CHECK(renderer.drawCalls() == 1);
    different = 0;
    for (std::size_t i = 0; i < singles.rgba.size(); ++i)
        different += std::abs(int(singles.rgba[i]) - int(viaQueue.rgba[i])) > 1;
    CHECK(different == 0);

    // Growing past the initial capacity
    instances.clear();
    for (int i = 0; i < 3000; ++i) instances.add({cubeModel(i % 100), glm::vec4(1.0f), glm::vec4(0.0f)});
    REQUIRE(instances.upload());
    CHECK(instances.capacity() >= 3000);
}

TEST_CASE("MeshMaterial::flash mixes the lit colour toward a solid colour; batches keep flashes apart") {
    // Batching: the same mesh with and without a flash must not share an instanced batch
    {
        GpuMesh a;
        a.indexCount = 36;
        a.boundsRadius = 1.0f;
        MeshMaterial flashed;
        flashed.flash = {1.0f, 1.0f, 1.0f, 0.8f};
        RenderQueue queue;
        queue.add({&a, cubeModel(0), nullptr, MeshPass::Opaque, glm::vec3(0.0f), {}});
        queue.add({&a, cubeModel(1), nullptr, MeshPass::Opaque, glm::vec3(1.0f), flashed});
        queue.add({&a, cubeModel(2), nullptr, MeshPass::Opaque, glm::vec3(2.0f), {}});
        std::vector<MeshInstance> instances;
        const std::vector<InstanceBatch> batches = batchQueue(queue, instances);
        REQUIRE(batches.size() == 2);
        CHECK(batches[0].count == 2);
        CHECK(batches[1].count == 1);
        CHECK(batches[1].material.flash.a == doctest::Approx(0.8f));
    }

    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    InstanceBuffer instances(device);
    REQUIRE(renderer.valid());
    const GpuMesh cube = device.uploadMesh(primitives::box(glm::vec3(2.0f), {0.2f, 0.4f, 0.8f, 1.0f}));
    const glm::mat4 centre(1.0f);
    auto centrePixel = [](const mge_test::Image& image) {
        const std::size_t i = (std::size_t(kSize / 2) * kSize + kSize / 2) * 4;
        return glm::ivec3(image.rgba[i], image.rgba[i + 1], image.rgba[i + 2]);
    };

    const glm::ivec3 plain = centrePixel(render(device, renderer, [&] { renderer.draw(cube, centre); }));
    MeshMaterial red;
    red.flash = {1.0f, 0.0f, 0.0f, 1.0f};
    const glm::ivec3 solid = centrePixel(
        render(device, renderer, [&] { renderer.draw(cube, centre, nullptr, MeshPass::Opaque, red); }));
    CHECK(solid == glm::ivec3(255, 0, 0));
    MeshMaterial half;
    half.flash = {1.0f, 1.0f, 1.0f, 0.5f};
    const glm::ivec3 mixed = centrePixel(
        render(device, renderer, [&] { renderer.draw(cube, centre, nullptr, MeshPass::Opaque, half); }));
    for (int c = 0; c < 3; ++c) CHECK(std::abs(mixed[c] - (plain[c] + 255) / 2) <= 2);

    // The instanced path takes the flash from the batch's material
    REQUIRE(instances.valid());
    instances.clear();
    instances.add({centre, glm::vec4(1.0f), glm::vec4(0.0f)});
    REQUIRE(instances.upload());
    const glm::ivec3 instanced = centrePixel(render(device, renderer, [&] {
        renderer.drawInstanced(cube, instances, 0, 1, nullptr, MeshPass::Opaque, red);
    }));
    CHECK(instanced == glm::ivec3(255, 0, 0));
}

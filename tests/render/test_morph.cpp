// Morph targets (#368): mesh_morph.vert / mesh_skinned_morph.vert must match the CPU reference
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/core/anim/Morph.h>
#include <mge/core/ecs/Transform.h>
#include <mge/graphics/GpuModel.h>
#include <mge/graphics/InstanceBuffer.h>
#include <mge/graphics/JointPalette.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/graphics/MorphTargets.h>
#include <mge/graphics/RenderQueue.h>
#include <mge/procgen/Primitives.h>

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    constexpr std::uint32_t kSize = 96;

    // A sphere with 10 targets: 0 "bulge" (the top swells along the normals), 1 "squash" (flattens the
    // top), 2..9 small sideways shears
    MeshData blob() {
        return primitives::icosphere(0.8f, 3, {0.9f, 0.6f, 0.3f, 1.0f});
    }

    std::vector<MorphTarget> blobTargets(const MeshData& mesh) {
        std::vector<MorphTarget> targets(10);
        for (std::size_t v = 0; v < mesh.positions.size(); ++v) {
            const glm::vec3 p = mesh.positions[v];
            const float top = std::max(p.y, 0.0f);
            targets[0].positions.push_back(mesh.normals[v] * 0.6f * top);
            targets[0].normals.push_back(glm::vec3(0.0f, 0.3f * top, 0.0f));
            targets[1].positions.push_back(glm::vec3(0.0f, -0.5f * top, 0.0f));
            for (int t = 2; t < 10; ++t)
                targets[std::size_t(t)].positions.push_back(
                    glm::vec3(0.05f * float(t - 1) * p.y, 0.0f, 0.0f));
        }
        return targets;
    }

    template <typename DrawFn>
    mge_test::Image render(GpuDevice& device, MeshRenderer& renderer, DrawFn&& draw) {
        GpuTexture target = device.createRenderTarget(kSize, kSize);
        CommandBuffer cmd = device.acquireCommandBuffer();
        if (renderer.begin(cmd, target.get(), kSize, kSize, {0.1f, 0.1f, 0.12f, 1.0f})) {
            const glm::mat4 proj = glm::perspectiveRH_ZO(glm::radians(45.0f), 1.0f, 0.1f, 20.0f);
            const glm::vec3 eye(0.0f, 1.0f, 4.0f);
            renderer.setCamera(proj * glm::lookAt(eye, glm::vec3(0.0f, 0.2f, 0.0f), glm::vec3(0, 1, 0)), eye);
            Lighting lighting = Lighting::unlit();
            lighting.sunDirection = glm::normalize(glm::vec3(-0.5f, -0.7f, -0.6f));
            lighting.sunColor = glm::vec3(0.8f);
            lighting.skyAmbient = glm::vec3(0.35f);
            lighting.groundAmbient = glm::vec3(0.2f);
            renderer.setLighting(lighting);
            draw();
            renderer.end();
        }
        cmd.submitAndWait();
        return {kSize, kSize, device.downloadTexture(target, kSize, kSize)};
    }

    int differingPixels(const mge_test::Image& a, const mge_test::Image& b, int tolerance) {
        int count = 0;
        for (std::size_t i = 0; i < a.rgba.size(); i += 4)
            for (std::size_t c = 0; c < 3; ++c)
                if (std::abs(int(a.rgba[i + c]) - int(b.rgba[i + c])) > tolerance) {
                    count++;
                    break;
                }
        return count;
    }

    // CPU reference with the same 8 targets the GPU blends
    MeshData cpuMorphed(const MeshData& base, const std::vector<MorphTarget>& targets,
                        const std::vector<float>& weights) {
        std::uint32_t indices[kMaxMorphTargetsPerDraw];
        float values[kMaxMorphTargetsPerDraw];
        const int count = selectMorphTargets(weights, indices, values);
        std::vector<float> used(weights.size(), 0.0f);
        for (int i = 0; i < count; ++i) used[indices[i]] = values[i];
        MeshData out = base;
        applyMorphTargets(out.positions, out.normals, targets, used);
        return out;
    }
} // namespace

TEST_CASE("Render: GPU morph targets match the CPU reference, with the 8 largest of 10 weights (#368)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    REQUIRE(renderer.valid());
    const MeshData base = blob();
    const std::vector<MorphTarget> targets = blobTargets(base);
    const GpuMesh mesh = device.uploadMesh(base);
    const GpuMorphTargets morph = uploadMorphTargets(device, targets, base.positions.size());
    REQUIRE(morph.valid());
    CHECK(morph.targetCount == 10);

    const glm::mat4 model(1.0f);
    const std::vector<float> weights = {0.8f, 0.3f, 0.01f, -0.4f, 0.2f, 0.02f, 0.3f, 0.25f, 0.15f, 0.1f};
    const MorphDraw draw = MorphDraw::select(morph, weights);
    CHECK(draw.count == 8);
    const mge_test::Image gpuImage =
        render(device, renderer, [&] { renderer.drawMorphed(mesh, draw, model); });
    CHECK(renderer.drawCalls() == 1);
    const GpuMesh reference = device.uploadMesh(cpuMorphed(base, targets, weights));
    const mge_test::Image cpuImage = render(device, renderer, [&] { renderer.draw(reference, model); });
    CHECK(differingPixels(gpuImage, cpuImage, 6) < int(kSize * kSize / 100));
    // The morph really moved something
    const mge_test::Image baseImage = render(device, renderer, [&] { renderer.draw(mesh, model); });
    CHECK(differingPixels(gpuImage, baseImage, 6) > int(kSize * kSize / 20));
    // No active target = the base mesh through the plain pipeline
    const mge_test::Image zero =
        render(device, renderer, [&] { renderer.drawMorphed(mesh, MorphDraw::select(morph, {}), model); });
    CHECK(differingPixels(zero, baseImage, 0) == 0);

    const mge_test::GoldenResult result = mge_test::compareWithGolden("morph_bulge", gpuImage);
    CHECK_MESSAGE(result.passed, result.message);

    // Through a RenderQueue and instanced batching: the morphed item stays a single morphed draw
    RenderQueue queue;
    DrawItem item{&mesh, model, nullptr, MeshPass::Opaque, glm::vec3(0.0f), {}};
    item.morph = draw;
    queue.add(item);
    InstanceBuffer instances(device);
    const std::vector<InstanceBatch> batches = batchQueue(queue, instances.instances());
    REQUIRE(batches.size() == 1);
    CHECK_FALSE(batches[0].instanced);
    const mge_test::Image batched = render(device, renderer, [&] { renderer.submit(batches, instances); });
    CHECK(differingPixels(batched, gpuImage, 0) == 0);
}

TEST_CASE("Render: morph targets combine with skinning like the CPU (morph, then skin) (#368)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    JointPalette palette(device);
    REQUIRE(renderer.valid());
    const MeshData base = blob();
    const std::vector<MorphTarget> targets = blobTargets(base);
    const std::vector<glm::u16vec4> joints(base.positions.size(), glm::u16vec4(0, 1, 0, 0));
    std::vector<glm::vec4> skinWeights;
    for (const glm::vec3& p : base.positions) {
        const float t = glm::clamp(p.x * 0.6f + 0.5f, 0.0f, 1.0f);
        skinWeights.push_back({1.0f - t, t, 0.0f, 0.0f});
    }
    const GpuMesh mesh = device.uploadMesh(base);
    const GpuBuffer skin = device.uploadSkinAttributes(joints, skinWeights);
    const GpuMorphTargets morph = uploadMorphTargets(device, targets, base.positions.size());
    const std::vector<glm::mat4> jointMatrices = {
        glm::translate(glm::mat4(1.0f), glm::vec3(-0.2f, 0.0f, 0.0f)),
        glm::rotate(glm::translate(glm::mat4(1.0f), glm::vec3(0.2f, 0.1f, 0.0f)), glm::radians(25.0f),
                    glm::vec3(0, 0, 1))};
    palette.clear();
    const std::uint32_t first = palette.add(jointMatrices);
    REQUIRE(palette.upload());

    const std::vector<float> weights = {1.0f, 0.4f};
    const mge_test::Image gpuImage = render(device, renderer, [&] {
        renderer.drawSkinnedMorphed(mesh, skin, palette, first, 2, MorphDraw::select(morph, weights),
                                    glm::mat4(1.0f));
    });
    MeshData reference = cpuMorphed(base, targets, weights);
    for (std::size_t i = 0; i < reference.positions.size(); ++i) {
        reference.positions[i] =
            skinPosition(jointMatrices, reference.positions[i], joints[i], skinWeights[i]);
        const glm::mat3 blended =
            skinWeights[i].x * glm::mat3(jointMatrices[0]) + skinWeights[i].y * glm::mat3(jointMatrices[1]);
        reference.normals[i] = glm::normalize(blended * reference.normals[i]);
    }
    const GpuMesh cpuMesh = device.uploadMesh(reference);
    const mge_test::Image cpuImage =
        render(device, renderer, [&] { renderer.draw(cpuMesh, glm::mat4(1.0f)); });
    CHECK(differingPixels(gpuImage, cpuImage, 6) < int(kSize * kSize / 100));
}

TEST_CASE("Render: glTF morph weights through ECS, from code and from an AnimationPlayer (#368)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    REQUIRE(renderer.valid());

    // A glTF model built in code: one node with the blob and its "bulge"/"squash" targets
    const MeshData base = blob();
    std::vector<MorphTarget> targets = blobTargets(base);
    targets.resize(2);
    GltfModel source;
    GltfPrimitive prim;
    prim.mesh = base;
    prim.targets = targets;
    GltfMesh gltfMesh;
    gltfMesh.primitives.push_back(prim);
    gltfMesh.weights = {0.0f, 0.5f};
    gltfMesh.targetNames = {"bulge"}; // The second one stays unnamed
    source.meshes.push_back(gltfMesh);
    source.nodes.resize(1);
    source.nodes[0].meshIndex = 0;
    GltfAnimation anim;
    anim.name = "Swell";
    GltfAnimationChannel channel;
    channel.node = 0;
    channel.path = GltfAnimationPath::Weights;
    channel.times = {0.0f, 1.0f};
    channel.values = {{0, 0, 0, 0}, {0, 0, 0, 0}, {1, 0, 0, 0}, {0, 0, 0, 0}}; // (0, 0) → (1, 0)
    anim.channels.push_back(channel);
    source.animations.push_back(anim);
    GltfScene scene;
    scene.rootNodes = {0};
    source.scenes.push_back(scene);
    source.defaultScene = 0;

    GpuModel model = uploadModel(device, source);
    REQUIRE(model.meshes[0].primitives[0].morph.valid());
    REQUIRE(model.morphClips.size() == 1);
    Registry registry;
    const ModelInstance instance = instantiateModel(registry, model);
    const Entity e = instance.entities[0];
    REQUIRE(registry.has<MorphWeights>(e));
    const MorphWeights& morph = registry.get<MorphWeights>(e);
    CHECK(morph.names == std::vector<std::string>{"bulge", "target1"});
    CHECK(morph.weights == std::vector<float>{0.0f, 0.5f});

    // From code
    CHECK(setMorphWeight(registry, e, "target1", 0.0f));
    CHECK(setMorphWeight(registry, e, "bulge", 0.7f));
    TransformSystem::update(registry);
    RenderQueue queue;
    enqueueModelEntities(registry, queue);
    REQUIRE(queue.size() == 1);
    CHECK(queue.items()[0].morph.count == 1);
    const mge_test::Image fromCode = render(device, renderer, [&] { renderer.submit(queue); });
    const GpuMesh reference = device.uploadMesh(cpuMorphed(base, targets, {0.7f, 0.0f}));
    const mge_test::Image cpuImage =
        render(device, renderer, [&] { renderer.draw(reference, glm::mat4(1.0f)); });
    CHECK(differingPixels(fromCode, cpuImage, 6) < int(kSize * kSize / 100));

    // From the clip: halfway = bulge 0.5
    registry.add<AnimationPlayer>(e, AnimationPlayer{0, 0.0f, 1.0f, false});
    updateSkinnedModels(registry, 0.5f);
    CHECK(registry.get<MorphWeights>(e).weights[0] == doctest::Approx(0.5f));
    CHECK(registry.get<MorphWeights>(e).weights[1] == doctest::Approx(0.0f));
    updateSkinnedModels(registry, 1.0f);
    CHECK(registry.get<MorphWeights>(e).weights[0] == doctest::Approx(1.0f));
}

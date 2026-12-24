// GPU skinning (#201): mesh_skinned.vert + JointPalette must match CPU skinning (Skeleton.h) on screen.
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/core/anim/AnimationClip.h>
#include <mge/core/anim/Animator.h>
#include <mge/core/anim/Skeleton.h>
#include <mge/graphics/GpuModel.h>
#include <mge/graphics/InstanceBuffer.h>
#include <mge/graphics/JointPalette.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/graphics/ShadowMap.h>
#include <mge/procgen/Primitives.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cmath>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    // Tube along +Y from 0 to 2 (radius 0.3), skinned to "root" below y = 0.8 and "tip" above y = 1.2,
    // blending smoothly in between
    struct SkinnedTube {
        MeshData mesh;
        std::vector<glm::u16vec4> joints;
        std::vector<glm::vec4> weights;
    };

    SkinnedTube makeTube() {
        SkinnedTube tube;
        constexpr int kRings = 24;
        constexpr int kSides = 16;
        for (int r = 0; r <= kRings; ++r) {
            const float y = 2.0f * float(r) / float(kRings);
            const float t = glm::clamp((y - 0.8f) / 0.4f, 0.0f, 1.0f);
            const float tip = t * t * (3.0f - 2.0f * t);
            for (int s = 0; s <= kSides; ++s) {
                const float a = 6.2831853f * float(s) / float(kSides);
                const glm::vec3 n(std::cos(a), 0.0f, -std::sin(a));
                const glm::vec4 color =
                    r < kRings / 2 ? glm::vec4(0.9f, 0.5f, 0.2f, 1) : glm::vec4(0.2f, 0.6f, 0.9f, 1);
                tube.mesh.addVertex(glm::vec3(0.0f, y, 0.0f) + 0.3f * n, n, color,
                                    {float(s) / kSides, y / 2.0f});
                tube.joints.push_back({0, 1, 0, 0});
                tube.weights.push_back({1.0f - tip, tip, 0.0f, 0.0f});
            }
        }
        for (int r = 0; r < kRings; ++r)
            for (int s = 0; s < kSides; ++s) {
                const auto i0 = std::uint32_t(r * (kSides + 1) + s);
                const auto i1 = i0 + 1;
                const auto i2 = i0 + kSides + 1;
                const auto i3 = i2 + 1;
                tube.mesh.addTriangle(i0, i1, i3);
                tube.mesh.addTriangle(i0, i3, i2);
            }
        return tube;
    }

    Skeleton tubeSkeleton() {
        std::vector<Joint> joints(2);
        joints[0].name = "root";
        joints[1].name = "tip";
        joints[1].parent = 0;
        joints[1].rest.position = {0.0f, 1.0f, 0.0f};
        joints[1].inverseBind = glm::inverse(joints[1].rest.localMatrix());
        return Skeleton(std::move(joints));
    }

    // CPU reference: the same mesh with positions and normals skinned on the CPU
    MeshData cpuSkinned(const SkinnedTube& tube, const std::vector<glm::mat4>& skin) {
        MeshData out = tube.mesh;
        for (std::size_t i = 0; i < out.positions.size(); ++i) {
            out.positions[i] = skinPosition(skin, tube.mesh.positions[i], tube.joints[i], tube.weights[i]);
            glm::mat3 blended(0.0f);
            for (int k = 0; k < 4; ++k) blended += tube.weights[i][k] * glm::mat3(skin[tube.joints[i][k]]);
            out.normals[i] = glm::normalize(blended * tube.mesh.normals[i]);
        }
        return out;
    }

    constexpr std::uint32_t kSize = 96;

    template <typename DrawFn>
    mge_test::Image render(GpuDevice& device, MeshRenderer& renderer, DrawFn&& draw) {
        GpuTexture target = device.createRenderTarget(kSize, kSize);
        CommandBuffer cmd = device.acquireCommandBuffer();
        if (renderer.begin(cmd, target.get(), kSize, kSize, {0.1f, 0.1f, 0.12f, 1.0f})) {
            const glm::mat4 proj = glm::perspectiveRH_ZO(glm::radians(45.0f), 1.0f, 0.1f, 20.0f);
            const glm::vec3 eye(0.0f, 1.2f, 5.0f);
            renderer.setCamera(proj * glm::lookAt(eye, glm::vec3(0.0f, 1.2f, 0.0f), glm::vec3(0, 1, 0)), eye);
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
} // namespace

TEST_CASE("Render: GPU skinning matches CPU skinning, at rest and bent (#201)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    REQUIRE(renderer.valid());
    JointPalette palette(device);
    REQUIRE(palette.valid());

    const SkinnedTube tube = makeTube();
    const GpuSkinnedMesh gpuMesh = device.uploadSkinnedMesh(tube.mesh, tube.joints, tube.weights);
    REQUIRE_FALSE(gpuMesh.empty());
    const Skeleton skeleton = tubeSkeleton();

    // Clip: the tip bends 70° around Z over one second
    AnimationClip clip;
    AnimationChannel bend;
    bend.joint = 1;
    bend.path = AnimationPath::Rotation;
    const glm::quat bent = glm::angleAxis(glm::radians(70.0f), glm::vec3(0, 0, 1));
    bend.times = {0.0f, 1.0f};
    bend.values = {{0, 0, 0, 1}, {bent.x, bent.y, bent.z, bent.w}};
    clip.channels.push_back(bend);
    clip.computeDuration();

    const glm::mat4 model = glm::translate(glm::mat4(1.0f), glm::vec3(-0.3f, 0.0f, 0.0f));
    for (const float t : {0.0f, 0.5f, 1.0f}) {
        CAPTURE(t);
        std::vector<glm::mat4> skin;
        computeSkinMatrices(skeleton, samplePose(skeleton, clip, t, false), skin);

        // A decoy instance first, so the tube's joints do not start at palette index 0
        palette.clear();
        palette.add(std::vector<glm::mat4>(3, glm::scale(glm::mat4(1.0f), glm::vec3(0.0f))));
        const std::uint32_t first = palette.add(skin);
        REQUIRE(palette.upload());
        const mge_test::Image gpuImage = render(device, renderer, [&] {
            renderer.drawSkinned(gpuMesh, palette, first, std::uint32_t(skin.size()), model);
        });
        CHECK(renderer.drawCalls() == 1);

        const GpuMesh reference = device.uploadMesh(cpuSkinned(tube, skin));
        const mge_test::Image cpuImage = render(device, renderer, [&] { renderer.draw(reference, model); });
        // Same triangles through two vertex shaders: only edge pixels may differ by rounding
        CHECK(differingPixels(gpuImage, cpuImage, 6) < int(kSize * kSize / 100));

        if (t == 1.0f) {
            const mge_test::GoldenResult result = mge_test::compareWithGolden("skinned_tube_bent", gpuImage);
            CHECK_MESSAGE(result.passed, result.message);
        }
    }
}

TEST_CASE("JointPalette: grows past its first buffer; drawSkinned rejects joints outside the palette") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    JointPalette palette(device);
    REQUIRE(palette.valid());
    const std::uint32_t initial = palette.capacity();
    CHECK(palette.add(std::vector<glm::mat4>(initial, glm::mat4(1.0f))) == 0);
    CHECK(palette.add(std::vector<glm::mat4>(5, glm::mat4(1.0f))) == initial);
    REQUIRE(palette.upload());
    CHECK(palette.capacity() >= initial + 5);
    CHECK(palette.jointCount() == initial + 5);

    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    const SkinnedTube tube = makeTube();
    const GpuSkinnedMesh mesh = device.uploadSkinnedMesh(tube.mesh, tube.joints, tube.weights);
    render(device, renderer, [&] {
        renderer.drawSkinned(mesh, palette, palette.capacity() - 1, 2, glm::mat4(1.0f)); // Logged, skipped
    });
    CHECK(renderer.drawCalls() == 0);
    // Mismatched skin arrays are rejected
    CHECK(device.uploadSkinnedMesh(tube.mesh, {}, tube.weights).empty());
}

namespace {
    // The tube as a glTF model built in code: "Character" (armature, offset +0.6 x) → joints "root" → "tip",
    // plus a "Body" mesh node using skin 0, and one animation "Bend" (tip 0° → 70° over 1 s)
    GltfModel tubeModel(const SkinnedTube& tube) {
        GltfModel model;
        const glm::vec3 armature(0.6f, 0.0f, 0.0f);
        GltfPrimitive prim;
        prim.mesh = tube.mesh;
        for (glm::vec3& p : prim.mesh.positions) p += armature; // Authored in model space, around the bones
        prim.joints = tube.joints;
        prim.weights = tube.weights;
        GltfMesh mesh;
        mesh.primitives.push_back(std::move(prim));
        model.meshes.push_back(std::move(mesh));

        model.nodes.resize(4);
        model.nodes[0].name = "Character";
        model.nodes[0].transform.position = armature;
        model.nodes[0].children = {1, 3};
        model.nodes[1].name = "root";
        model.nodes[1].children = {2};
        model.nodes[2].name = "tip";
        model.nodes[2].transform.position = {0.0f, 1.0f, 0.0f};
        model.nodes[3].name = "Body";
        model.nodes[3].meshIndex = 0;
        model.nodes[3].skinIndex = 0;
        model.nodes[3].transform.position = {3.0f, 0.0f, 0.0f}; // Ignored for skinned meshes (glTF rule)

        GltfSkin skin;
        skin.joints = {1, 2};
        skin.inverseBindMatrices = {
            glm::inverse(glm::translate(glm::mat4(1.0f), armature)),
            glm::inverse(glm::translate(glm::mat4(1.0f), armature + glm::vec3(0, 1, 0)))};
        model.skins.push_back(skin);

        const glm::quat bent = glm::angleAxis(glm::radians(70.0f), glm::vec3(0, 0, 1));
        GltfAnimation anim;
        anim.name = "Bend";
        GltfAnimationChannel channel;
        channel.node = 2;
        channel.path = GltfAnimationPath::Rotation;
        channel.times = {0.0f, 1.0f};
        channel.values = {{0, 0, 0, 1}, {bent.x, bent.y, bent.z, bent.w}};
        anim.channels.push_back(channel);
        model.animations.push_back(anim);

        GltfScene scene;
        scene.rootNodes = {0};
        model.scenes.push_back(scene);
        model.defaultScene = 0;
        return model;
    }

    bool sameMatrices(const std::vector<glm::mat4>& a, const std::vector<glm::mat4>& b) {
        if (a.size() != b.size()) return false;
        for (std::size_t i = 0; i < a.size(); ++i)
            for (int c = 0; c < 4; ++c)
                if (glm::length(a[i][c] - b[i][c]) > 1e-5f) return false;
        return true;
    }
} // namespace

TEST_CASE("Render: skinned glTF model through ECS (AnimationPlayer / Animator) matches CPU skinning (#201)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    JointPalette palette(device);
    REQUIRE(renderer.valid());

    const SkinnedTube tube = makeTube();
    const GltfModel source = tubeModel(tube);
    GpuModel model = uploadModel(device, source);
    REQUIRE(model.skins.size() == 1);
    CHECK(model.skins[0].skeleton.jointCount() == 2);
    CHECK(model.skins[0].findClip("Bend") == 0);
    REQUIRE(model.meshes[0].primitives[0].skinned());
    CHECK(model.meshes[0].primitives[0].mesh.skinBuffer() != nullptr); // Packed (#448)

    Registry registry;
    const ModelInstance instance = instantiateModel(registry, model);
    const Entity body = instance.entities[3];
    REQUIRE(registry.has<SkinnedModelComponent>(body));
    CHECK_FALSE(registry.has<ModelMeshComponent>(body));
    const glm::vec3 placementOffset(-1.0f, 0.0f, 0.0f);
    registry.get<Transform>(instance.entities[0]).position += placementOffset; // Move the whole character

    // AnimationPlayer: end of the clip
    registry.add<AnimationPlayer>(body, AnimationPlayer{0, 0.0f, 1.0f, false});
    updateSkinnedModels(registry, 1.0f);
    const Skeleton& skeleton = model.skins[0].skeleton;
    std::vector<glm::mat4> expected;
    computeSkinMatrices(skeleton, samplePose(skeleton, model.skins[0].clips[0], 1.0f, false), expected);
    CHECK(sameMatrices(registry.get<SkinnedModelComponent>(body).skin, expected));

    TransformSystem::update(registry);
    REQUIRE(prepareSkinnedModels(registry, palette));
    const mge_test::Image ecsImage =
        render(device, renderer, [&] { drawSkinnedModels(registry, renderer, palette); });
    CHECK(renderer.drawCalls() == 1);

    // Reference: the model-space mesh skinned on the CPU, drawn at the placement (the Body node's own
    // transform is ignored, the armature offset is in the joints)
    MeshData reference = source.meshes[0].primitives[0].mesh;
    for (std::size_t i = 0; i < reference.positions.size(); ++i)
        reference.positions[i] =
            skinPosition(expected, reference.positions[i], tube.joints[i], tube.weights[i]);
    for (std::size_t i = 0; i < reference.normals.size(); ++i) {
        glm::mat3 blended(0.0f);
        for (int k = 0; k < 4; ++k) blended += tube.weights[i][k] * glm::mat3(expected[tube.joints[i][k]]);
        reference.normals[i] = glm::normalize(blended * reference.normals[i]);
    }
    const GpuMesh referenceMesh = device.uploadMesh(reference);
    const glm::mat4 placement = glm::translate(glm::mat4(1.0f), placementOffset);
    const mge_test::Image cpuImage =
        render(device, renderer, [&] { renderer.draw(referenceMesh, placement); });
    CHECK(differingPixels(ecsImage, cpuImage, 6) < int(kSize * kSize / 100));

    // Animator: crossfade from "rest" (no clip) to "bend" (clip 0) over 1 s; halfway, the pose is the 50 %
    // blend
    auto controller = std::make_shared<AnimatorController>();
    controller->addParameter("bend", AnimatorParameterType::Trigger);
    AnimatorLayer& layer = controller->layers[std::size_t(controller->addLayer("base"))];
    AnimatorState rest;
    rest.name = "rest";
    const int restState = layer.addState(rest);
    AnimatorState bendState;
    bendState.name = "bend";
    bendState.clip = 0;
    bendState.loop = false;
    const int bendIndex = layer.addState(bendState);
    layer.addTransition(restState, bendIndex, 1.0f).conditions = {
        {"bend", AnimatorConditionOp::IsTrue, 0.0f}};
    registry.remove<AnimationPlayer>(body);
    registry.add<Animator>(body, Animator(controller));
    Animator& animator = registry.get<Animator>(body);
    animator.setTrigger("bend");
    animator.update(0.0f);
    animator.update(0.5f);
    REQUIRE(animator.layer().inTransition());
    updateSkinnedModels(registry, 0.5f);
    Pose blended;
    blendPoses(skeleton.restPose(), samplePose(skeleton, model.skins[0].clips[0], 0.5f, false), 0.5f,
               blended);
    computeSkinMatrices(skeleton, blended, expected);
    CHECK(sameMatrices(registry.get<SkinnedModelComponent>(body).skin, expected));

    model.clear(); // Before the device (as in onShutdown)
}

TEST_CASE("Render: a skinned glTF model casts a sun shadow (#211)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    JointPalette palette(device);
    ShadowSettings settings;
    settings.enabled = true;
    settings.resolution = 1024;
    settings.cascadeCount = 2;
    settings.maxDistance = 20.0f;
    ShadowMap shadows(device, settings);
    REQUIRE(shadows.valid());

    GpuModel model = uploadModel(device, tubeModel(makeTube()));
    Registry registry;
    const ModelInstance instance = instantiateModel(registry, model);
    registry.add<AnimationPlayer>(instance.entities[3], AnimationPlayer{0, 0.0f, 1.0f, false});
    updateSkinnedModels(registry, 0.0f);
    TransformSystem::update(registry);
    REQUIRE(prepareSkinnedModels(registry, palette));
    const GpuMesh ground = device.uploadMesh(primitives::plane(8.0f, 8.0f, 1, 1, {0.8f, 0.8f, 0.8f, 1.0f}));

    Lighting lighting = Lighting::unlit();
    lighting.sunDirection = glm::normalize(glm::vec3(-0.5f, -1.0f, -0.35f));
    lighting.sunColor = glm::vec3(0.8f);
    lighting.skyAmbient = lighting.groundAmbient = glm::vec3(0.2f);
    const glm::vec3 eye(3.5f, 4.0f, -4.0f); // Beside the shadow, which falls towards -x -z
    const glm::mat4 view = glm::lookAt(eye, glm::vec3(-0.5f, 0.5f, -0.3f), glm::vec3(0, 1, 0));
    const glm::mat4 viewProj = glm::perspectiveRH_ZO(glm::radians(45.0f), 1.0f, 0.1f, 20.0f) * view;
    auto renderScene = [&](ShadowMap* map) {
        GpuTexture target = device.createRenderTarget(kSize, kSize);
        CommandBuffer cmd = device.acquireCommandBuffer();
        if (map) {
            const ShadowCascades cascades =
                computeShadowCascades(view, glm::radians(45.0f), 1.0f, 0.1f, lighting.sunDirection, settings);
            map->render(cmd, cascades, [&](ShadowPass& pass) {
                pass.draw(ground, glm::mat4(1.0f));
                drawSkinnedModels(registry, pass, palette);
            });
        }
        renderer.setShadows(map);
        if (renderer.begin(cmd, target.get(), kSize, kSize, {0.1f, 0.1f, 0.12f, 1.0f})) {
            renderer.setCamera(viewProj, eye);
            renderer.setLighting(lighting);
            renderer.draw(ground, glm::mat4(1.0f));
            drawSkinnedModels(registry, renderer, palette);
            renderer.end();
        }
        cmd.submitAndWait();
        return mge_test::Image{kSize, kSize, device.downloadTexture(target, kSize, kSize)};
    };
    auto brightness = [&](const mge_test::Image& image, const glm::vec3& world) {
        const glm::vec4 clip = viewProj * glm::vec4(world, 1.0f);
        const int x = int((clip.x / clip.w * 0.5f + 0.5f) * kSize);
        const int y = int((0.5f - clip.y / clip.w * 0.5f) * kSize);
        const std::uint8_t* px = &image.rgba[(std::size_t(y) * kSize + std::size_t(x)) * 4];
        return (int(px[0]) + int(px[1]) + int(px[2])) / 3;
    };
    const mge_test::Image lit = renderScene(nullptr);
    const mge_test::Image shadowed = renderScene(&shadows);
    CHECK(shadows.lastDrawCalls() == 4); // Ground + tube, 2 cascades
    // The tube's shadow on the ground, halfway along (the tube, at x = 0.6, projects its height 1 here)
    const glm::vec3 inShadow =
        glm::vec3(0.6f, 1.0f, 0.0f) + lighting.sunDirection * (1.0f / -lighting.sunDirection.y);
    CHECK(brightness(shadowed, inShadow) < brightness(lit, inShadow) - 30);
    const glm::vec3 inSun(2.0f, 0.0f, 1.0f);
    CHECK(std::abs(brightness(shadowed, inSun) - brightness(lit, inSun)) < 4);
    renderer.setShadows(nullptr);
}

TEST_CASE("Render: skinned instancing draws each instance with its own pose, like single draws (#214)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    JointPalette palette(device);
    InstanceBuffer instances(device);
    REQUIRE(renderer.valid());

    const SkinnedTube tube = makeTube();
    const GpuSkinnedMesh gpuMesh = device.uploadSkinnedMesh(tube.mesh, tube.joints, tube.weights);
    const Skeleton skeleton = tubeSkeleton();
    // Three tubes side by side, bent by different angles
    std::vector<std::vector<glm::mat4>> poses;
    std::vector<glm::mat4> models;
    for (int i = 0; i < 3; ++i) {
        Pose pose = skeleton.restPose();
        pose.local[1].rotation = glm::angleAxis(glm::radians(-40.0f + 40.0f * float(i)), glm::vec3(0, 0, 1));
        std::vector<glm::mat4> skin;
        computeSkinMatrices(skeleton, pose, skin);
        poses.push_back(skin);
        models.push_back(glm::translate(glm::mat4(1.0f), glm::vec3(-1.4f + 1.4f * float(i), 0.0f, 0.0f)));
    }
    const auto jointCount = std::uint32_t(poses[0].size());

    palette.clear();
    palette.add(std::vector<glm::mat4>(2, glm::mat4(1.0f))); // Decoy: instance 0's joints don't start at 0
    std::uint32_t first = 0;
    for (std::size_t i = 0; i < poses.size(); ++i) {
        const std::uint32_t at = palette.add(poses[i]);
        if (i == 0) first = at;
    }
    REQUIRE(palette.upload());
    instances.clear();
    instances.add(MeshInstance{glm::mat4(1.0f), glm::vec4(1.0f), glm::vec4(0.0f)}); // Decoy instance
    for (const glm::mat4& m : models) instances.add(MeshInstance{m, glm::vec4(1.0f), glm::vec4(0.0f)});
    REQUIRE(instances.upload());

    const mge_test::Image instanced = render(device, renderer, [&] {
        renderer.drawSkinnedInstanced(gpuMesh, palette, first, jointCount, instances, 1, 3);
    });
    CHECK(renderer.drawCalls() == 1);
    CHECK(renderer.stats().instances == 3);
    const mge_test::Image single = render(device, renderer, [&] {
        for (std::size_t i = 0; i < poses.size(); ++i)
            renderer.drawSkinned(gpuMesh, palette, first + std::uint32_t(i) * jointCount, jointCount,
                                 models[i]);
    });
    CHECK(renderer.drawCalls() == 3);
    CHECK(differingPixels(instanced, single, 2) == 0);

    // The crowd casts shadows in one draw per cascade
    ShadowSettings settings;
    settings.enabled = true;
    settings.resolution = 256;
    settings.cascadeCount = 2;
    ShadowMap shadows(device, settings);
    REQUIRE(shadows.valid());
    {
        CommandBuffer cmd = device.acquireCommandBuffer();
        const glm::mat4 view = glm::lookAt(glm::vec3(0, 1.2f, 5), glm::vec3(0, 1.2f, 0), glm::vec3(0, 1, 0));
        const ShadowCascades cascades = computeShadowCascades(
            view, glm::radians(45.0f), 1.0f, 0.1f, glm::normalize(glm::vec3(-0.5f, -1, -0.3f)), settings);
        shadows.render(cmd, cascades, [&](ShadowPass& pass) {
            pass.drawSkinnedInstanced(gpuMesh.mesh, gpuMesh.skin, palette, first, jointCount, instances, 1,
                                      3);
        });
        cmd.submitAndWait();
        CHECK(shadows.lastDrawCalls() == 2);
    }

    // Joints past the palette: logged and skipped
    (void)render(device, renderer, [&] {
        renderer.drawSkinnedInstanced(gpuMesh, palette, palette.capacity() - jointCount, jointCount,
                                      instances, 1, 3);
    });
    CHECK(renderer.drawCalls() == 0);
}

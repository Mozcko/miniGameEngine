// GPU skinning (#201): mesh_skinned.vert + JointPalette must match CPU skinning (Skeleton.h) on screen.
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/core/anim/AnimationClip.h>
#include <mge/core/anim/Skeleton.h>
#include <mge/graphics/JointPalette.h>
#include <mge/graphics/MeshRenderer.h>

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

// Clustered lighting (#520): any number of local lights, each pixel with those of its part of the view
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/core/Profiler.h>
#include <mge/core/Random.h>
#include <mge/core/View.h>
#include <mge/gpu/GpuTimer.h>
#include <mge/graphics/InstanceBuffer.h>
#include <mge/graphics/JointPalette.h>
#include <mge/graphics/LightClusters.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/graphics/MorphTargets.h>
#include <mge/procgen/Primitives.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <vector>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    constexpr std::uint32_t kWidth = 320;
    constexpr std::uint32_t kHeight = 180;
    constexpr float kFloor = 80.0f;
    constexpr float kAlbedo = 0.8f;
    const glm::vec3 kEye(0.0f, 9.0f, 44.0f);

    glm::mat4 camera(float aspect = float(kWidth) / float(kHeight)) {
        return glm::perspectiveRH_ZO(glm::radians(50.0f), aspect, 0.1f, 300.0f) *
               glm::lookAt(kEye, glm::vec3(0.0f, 0.0f, 12.0f), glm::vec3(0, 1, 0));
    }

    // Lamps of many colours close to the floor
    std::vector<LocalLight> lamps(int count) {
        Pcg32 rng(520);
        std::vector<LocalLight> lights;
        for (int i = 0; i < count; i++) {
            const float x = (rng.nextFloat01() - 0.5f) * kFloor;
            const float z = (rng.nextFloat01() - 0.5f) * kFloor;
            const glm::vec3 position(x, 0.3f + rng.nextFloat01(), z);
            const float hue = rng.nextFloat01() * 6.28f;
            const glm::vec3 color = 0.5f + 0.5f * glm::cos(glm::vec3(hue, hue + 2.1f, hue + 4.2f));
            const float range = 1.5f + rng.nextFloat01() * 3.0f;
            if (i % 10 == 0)
                lights.push_back(LocalLight::spot(position + glm::vec3(0, 2, 0), {0.3f, -1.0f, 0.2f}, color,
                                                  1.0f, range + 3.0f, 15.0f, 35.0f));
            else
                lights.push_back(LocalLight::point(position, color, 0.7f, range));
        }
        return lights;
    }

    Lighting night() {
        Lighting lighting = Lighting::unlit();
        lighting.sunColor = glm::vec3(0.0f);
        lighting.skyAmbient = lighting.groundAmbient = glm::vec3(0.02f);
        return lighting;
    }

    // What lighting.glsl adds up, over every light there is
    glm::vec3 lambert(const std::vector<LocalLight>& lights, const glm::vec3& p) {
        glm::vec3 sum(0.02f);
        for (const LocalLight& light : lights) {
            const glm::vec3 to = light.position - p;
            const float distance = glm::length(to);
            const glm::vec3 l = to / distance;
            float cone = 1.0f;
            if (light.isSpot())
                cone = glm::smoothstep(light.cosOuter, light.cosInner, glm::dot(-l, light.direction));
            sum += light.color * (localLightAttenuation(distance, light.range) * cone * std::max(l.y, 0.0f));
        }
        return glm::min(sum * kAlbedo, glm::vec3(1.0f));
    }

    mge_test::Image render(GpuDevice& device, MeshRenderer& renderer, const std::vector<LocalLight>& lights,
                           const std::function<void()>& draw) {
        GpuTexture target = device.createRenderTarget(kWidth, kHeight);
        CommandBuffer cmd = device.acquireCommandBuffer();
        REQUIRE(renderer.begin(cmd, target.get(), kWidth, kHeight, {0.0f, 0.0f, 0.0f, 1.0f}));
        renderer.setCamera(camera(), kEye);
        renderer.setLighting(night());
        renderer.setLocalLights(lights);
        draw();
        renderer.end();
        cmd.submitAndWait();
        return {kWidth, kHeight, device.downloadTexture(target, kWidth, kHeight)};
    }

    int differing(const mge_test::Image& a, const mge_test::Image& b, int tolerance) {
        int count = 0;
        for (std::size_t i = 0; i < a.rgba.size(); i += 4) {
            int worst = 0;
            for (std::size_t c = 0; c < 3; c++)
                worst = std::max(worst, std::abs(int(a.rgba[i + c]) - int(b.rgba[i + c])));
            count += worst > tolerance ? 1 : 0;
        }
        return count;
    }

    std::vector<std::vector<std::uint32_t>> clusterLists(GpuDevice& device, const LightClusters& clusters) {
        const std::vector<std::uint8_t> bytes =
            device.downloadBuffer(clusters.clusters(), std::size_t(kLightClusterCount) * 256);
        std::vector<std::vector<std::uint32_t>> lists(kLightClusterCount);
        for (std::size_t c = 0; c < lists.size() && !bytes.empty(); c++) {
            std::uint32_t words[64];
            std::memcpy(words, bytes.data() + c * 256, 256);
            REQUIRE(words[0] <= kMaxLightsPerCluster);
            for (std::uint32_t i = 0; i < words[0]; i++)
                lists[c].push_back((words[1 + i / 2] >> (i % 2 * 16)) & 0xffffu);
        }
        return lists;
    }

    glm::uvec3 cellOf(std::size_t index) {
        const auto i = static_cast<std::uint32_t>(index);
        return {i % kLightGridSize.x, i / kLightGridSize.x % kLightGridSize.y,
                i / (kLightGridSize.x * kLightGridSize.y)};
    }
} // namespace

TEST_CASE("Render: the compute shader lists the lights that LightGrid does (#520)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    LightClusters clusters(device);
    REQUIRE(clusters.valid());
    const std::vector<LocalLight> lights = lamps(1000);
    const glm::mat4 orthographic = glm::orthoRH_ZO(-30.0f, 30.0f, -20.0f, 20.0f, -20.0f, 90.0f) *
                                   glm::lookAt(kEye, glm::vec3(0.0f), glm::vec3(0, 1, 0));
    for (const glm::mat4& viewProjection : {camera(), orthographic}) {
        CommandBuffer cmd = device.acquireCommandBuffer();
        clusters.build(cmd, lights, viewProjection, nullptr);
        cmd.submitAndWait();
        const LightGrid& grid = clusters.grid();
        std::vector<LocalLight> visible;
        for (LocalLight light : lights) {
            if (!grid.visible(light)) continue;
            light.position = grid.toView(light.position);
            light.direction = grid.directionToView(light.direction);
            visible.push_back(light);
        }
        CHECK(visible.size() > 300);
        CHECK(visible.size() < 1000);
        REQUIRE(clusters.lightCount() == visible.size());

        int missing = 0;
        int extra = 0; // By rounding: the shader's cells are a bit larger
        std::size_t listed = 0;
        const auto lists = clusterLists(device, clusters);
        for (std::size_t c = 0; c < lists.size(); c++) {
            REQUIRE(std::is_sorted(lists[c].begin(), lists[c].end()));
            listed += lists[c].size();
            const Aabb box = grid.clusterBounds(cellOf(c));
            for (std::uint32_t i = 0; i < visible.size(); i++) {
                const bool cpu = lightReaches(visible[i], box);
                const bool onList = std::binary_search(lists[c].begin(), lists[c].end(), i);
                missing += cpu && !onList ? 1 : 0;
                extra += onList && !cpu ? 1 : 0;
            }
        }
        CAPTURE(listed);
        CHECK(listed > 2000);
        CHECK(missing <= int(listed / 1000));
        CHECK(extra <= int(listed / 200));
    }
}

TEST_CASE("Render: a cluster has room for 126 lights, and the first ones win (#520)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    LightClusters clusters(device);
    for (const std::uint32_t count : {1u, 125u, 126u, 127u, 300u}) {
        CAPTURE(count);
        const std::vector<LocalLight> lights(count,
                                             LocalLight::point({0, 0, 0}, glm::vec3(1.0f), 1.0f, 200.0f));
        CommandBuffer cmd = device.acquireCommandBuffer();
        clusters.build(cmd, lights, camera(), nullptr);
        cmd.submitAndWait();
        int full = 0;
        for (const std::vector<std::uint32_t>& list : clusterLists(device, clusters)) {
            if (list.empty()) continue; // The far corners
            full++;
            REQUIRE(list.size() == std::min(count, kMaxLightsPerCluster));
            for (std::uint32_t i = 0; i < list.size(); i++) REQUIRE(list[i] == i);
        }
        CHECK(full > int(kLightClusterCount / 2));
    }
}

TEST_CASE("Render: 1000 lights over a floor, in every way to draw it (#520)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    InstanceBuffer instances(device);
    JointPalette palette(device);
    REQUIRE(renderer.valid());
    const std::vector<LocalLight> lights = lamps(1000);

    const MeshData plane = primitives::plane(kFloor, kFloor, 1, 1,
                                             {kAlbedo, kAlbedo, kAlbedo, 1.0f}); // One mesh for all of them
    const GpuMesh floor = device.uploadMesh(plane);
    const mge_test::Image image =
        render(device, renderer, lights, [&] { renderer.draw(floor, glm::mat4(1.0f)); });
    CHECK(renderer.stats().localLights > 300);
    CHECK(renderer.stats().localLightUploads == 1);

    // Against the sum over all of them, pixel by pixel
    const glm::dmat4 inverse = glm::inverse(glm::dmat4(camera()));
    int compared = 0;
    int bright = 0;
    int wrong = 0;
    for (std::uint32_t y = 0; y < kHeight; y += 3) {
        for (std::uint32_t x = 0; x < kWidth; x += 3) {
            const glm::dvec2 ndc((x + 0.5) / kWidth * 2.0 - 1.0, 1.0 - (y + 0.5) / kHeight * 2.0);
            const glm::dvec4 a = inverse * glm::dvec4(ndc, 0.0, 1.0);
            const glm::dvec4 b = inverse * glm::dvec4(ndc, 1.0, 1.0);
            const glm::dvec3 from = glm::dvec3(a) / a.w;
            const glm::dvec3 to = glm::dvec3(b) / b.w;
            const double t = from.y / (from.y - to.y);
            const glm::vec3 p(from + (to - from) * t);
            if (t < 0.0 || t > 1.0 || std::max(std::abs(p.x), std::abs(p.z)) > kFloor * 0.5f - 0.2f) continue;
            const glm::vec3 expected = lambert(lights, p) * 255.0f;
            const std::uint8_t* pixel = &image.rgba[(std::size_t(y) * kWidth + x) * 4];
            compared++;
            bright += expected.r + expected.g + expected.b > 150.0f ? 1 : 0;
            for (int c = 0; c < 3; c++) {
                if (std::abs(expected[c] - float(pixel[c])) > 3.0f) {
                    wrong++;
                    break;
                }
            }
        }
    }
    CAPTURE(compared);
    CHECK(compared > 3000);
    CHECK(bright > 1000);
    CHECK(wrong == 0);
    const mge_test::GoldenResult golden = mge_test::compareWithGolden("local_lights_1000", image);
    CHECK_MESSAGE(golden.passed, golden.message);

    // The same floor instanced, skinned, morphed and in PBR
    instances.add({glm::mat4(1.0f), glm::vec4(1.0f), glm::vec4(0.0f)});
    REQUIRE(instances.upload());
    const mge_test::Image instanced =
        render(device, renderer, lights, [&] { renderer.drawInstanced(floor, instances, 0, 1); });
    CHECK(differing(image, instanced, 1) == 0);

    const std::vector<glm::u16vec4> joints(plane.positions.size(), glm::u16vec4(0));
    const std::vector<glm::vec4> weights(plane.positions.size(), glm::vec4(1, 0, 0, 0));
    const GpuBuffer skin = device.uploadSkinAttributes(joints, weights);
    const std::uint32_t first = palette.add({glm::mat4(1.0f)});
    REQUIRE(palette.upload());
    const mge_test::Image skinned = render(device, renderer, lights, [&] {
        renderer.drawSkinned(floor, skin, palette, first, 1, glm::mat4(1.0f));
    });
    CHECK(differing(image, skinned, 1) == 0);
    const mge_test::Image crowd = render(device, renderer, lights, [&] {
        renderer.drawSkinnedInstanced(floor, skin, palette, first, 1, instances, 0, 1);
    });
    CHECK(differing(image, crowd, 1) == 0);

    MorphTarget down; // Half of a target that moves the floor two metres up again
    down.positions.assign(plane.positions.size(), glm::vec3(0.0f, 2.0f, 0.0f));
    const GpuMorphTargets targets = uploadMorphTargets(device, {down}, plane.positions.size());
    REQUIRE(targets.valid());
    const glm::mat4 lower = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -1.0f, 0.0f));
    const mge_test::Image morphed = render(device, renderer, lights, [&] {
        renderer.drawMorphed(floor, MorphDraw::select(targets, {0.5f}), lower);
    });
    CHECK(differing(image, morphed, 1) < 30);

    const mge_test::Image pbr = render(device, renderer, lights, [&] {
        renderer.draw(floor, glm::mat4(1.0f), nullptr, MeshPass::Opaque, MeshMaterial::pbr(0.0f, 1.0f));
    });
    CHECK(differing(image, pbr, 60) < int(kWidth * kHeight / 50));
    CHECK(differing(image, pbr, 1) > 1000);

    // No light in view: nothing is sent, and the last lists are not read
    const mge_test::Image dark =
        render(device, renderer, {LocalLight::point({0, 0, 90}, glm::vec3(9.0f), 1.0f, 9.0f)},
               [&] { renderer.draw(floor, glm::mat4(1.0f)); });
    CHECK(renderer.stats().localLightUploads == 0);
    CHECK(*std::max_element(dark.rgba.begin(), dark.rgba.end() - 1) == 255); // Alpha
    int lit = 0;
    for (std::size_t i = 0; i < dark.rgba.size(); i += 4) lit += dark.rgba[i] > 5 ? 1 : 0;
    CHECK(lit == 0);
}

TEST_CASE("Render: two cameras in a pass, each with its own light clusters (#520)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    const GpuMesh floor =
        device.uploadMesh(primitives::plane(kFloor, kFloor, 1, 1, {kAlbedo, kAlbedo, kAlbedo, 1.0f}));
    const std::vector<LocalLight> lights = lamps(1000);
    const glm::vec3 above(0.0f, 60.0f, 0.0f);
    const float aspect = float(kWidth / 2) / float(kHeight);
    const glm::mat4 cameras[2] = {camera(aspect),
                                  glm::perspectiveRH_ZO(1.0f, aspect, 0.1f, 300.0f) *
                                      glm::lookAt(above, glm::vec3(0.0f), glm::vec3(0, 0, -1))};
    const auto draw = [&](std::initializer_list<int> which) {
        GpuTexture target = device.createRenderTarget(kWidth, kHeight);
        CommandBuffer cmd = device.acquireCommandBuffer();
        REQUIRE(renderer.begin(cmd, target.get(), kWidth, kHeight, {0.0f, 0.0f, 0.0f, 1.0f}));
        renderer.setLighting(night());
        renderer.setLocalLights(lights);
        for (const int i : which) {
            renderer.setViewport({std::uint32_t(i) * kWidth / 2, 0, kWidth / 2, kHeight});
            renderer.setCamera(cameras[i]);
            renderer.draw(floor, glm::mat4(1.0f));
        }
        renderer.end();
        cmd.submitAndWait();
        return mge_test::Image{kWidth, kHeight, device.downloadTexture(target, kWidth, kHeight)};
    };
    const mge_test::Image both = draw({0, 1});
    CHECK(renderer.stats().localLightUploads == 2);
    mge_test::Image apart = draw({0});
    const mge_test::Image right = draw({1});
    for (std::size_t i = 0; i < apart.rgba.size(); i++) {
        if (i / 4 % kWidth >= kWidth / 2) apart.rgba[i] = right.rgba[i];
    }
    CHECK(differing(both, apart, 0) == 0);
    int lit = 0;
    for (std::size_t i = 0; i < both.rgba.size(); i += 4) lit += both.rgba[i] > 40 ? 1 : 0;
    CHECK(lit > int(kWidth * kHeight / 5));
}

TEST_CASE("Render: the time of the light clusters is a line of its own (#520)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    const GpuMesh floor = device.uploadMesh(primitives::plane(kFloor, kFloor, 1, 1, glm::vec4(1.0f)));
    const GpuTexture target = device.createRenderTarget(kWidth, kHeight);
    Profiler profiler;
    GpuTimer timer(device);
    profiler.beginFrame();
    CommandBuffer cmd = device.acquireCommandBuffer();
    timer.beginFrame(cmd);
    REQUIRE(renderer.begin(cmd, target.get(), kWidth, kHeight, glm::vec4(0.0f)));
    renderer.setCamera(camera(), kEye);
    renderer.setLocalLights(lamps(200));
    renderer.draw(floor, glm::mat4(1.0f));
    renderer.end();
    timer.endFrame(cmd, profiler);
    profiler.endFrame();
    const auto ms = [&](const std::string& name) {
        for (const Profiler::Entry& entry : profiler.entries())
            if (entry.name == name) return entry.calls == 1 ? entry.lastMs : -1.0f;
        return -1.0f;
    };
    CHECK(ms("gpu.light clusters") > 0.0f);
    CHECK(ms("gpu.scene") > ms("gpu.light clusters"));
    CHECK(ms("gpu.frame") >= ms("gpu.scene"));
}

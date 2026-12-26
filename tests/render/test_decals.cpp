// Decals (#524): pictures projected onto surfaces before they are lit
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/core/Random.h>
#include <mge/core/ecs/Registry.h>
#include <mge/graphics/DecalSet.h>
#include <mge/graphics/GpuScene.h>
#include <mge/graphics/InstanceBuffer.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/procgen/Primitives.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    constexpr std::uint32_t kSize = 200;

    // Looks along −Z at a square of 10 × 10 around the origin
    const glm::mat4 kFront = glm::orthoRH_ZO(-5.0f, 5.0f, -5.0f, 5.0f, 0.1f, 40.0f) *
                             glm::lookAt(glm::vec3(0, 0, 20), glm::vec3(0.0f), glm::vec3(0, 1, 0));

    struct Setup {
        glm::mat4 camera = kFront;
        glm::vec3 eye{0.0f, 0.0f, 20.0f};
        Lighting lighting = Lighting::unlit();
        std::vector<LocalLight> lights;
        GpuScene* scene = nullptr;
    };

    mge_test::Image render(GpuDevice& device, MeshRenderer& renderer, const DecalSet* decals,
                           const Setup& setup, const std::function<void()>& draw) {
        GpuTexture target = device.createRenderTarget(kSize, kSize);
        CommandBuffer cmd = device.acquireCommandBuffer();
        REQUIRE(renderer.begin(cmd, target.get(), kSize, kSize, {0.0f, 0.0f, 0.0f, 1.0f}));
        renderer.setCamera(setup.camera, setup.eye);
        renderer.setLighting(setup.lighting);
        renderer.setLocalLights(setup.lights);
        renderer.setGpuScene(setup.scene);
        renderer.setDecals(decals);
        draw();
        renderer.end();
        cmd.submitAndWait();
        return {kSize, kSize, device.downloadTexture(target, kSize, kSize)};
    }

    // At a point of the plane z = 0 seen by kFront
    glm::ivec3 at(const mge_test::Image& image, float x, float y) {
        const std::uint8_t* p = image.pixel(std::uint32_t((x + 5.0f) * float(kSize) / 10.0f),
                                            std::uint32_t((5.0f - y) * float(kSize) / 10.0f));
        return {p[0], p[1], p[2]};
    }

    bool close(const glm::ivec3& a, const glm::ivec3& b, int tolerance = 3) {
        const glm::ivec3 d = glm::abs(a - b);
        return std::max({d.x, d.y, d.z}) <= tolerance;
    }

    GpuMesh wall(GpuDevice& device, const glm::vec3& color = glm::vec3(1.0f)) {
        return device.uploadMesh(primitives::box(glm::vec3(8.0f, 8.0f, 1.0f), glm::vec4(color, 1.0f)));
    }
    const glm::mat4 kWall = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -1.0f)); // Front at z = 0

    Decal decal(const char* material, const glm::vec3& size) {
        Decal d;
        d.material = material;
        d.size = size;
        return d;
    }

    // Rows from the top
    Texture2D pixels(GpuDevice& device, std::uint32_t width, std::uint32_t height,
                     const std::vector<glm::u8vec4>& colors) {
        REQUIRE(colors.size() == std::size_t(width) * height);
        return Texture2D::fromPixels(device, width, height, &colors[0].r);
    }

    constexpr glm::u8vec4 kRed{255, 0, 0, 255}, kGreen{0, 255, 0, 255}, kBlue{0, 0, 255, 255},
        kClear{255, 255, 255, 0};
} // namespace

TEST_CASE("Render: a decal is the right way up, and covers only what is in its box (#524)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    DecalSet decals(device);
    REQUIRE(renderer.valid());
    REQUIRE(decals.valid());
    const Texture2D corners = pixels(device, 2, 2, {kRed, kGreen, kBlue, kClear});
    REQUIRE(decals.setMaterial("corners", {&corners}));
    CHECK(decals.hasMaterial("corners"));
    const GpuMesh mesh = wall(device);

    Registry registry;
    const Entity e = placeDecal(registry, decal("corners", {4, 4, 1}), {}, {0, 0, 1});
    const auto shoot = [&](const Setup& setup = {}, const MeshMaterial& material = {}) {
        decals.update(registry);
        return render(device, renderer, &decals, setup,
                      [&] { renderer.draw(mesh, kWall, nullptr, MeshPass::Opaque, material); });
    };
    mge_test::Image image = shoot();
    CHECK(renderer.stats().decals == 1);
    CHECK(close(at(image, -1.5f, 1.5f), {255, 0, 0}));
    CHECK(close(at(image, 1.5f, 1.5f), {0, 255, 0}));
    CHECK(close(at(image, -1.5f, -1.5f), {0, 0, 255}));
    CHECK(close(at(image, 1.5f, -1.5f), {255, 255, 255})); // Clear there
    CHECK(close(at(image, -2.1f, 1.5f), {255, 255, 255}));

    SUBCASE("its colour and opacity") {
        registry.get<Decal>(e).color = {0.5f, 1.0f, 1.0f, 0.5f};
        image = shoot();
        CHECK(close(at(image, -1.5f, 1.5f), {191, 128, 128}));
    }
    SUBCASE("behind the wall") {
        registry.get<Transform>(e).position.z = 0.6f;
        image = shoot();
        CHECK(close(at(image, -1.5f, 1.5f), {255, 255, 255}));
    }
    SUBCASE("seen from the back") {
        registry.get<Transform>(e) = decalTransform({}, {0, 0, -1});
        image = shoot();
        CHECK(close(at(image, -1.5f, 1.5f), {255, 255, 255}));
        registry.get<Decal>(e).maxAngle = 180.0f; // Then it goes through, mirrored
        image = shoot();
        CHECK(close(at(image, 1.5f, 1.5f), {255, 0, 0}));
    }
    SUBCASE("a material that doesn't receive them") {
        MeshMaterial plain;
        plain.receivesDecals = false;
        image = shoot({}, plain);
        CHECK(close(at(image, -1.5f, 1.5f), {255, 255, 255}));
        GpuScene scene(device);
        Setup setup;
        setup.scene = &scene;
        RenderQueue queue;
        queue.add({&mesh, glm::translate(kWall, glm::vec3(-4, 0, 0)), nullptr});
        queue.add({&mesh, glm::translate(kWall, glm::vec3(4, 0, 0)), nullptr, MeshPass::Opaque, {}, plain});
        image = render(device, renderer, &decals, setup, [&] { renderer.submit(queue); });
        CHECK(renderer.stats().gpuObjects == 2);
        CHECK(close(at(image, -1.5f, 1.5f), {255, 0, 0}));
        CHECK(close(at(image, 1.5f, 1.5f), {255, 255, 255}));
    }
    SUBCASE("on instances") {
        InstanceBuffer instances(device);
        instances.add({glm::translate(kWall, glm::vec3(-4, 0, 0))});
        instances.add({glm::translate(kWall, glm::vec3(4, 0, 0))});
        REQUIRE(instances.upload());
        image = render(device, renderer, &decals, {}, [&] { renderer.drawInstanced(mesh, instances, 0, 2); });
        CHECK(close(at(image, -1.5f, 1.5f), {255, 0, 0}));
        CHECK(close(at(image, 1.5f, 1.5f), {0, 255, 0}));
    }
    SUBCASE("changed materials, and more than fit at first") {
        const Texture2D green = pixels(device, 1, 1, {kGreen});
        for (int i = 0; i < 9; i++) REQUIRE(decals.setMaterial("m" + std::to_string(i), {&green}));
        image = shoot();
        CHECK(close(at(image, -1.5f, 1.5f), {255, 0, 0})); // Still there
        registry.get<Decal>(e).material = "m8";
        CHECK(close(at(shoot(), -1.5f, 1.5f), {0, 255, 0}));
        const Texture2D blue = pixels(device, 1, 1, {kBlue});
        REQUIRE(decals.setMaterial("m8", {&blue}));
        CHECK(close(at(shoot(), -1.5f, 1.5f), {0, 0, 255}));
        registry.get<Decal>(e).material = "nothing";
        CHECK(close(at(shoot(), -1.5f, 1.5f), {255, 255, 255}));
        CHECK(decals.count() == 0);
    }
}

TEST_CASE("Render: decals change the normal, roughness and light of a surface (#524)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    DecalSet decals(device);
    const GpuMesh mesh = wall(device, glm::vec3(0.5f));
    const Texture2D right = pixels(device, 1, 1, {glm::u8vec4(218, 128, 218, 255)}); // 45° to its right
    DecalMaterial bend;
    bend.normal = &right;
    bend.albedoStrength = 0.0f;
    REQUIRE(decals.setMaterial("bend", bend));
    DecalMaterial lamp;
    lamp.emissive = 1.0f;
    REQUIRE(decals.setMaterial("lamp", lamp));
    DecalMaterial wet;
    wet.albedoStrength = 0.0f;
    wet.roughness = 0.2f;
    REQUIRE(decals.setMaterial("wet", wet));

    Setup setup;
    setup.lighting.skyAmbient = setup.lighting.groundAmbient = glm::vec3(0.0f);
    setup.lighting.sunColor = glm::vec3(1.0f);
    Registry registry;
    const auto shoot = [&](const MeshMaterial& material = {}) {
        decals.update(registry);
        return render(device, renderer, &decals, setup,
                      [&] { renderer.draw(mesh, kWall, nullptr, MeshPass::Opaque, material); });
    };

    SUBCASE("normal") {
        setup.lighting.sunDirection = glm::normalize(glm::vec3(-1, 0, -1)); // From the right
        placeDecal(registry, decal("bend", {2, 2, 1}), {-2, 0, 0}, {0, 0, 1});
        placeDecal(registry, decal("bend", {2, 2, 1}), {2, 0, 0}, {0, 0, 1}, 180.0f);
        const mge_test::Image image = shoot();
        const int plain = at(image, 0, 0).r;
        CHECK(std::abs(plain - 90) <= 3); // 0.5 × cos 45°
        CHECK(std::abs(at(image, -2, 0).r - 128) <= 4);
        CHECK(at(image, 2, 0).r <= 3); // Turned around, it faces away
        // Local lights see it, too
        setup.lighting.sunColor = glm::vec3(0.0f);
        setup.lights = {LocalLight::point({0, 0, 2}, glm::vec3(1.0f), 1.0f, 8.0f)};
        const mge_test::Image lamplight = shoot();
        CHECK(at(lamplight, -2, 0).r > at(lamplight, -2, 2).r + 20);
    }
    SUBCASE("light of its own") {
        setup.lighting.sunColor = glm::vec3(0.0f);
        Decal sign = decal("lamp", {2, 2, 1});
        sign.color = {1.0f, 0.5f, 0.0f, 1.0f};
        placeDecal(registry, sign, {}, {0, 0, 1});
        const mge_test::Image image = shoot();
        CHECK(close(at(image, 0, 0), {255, 128, 0}));
        CHECK(close(at(image, 2, 0), {0, 0, 0}));
    }
    SUBCASE("roughness") {
        setup.lighting.sunDirection = {0, 0, -1};
        placeDecal(registry, decal("wet", {1, 1, 1}), {}, {0, 0, 1});
        const mge_test::Image image = shoot(MeshMaterial::pbr(0.0f, 0.9f));
        CHECK(at(image, 0, 0).r > at(image, 1, 0).r + 40); // Shines
        CHECK(shoot().rgba[0] == 0);
    }
}

TEST_CASE("Render: thousands of decals cover each other in order, for several cameras (#524)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    DecalSet decals(device);
    REQUIRE(decals.setMaterial("paint", {}));
    const GpuMesh floor = device.uploadMesh(primitives::plane(80.0f, 80.0f));
    Pcg32 rng(524);
    std::vector<PlacedDecal> placed;
    Registry registry;
    for (int i = 0; i < 3000; i++) {
        Decal d = decal("paint", {0.4f + rng.nextFloat01() * 1.6f, 0.4f + rng.nextFloat01(), 0.5f});
        d.color = {rng.nextFloat01(), rng.nextFloat01(), rng.nextFloat01(), 1.0f};
        d.order = i % 5;
        const glm::vec3 point((rng.nextFloat01() - 0.5f) * 60.0f, 0.0f, (rng.nextFloat01() - 0.5f) * 60.0f);
        placeDecal(registry, d, point, {0, 1, 0}, rng.nextFloat01() * 360.0f);
    }
    gatherDecals(registry, placed);
    decals.update(placed);
    CHECK(decals.count() == 3000);

    // Two cameras in the same pass: one from above, and one close to the floor
    const glm::vec3 eyes[2] = {{0, 30, 0.1f}, {5, 2, 25}};
    glm::mat4 cameras[2];
    for (int i = 0; i < 2; i++)
        cameras[i] = glm::perspectiveRH_ZO(glm::radians(60.0f), 0.5f, 0.1f, 200.0f) *
                     glm::lookAt(eyes[i], glm::vec3(0.0f), glm::vec3(0, 1, 0));
    Setup setup;
    setup.lights = {LocalLight::point({900, 0, 0}, glm::vec3(1.0f), 1.0f, 1.0f)}; // Not in view
    const mge_test::Image image = render(device, renderer, &decals, setup, [&] {
        for (int i = 0; i < 2; i++) {
            renderer.setViewport({std::uint32_t(i) * kSize / 2, 0, kSize / 2, kSize});
            renderer.setCamera(cameras[i], eyes[i]);
            renderer.draw(floor, glm::mat4(1.0f));
        }
    });
    CHECK(renderer.stats().decals > 1000);
    CHECK(renderer.stats().decals < 5000);

    int wrong = 0, covered = 0, checked = 0;
    for (std::uint32_t y = 0; y < kSize; y++) {
        for (std::uint32_t x = 0; x < kSize; x++) {
            const int view = x < kSize / 2 ? 0 : 1;
            const float across = (float(x % (kSize / 2)) + 0.5f) / float(kSize / 2) * 2.0f - 1.0f;
            const float up = 1.0f - (float(y) + 0.5f) / float(kSize) * 2.0f;
            const glm::vec4 p = glm::inverse(cameras[view]) * glm::vec4(across, up, 0.5f, 1.0f);
            const glm::vec3 ray = glm::vec3(p) / p.w - eyes[view];
            if (ray.y > -1e-3f) continue;
            const glm::vec3 point = eyes[view] - ray * (eyes[view].y / ray.y);
            if (std::max(std::abs(point.x), std::abs(point.z)) > 39.0f) continue;
            // Colour of the last one here. Near an edge the filter mixes it with the floor
            glm::vec3 expected(1.0f);
            bool edge = false;
            for (const PlacedDecal& d : placed) {
                if (glm::length(point - d.center) > d.radius) continue;
                const glm::vec3 box = glm::abs(glm::vec3(d.toBox * glm::vec4(point, 1.0f)));
                const float outside = std::max({box.x, box.y, box.z}) - 0.5f;
                if (std::abs(outside) < 1e-3f) edge = true;
                if (outside < 0.0f) expected = glm::vec3(d.color);
            }
            if (edge) continue;
            checked++;
            covered += expected != glm::vec3(1.0f) ? 1 : 0;
            const std::uint8_t* got = image.pixel(x, y);
            if (!close({got[0], got[1], got[2]}, glm::ivec3(glm::round(expected * 255.0f)), 2)) wrong++;
        }
    }
    CHECK(checked > 25000);
    CHECK(covered > checked / 3);
    CHECK(wrong == 0);
}

TEST_CASE("Render: decals on a street corner, golden (#524)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    DecalSet decals(device);
    // A disc with a dent: red paint with a soft edge, and a crater for the normal
    constexpr int kTexture = 64;
    std::vector<glm::u8vec4> color, normal;
    for (int y = 0; y < kTexture; y++) {
        for (int x = 0; x < kTexture; x++) {
            const glm::vec2 p =
                (glm::vec2(x, -y) + glm::vec2(0.5f, -0.5f)) / float(kTexture) * 2.0f + glm::vec2(-1.0f, 1.0f);
            const float r = glm::length(p);
            const float alpha = glm::clamp((0.95f - r) * 12.0f, 0.0f, 1.0f);
            const bool ring = r > 0.6f;
            color.push_back(
                glm::u8vec4(ring ? 220 : 240, ring ? 30 : 230, ring ? 30 : 220, int(alpha * 255)));
            const float slope = r < 0.5f ? 0.8f : 0.0f; // Like a bowl: down toward the middle
            const glm::vec2 n = r > 1e-3f ? -p / r * slope * r * 2.0f : glm::vec2(0.0f);
            normal.push_back(
                glm::u8vec4(int((n.x * 0.5f + 0.5f) * 255), int((n.y * 0.5f + 0.5f) * 255), 200, 255));
        }
    }
    const Texture2D colorTexture = pixels(device, kTexture, kTexture, color);
    const Texture2D normalTexture = pixels(device, kTexture, kTexture, normal);
    REQUIRE(decals.setMaterial("sign", {&colorTexture, &normalTexture, nullptr, 0.4f}));
    REQUIRE(decals.setMaterial("stripe", {nullptr, nullptr, nullptr, 0.9f}));
    const GpuMesh floor = device.uploadMesh(
        primitives::plane(20.0f, 20.0f, 1, 1, glm::vec4(0.35f, 0.36f, 0.4f, 1.0f)));
    const GpuMesh box =
        device.uploadMesh(primitives::box(glm::vec3(2.0f), glm::vec4(0.7f, 0.6f, 0.45f, 1.0f)));

    Registry registry;
    placeDecal(registry, decal("sign", {1.6f, 1.6f, 0.4f}), {0, 1, 1}, {0, 0, 1});
    placeDecal(registry, decal("sign", {1.6f, 1.6f, 0.4f}), {1, 1, 0}, {1, 0, 0}, 30.0f);
    // On the edge between the floor and the box
    placeDecal(registry, decal("sign", {2.0f, 2.0f, 1.5f}), {-0.9f, 0.2f, 1.2f}, {0, 1, 1});
    for (int i = 0; i < 5; i++) {
        Decal stripe = decal("stripe", {0.5f, 3.0f, 0.3f});
        stripe.color = {0.95f, 0.95f, 0.9f, 0.9f};
        placeDecal(registry, stripe, {float(i) - 1.0f, 0, 4}, {0, 1, 0});
    }
    decals.update(registry);
    Setup setup;
    setup.eye = {4.5f, 3.5f, 7.5f};
    setup.camera = glm::perspectiveRH_ZO(glm::radians(45.0f), 1.0f, 0.1f, 100.0f) *
                   glm::lookAt(setup.eye, glm::vec3(0.2f, 0.7f, 1.0f), glm::vec3(0, 1, 0));
    setup.lighting.sunDirection = glm::normalize(glm::vec3(-0.6f, -1.0f, -0.5f));
    setup.lighting.sunColor = glm::vec3(0.75f);
    setup.lighting.skyAmbient = glm::vec3(0.25f);
    setup.lighting.groundAmbient = glm::vec3(0.15f);
    setup.lights = {LocalLight::point({-1.5f, 1.5f, 2.5f}, {1.0f, 0.7f, 0.3f}, 1.2f, 4.0f)};
    const mge_test::Image image = render(device, renderer, &decals, setup, [&] {
        renderer.draw(floor, glm::mat4(1.0f), nullptr, MeshPass::Opaque, MeshMaterial::pbr(0.0f, 0.9f));
        renderer.draw(box, glm::translate(glm::mat4(1.0f), {0, 1, 0}), nullptr, MeshPass::Opaque,
                      MeshMaterial::pbr(0.0f, 0.8f));
    });
    const mge_test::GoldenResult result = mge_test::compareWithGolden("decals", image);
    CHECK_MESSAGE(result.passed, result.message);
}

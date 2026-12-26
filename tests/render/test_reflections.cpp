// Water, reflection probes and screen-space reflections (#526), against what rays of the CPU see
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/core/ecs/Registry.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/graphics/ReflectionProbes.h>
#include <mge/graphics/RenderTexture.h>
#include <mge/graphics/SceneViews.h>
#include <mge/procgen/Primitives.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <vector>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    constexpr std::uint32_t kSize = 160;
    constexpr SDL_GPUTextureFormat kFormat = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;

    struct Eye {
        glm::vec3 position{0.0f};
        glm::mat4 viewProjection{1.0f};
        Eye(const glm::vec3& from, const glm::vec3& to)
            : position(from), viewProjection(glm::perspectiveRH_ZO(glm::radians(70.0f), 1.0f, 0.1f, 200.0f) *
                                             glm::lookAt(from, to, glm::vec3(0, 1, 0))) {}
        // Through the middle of a pixel
        glm::vec3 ray(std::uint32_t x, std::uint32_t y, std::uint32_t width = kSize,
                      std::uint32_t height = kSize) const {
            const glm::vec2 ndc((float(x) + 0.5f) / float(width) * 2.0f - 1.0f,
                                1.0f - (float(y) + 0.5f) / float(height) * 2.0f);
            glm::vec4 p = glm::inverse(viewProjection) * glm::vec4(ndc, 1.0f, 1.0f);
            return glm::normalize(glm::vec3(p) / p.w - position);
        }
    };

    mge_test::Image render(GpuDevice& device, MeshRenderer& renderer, const Eye& eye,
                           const std::function<void()>& draw, int frames = 1) {
        GpuTexture target = device.createRenderTarget(kSize, kSize, kFormat);
        for (int i = 0; i < frames; i++) {
            CommandBuffer cmd = device.acquireCommandBuffer();
            REQUIRE(renderer.begin(cmd, target.get(), kSize, kSize, {0.0f, 0.0f, 0.0f, 1.0f}));
            renderer.setCamera(eye.viewProjection, eye.position);
            draw();
            renderer.end();
            cmd.submitAndWait();
        }
        return {kSize, kSize, device.downloadTexture(target, kSize, kSize)};
    }

    glm::vec3 at(const mge_test::Image& image, std::uint32_t x, std::uint32_t y) {
        const std::uint8_t* p = image.pixel(x, y);
        return glm::vec3(p[0], p[1], p[2]) / 255.0f;
    }
    float difference(const glm::vec3& a, const glm::vec3& b) {
        const glm::vec3 d = glm::abs(a - b);
        return std::max({d.x, d.y, d.z});
    }

    // A room seen from inside, each side in its colour
    struct Room {
        glm::vec3 low{-4.0f, 0.0f, -6.0f};
        glm::vec3 high{4.0f, 5.0f, 6.0f};
        std::array<glm::vec3, 6> colors = {{{0.9f, 0.1f, 0.1f},
                                            {0.1f, 0.8f, 0.1f},
                                            {0.1f, 0.2f, 0.9f},
                                            {0.8f, 0.8f, 0.1f},
                                            {0.1f, 0.7f, 0.8f},
                                            {0.7f, 0.1f, 0.8f}}}; // -x, +x, -y, +y, -z, +z
        MeshData mesh() const {
            MeshData out;
            for (int side = 0; side < 6; side++) {
                const int axis = side / 2, u = (axis + 1) % 3, v = (axis + 2) % 3;
                glm::vec3 normal(0.0f);
                normal[axis] = side % 2 == 0 ? 1.0f : -1.0f;
                std::array<std::uint32_t, 4> corner{};
                for (std::uint32_t c = 0; c < 4; c++) {
                    glm::vec3 p;
                    p[axis] = side % 2 == 0 ? low[axis] : high[axis];
                    p[u] = c == 1 || c == 2 ? high[u] : low[u];
                    p[v] = c >= 2 ? high[v] : low[v];
                    corner[c] = out.addVertex(p, normal, glm::vec4(colors[std::size_t(side)], 1.0f));
                }
                if (side % 2 == 0)
                    out.addQuad(corner[0], corner[1], corner[2], corner[3]);
                else
                    out.addQuad(corner[3], corner[2], corner[1], corner[0]);
            }
            return out;
        }
        // What a ray from inside sees. edge: how near the border of a side is, in metres
        glm::vec3 look(const glm::vec3& from, const glm::vec3& along, float& edge) const {
            float nearest = 1e9f;
            int side = 0;
            for (int axis = 0; axis < 3; axis++) {
                if (std::abs(along[axis]) < 1e-6f) continue;
                const float t = ((along[axis] > 0.0f ? high[axis] : low[axis]) - from[axis]) / along[axis];
                if (t < nearest) {
                    nearest = t;
                    side = axis * 2 + (along[axis] > 0.0f ? 1 : 0);
                }
            }
            const glm::vec3 hit = from + along * nearest;
            edge = 1e9f;
            for (int axis = 0; axis < 3; axis++) {
                if (axis != side / 2) edge = std::min({edge, hit[axis] - low[axis], high[axis] - hit[axis]});
            }
            return colors[std::size_t(side)];
        }
    };

    const glm::mat4 kHere(1.0f);
    MeshMaterial mirror() {
        return MeshMaterial::pbr(1.0f, 0.0f);
    }
} // namespace

TEST_CASE("Render: a mirror floor shows the room around it, from a reflection probe (#526)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, kFormat);
    ReflectionProbes probes(device);
    REQUIRE(renderer.valid());
    REQUIRE(probes.valid());
    renderer.setLighting(Lighting::unlit());
    const Room room;
    const GpuMesh walls = device.uploadMesh(room.mesh());
    const GpuMesh floor = device.uploadMesh(primitives::plane(8.0f, 12.0f));
    const glm::mat4 up = glm::translate(kHere, {0.0f, 0.01f, 0.0f});

    Registry registry;
    const Entity e = registry.create();
    registry.add<Transform>(e).position = {0.0f, 2.5f, 0.0f};
    ReflectionProbe component;
    component.size = room.high - room.low;
    component.offset = {1.0f, -0.5f, 1.5f};
    registry.add<ReflectionProbe>(e, component);

    const auto update = [&] {
        CommandBuffer cmd = device.acquireCommandBuffer();
        SceneFrame frame;
        frame.cmd = &cmd;
        frame.lighting = Lighting::unlit();
        const bool more =
            probes.update(renderer, frame, registry, [&](MeshRenderer& r, const SceneView& view) {
                CHECK(view.layers == component.layers);
                r.draw(walls, kHere);
            });
        cmd.submitAndWait();
        return more;
    };
    CHECK_FALSE(update());
    REQUIRE(probes.baked().size() == 1);
    CHECK(probes.picturesTaken() == 1);

    const Eye eye({-1.0f, 2.2f, 4.0f}, {0.5f, 0.0f, -1.0f});
    renderer.setReflectionProbes(&probes);
    const auto shoot = [&] {
        return render(device, renderer, eye, [&] {
            renderer.draw(walls, kHere);
            renderer.draw(floor, up, nullptr, MeshPass::Opaque, mirror());
        });
    };
    // Pixels of the floor that don't show what a ray sees there
    const auto wrong = [&](const mge_test::Image& image, bool project) {
        int count = 0, differ = 0;
        for (std::uint32_t y = 0; y < kSize; y++) {
            for (std::uint32_t x = 0; x < kSize; x++) {
                const glm::vec3 ray = eye.ray(x, y);
                if (ray.y >= 0.0f) continue;
                const glm::vec3 p = eye.position + ray * ((0.01f - eye.position.y) / ray.y);
                if (std::abs(p.x) > 3.9f || std::abs(p.z) > 5.9f) continue;
                const glm::vec3 r(ray.x, -ray.y, ray.z);
                float edge = 0.0f;
                const glm::vec3 seen = room.look(project ? p : glm::vec3(1.0f, 2.0f, 1.5f), r, edge);
                if (edge < 0.2f) continue;
                count++;
                differ += difference(at(image, x, y), seen) > 0.05f ? 1 : 0;
            }
        }
        CHECK(count > 5000);
        return float(differ) / float(count);
    };
    CHECK(wrong(shoot(), true) < 0.01f);

    SUBCASE("without the box it looks like far away") {
        registry.get<ReflectionProbe>(e).boxProjection = false;
        CHECK_FALSE(update());
        CHECK(probes.picturesTaken() == 1); // The picture is the same
        CHECK(wrong(shoot(), false) < 0.01f);
        CHECK(wrong(shoot(), true) > 0.1f);
    }
    SUBCASE("a new picture only when one is needed") {
        CHECK_FALSE(update());
        CHECK(probes.picturesTaken() == 1);
        registry.get<ReflectionProbe>(e).revision++;
        CHECK_FALSE(update());
        CHECK(probes.picturesTaken() == 2);
        registry.get<Transform>(e).position.x += 0.5f;
        CHECK_FALSE(update());
        CHECK(probes.picturesTaken() == 3);
        probes.invalidate();
        CHECK_FALSE(update());
        CHECK(probes.picturesTaken() == 4);
        registry.get<ReflectionProbe>(e).enabled = false;
        CHECK_FALSE(update());
        CHECK(probes.baked().empty());
    }
    SUBCASE("one picture per frame") {
        const Entity other = registry.create();
        registry.add<Transform>(other).position = {0.0f, 2.5f, 3.0f};
        registry.add<ReflectionProbe>(other, component).size = glm::vec3(1.0f);
        registry.get<ReflectionProbe>(e).revision++;
        CHECK(update());
        CHECK_FALSE(update());
        REQUIRE(probes.baked().size() == 2);
        CHECK(probes.baked()[0].placed.entity == other); // The smaller one first
    }
    SUBCASE("a smaller probe covers a larger one, and leaves the rest to it") {
        const Entity other = registry.create();
        registry.add<Transform>(other).position = {0.0f, 0.0f, 0.0f};
        ReflectionProbe dim = component;
        dim.size = {2.0f, 1.0f, 2.0f};
        dim.offset = {0.0f, 1.0f, 0.0f};
        dim.intensity = 0.0f;
        dim.blend = 0.0f;
        registry.add<ReflectionProbe>(other, dim);
        while (update()) {}
        const mge_test::Image image = shoot();
        for (std::uint32_t y = 0; y < kSize; y += 3) {
            for (std::uint32_t x = 0; x < kSize; x += 3) {
                const glm::vec3 ray = eye.ray(x, y);
                if (ray.y >= 0.0f) continue;
                const glm::vec3 p = eye.position + ray * ((0.01f - eye.position.y) / ray.y);
                const float inside = 1.0f - std::max(std::abs(p.x), std::abs(p.z));
                if (std::abs(inside) < 0.05f || std::abs(p.x) > 3.9f || std::abs(p.z) > 5.9f) continue;
                const glm::vec3 color = at(image, x, y);
                CHECK((std::max({color.x, color.y, color.z}) < 0.02f) == (inside > 0.0f));
            }
        }
    }
    SUBCASE("ambient light") {
        const auto white = [&] { // A white wall that looks at -x
            const mge_test::Image image = render(device, renderer, Eye({0, 2, 0}, {1, 2, 0}), [&] {
                renderer.draw(floor, glm::rotate(glm::translate(kHere, {2.0f, 2.0f, 0.0f}),
                                                 glm::radians(90.0f), glm::vec3(0, 0, 1)));
            });
            return at(image, kSize / 2, kSize / 2);
        };
        CHECK(difference(white(), glm::vec3(1.0f)) < 0.01f); // Lighting::unlit()
        registry.get<ReflectionProbe>(e).diffuse = 1.0f;
        CHECK_FALSE(update());
        const glm::vec3 lit = white(); // Mostly the red side, and some of all but the green one
        CHECK(lit.x > lit.y * 1.3f);
        CHECK(lit.x < 0.9f);
        CHECK(lit.z > 0.1f);
    }
}

TEST_CASE("Render: a polished floor shows what is in view (#526)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, kFormat);
    REQUIRE(renderer.valid());
    Lighting dark = Lighting::unlit(); // What isn't in view is black
    dark.skyAmbient = dark.groundAmbient = glm::vec3(0.0f);
    renderer.setLighting(dark);
    ScreenReflectionSettings settings;
    settings.enabled = true;
    settings.steps = 80;
    renderer.setScreenReflections(settings);
    const GpuMesh floor = device.uploadMesh(primitives::plane(40.0f, 40.0f));
    const GpuMesh box = device.uploadMesh(primitives::box(glm::vec3(1.0f)));
    MeshMaterial red, blue;
    red.emissive = {0.8f, 0.1f, 0.1f};
    blue.emissive = {0.1f, 0.2f, 0.9f};
    struct Block {
        glm::vec3 low, high;
        MeshMaterial material;
    };
    const std::vector<Block> blocks = {{{-3.0f, 0.0f, -4.0f}, {-1.0f, 1.8f, -3.0f}, red},
                                       {{0.5f, 0.3f, -6.0f}, {2.5f, 2.4f, -5.0f}, blue}};
    const auto draw = [&] {
        renderer.draw(floor, kHere, nullptr, MeshPass::Opaque, mirror());
        for (const Block& b : blocks) {
            const glm::mat4 model =
                glm::scale(glm::translate(kHere, (b.low + b.high) * 0.5f), b.high - b.low);
            renderer.draw(box, model, nullptr, MeshPass::Opaque, b.material);
        }
    };
    const Eye eye({0.0f, 1.6f, 4.0f}, {0.0f, 0.4f, -3.0f});
    // The block in the way of a ray
    const auto hit = [&](const glm::vec3& from, const glm::vec3& along, float grow) {
        const Block* nearest = nullptr;
        float distance = 1e9f;
        for (const Block& b : blocks) {
            const auto t = intersectRayAabb(Ray(from, along), Aabb{b.low - grow, b.high + grow});
            if (t && *t < distance) {
                distance = *t;
                nearest = &b;
            }
        }
        return nearest;
    };
    struct Result {
        int reflecting = 0, right = 0, dark = 0, falseLight = 0;
    };
    const auto check = [&](const mge_test::Image& image) {
        Result out;
        for (std::uint32_t y = 0; y < kSize; y++) {
            for (std::uint32_t x = 0; x < kSize; x++) {
                const glm::vec3 ray = eye.ray(x, y);
                if (ray.y > -0.02f || hit(eye.position, ray, 0.05f)) continue;
                const glm::vec3 p = eye.position - ray * (eye.position.y / ray.y);
                if (std::abs(p.x) > 19.0f || p.z < -19.0f) continue;
                const glm::vec3 r(ray.x, -ray.y, ray.z);
                const Block* expected = hit(p, r, -0.06f);
                const Block* maybe = hit(p, r, 0.06f);
                if (expected != maybe) continue; // At an edge
                const glm::vec3 color = at(image, x, y);
                if (expected) {
                    out.reflecting++;
                    out.right += difference(color, expected->material.emissive) < 0.12f ? 1 : 0;
                } else {
                    out.dark++;
                    out.falseLight += difference(color, glm::vec3(0.0f)) > 0.05f ? 1 : 0;
                }
            }
        }
        return out;
    };

    // The first frame has no image to look into. Later the bottom of the blue block is still missing, as the
    // camera doesn't see it
    Result r = check(render(device, renderer, eye, draw));
    REQUIRE(r.reflecting > 1000);
    CHECK(r.right == 0);
    CHECK(r.falseLight == 0);
    r = check(render(device, renderer, eye, draw, 2));
    CHECK(float(r.right) > 0.95f * float(r.reflecting));
    CHECK(float(r.falseLight) < 0.005f * float(r.dark));

    SUBCASE("the camera has moved since the last frame") {
        render(device, renderer, Eye({0.4f, 1.7f, 4.3f}, {0.1f, 0.4f, -3.0f}), draw);
        r = check(render(device, renderer, eye, draw));
        CHECK(float(r.right) > 0.95f * float(r.reflecting));
        CHECK(float(r.falseLight) < 0.005f * float(r.dark));
    }
    SUBCASE("a rough floor has none") {
        const auto rough = [&] {
            renderer.draw(floor, kHere, nullptr, MeshPass::Opaque, MeshMaterial::pbr(1.0f, 0.5f));
        };
        const mge_test::Image image = render(device, renderer, eye, rough, 2);
        CHECK(difference(at(image, kSize / 2, kSize - 20), glm::vec3(0.0f)) < 0.01f);
    }
    SUBCASE("right on the window it can't") {
        GpuTexture window = device.createRenderTarget(kSize, kSize, kFormat);
        device.setWindowTarget(window.get());
        for (int i = 0; i < 2; i++) {
            CommandBuffer cmd = device.acquireCommandBuffer();
            REQUIRE(renderer.begin(cmd, window.get(), kSize, kSize, {0.0f, 0.0f, 0.0f, 1.0f}));
            renderer.setCamera(eye.viewProjection, eye.position);
            draw();
            renderer.end();
            cmd.submitAndWait();
        }
        device.setWindowTarget(nullptr);
        r = check({kSize, kSize, device.downloadTexture(window, kSize, kSize)});
        CHECK(r.right == 0);
    }
    SUBCASE("each part of a split screen has its own") {
        GpuTexture target = device.createRenderTarget(2 * kSize, kSize, kFormat);
        const Eye other({3.0f, 2.5f, 1.0f}, {-2.0f, 0.4f, -4.0f});
        for (int i = 0; i < 2; i++) {
            CommandBuffer cmd = device.acquireCommandBuffer();
            REQUIRE(renderer.begin(cmd, target.get(), 2 * kSize, kSize, {0.0f, 0.0f, 0.0f, 1.0f}));
            renderer.setViewport({0, 0, kSize, kSize});
            renderer.setCamera(other.viewProjection, other.position);
            draw();
            renderer.setViewport({kSize, 0, kSize, kSize});
            renderer.setCamera(eye.viewProjection, eye.position);
            draw();
            renderer.end();
            cmd.submitAndWait();
        }
        const std::vector<std::uint8_t> both = device.downloadTexture(target, 2 * kSize, kSize);
        mge_test::Image right{kSize, kSize, {}};
        for (std::uint32_t y = 0; y < kSize; y++) {
            const auto row = both.begin() + std::ptrdiff_t((y * 2 + 1) * kSize * 4);
            right.rgba.insert(right.rgba.end(), row, row + std::ptrdiff_t(kSize * 4));
        }
        r = check(right);
        CHECK(float(r.right) > 0.95f * float(r.reflecting));
        CHECK(float(r.falseLight) < 0.005f * float(r.dark));
    }
}

TEST_CASE("Render: water shows what is under it, darker with every metre (#526)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, kFormat);
    REQUIRE(renderer.valid());
    renderer.setLighting(Lighting::unlit());
    // Ground that goes down to -4 m, with something standing out of the water
    MeshData slope = primitives::plane(20.0f, 20.0f, 1, 1, glm::vec4(0.8f, 0.7f, 0.5f, 1.0f));
    for (glm::vec3& p : slope.positions) p.y = p.z * 0.4f;
    const GpuMesh ground = device.uploadMesh(slope);
    const GpuMesh post = device.uploadMesh(primitives::box({0.5f, 6.0f, 0.5f}, {0.1f, 0.6f, 0.2f, 1.0f}));
    const GpuMesh surface = device.uploadMesh(primitives::plane(20.0f, 20.0f, 20, 20));
    const glm::mat4 postAt = glm::translate(kHere, {0.8f, 0.0f, -2.0f});
    const auto solid = [&] {
        renderer.draw(ground, kHere);
        renderer.draw(post, postAt);
    };
    const Eye eye({0.0f, 3.0f, 4.0f}, {0.0f, -0.5f, -3.0f});
    WaterMaterial water;
    water.waves.height = 0.0f;
    water.ripples = 0.0f;
    water.reflection = 0.0f;
    water.foam = 0.0f;
    water.color = glm::vec3(0.0f);
    const mge_test::Image dry = render(device, renderer, eye, solid);

    SUBCASE("clear and calm: it can't be seen") {
        water.absorption = glm::vec3(0.0f);
        const mge_test::Image wet = render(device, renderer, eye, [&] {
            solid();
            REQUIRE(renderer.drawWater(surface, kHere, water, 0.0));
        });
        int different = 0;
        for (std::uint32_t y = 0; y < kSize; y++) {
            for (std::uint32_t x = 0; x < kSize; x++)
                different += difference(at(wet, x, y), at(dry, x, y)) > 0.01f ? 1 : 0;
        }
        CHECK(different <= 20); // At the horizon
    }
    SUBCASE("the light that is lost on the way") {
        water.absorption = {0.5f, 0.2f, 0.05f};
        const mge_test::Image wet = render(device, renderer, eye, [&] {
            solid();
            REQUIRE(renderer.drawWater(surface, kHere, water, 0.0));
        });
        int count = 0;
        for (std::uint32_t y = 40; y < kSize; y += 2) {
            for (std::uint32_t x = 0; x < kSize; x += 2) {
                const glm::vec3 ray = eye.ray(x, y);
                const glm::vec3 in = eye.position - ray * (eye.position.y / ray.y);
                // Where the ray meets the slope y = 0.4 z
                const float t = (0.4f * eye.position.z - eye.position.y) / (ray.y - 0.4f * ray.z);
                const glm::vec3 below = eye.position + ray * t;
                if (ray.y >= 0.0f || in.z > -0.2f || std::abs(below.x) > 9.0f || below.z < -9.5f) continue;
                if (intersectRayAabb(Ray(eye.position, ray), Aabb{{0.4f, -3.2f, -2.4f}, {1.2f, 3.2f, -1.6f}}))
                    continue;
                const float path = glm::distance(in, below);
                const glm::vec3 expected = at(dry, x, y) * glm::exp(-water.absorption * path);
                CHECK(difference(at(wet, x, y), expected) < 0.012f);
                count++;
            }
        }
        CHECK(count > 500);
    }
    SUBCASE("waves bend the ground, and not what stands in front") {
        water.absorption = glm::vec3(0.0f);
        water.waves.height = 0.08f;
        water.waves.length = 2.0f;
        const mge_test::Image wet = render(device, renderer, eye, [&] {
            solid();
            REQUIRE(renderer.drawWater(surface, kHere, water, 0.7));
        });
        int moved = 0;
        for (std::uint32_t y = 0; y < kSize; y++) {
            for (std::uint32_t x = 0; x < kSize; x++) {
                const glm::vec3 ray = eye.ray(x, y); // To the front of the post, at z = -1.75
                const bool above = eye.position.y - ray.y / ray.z * 5.75f > 0.15f;
                const bool differs = difference(at(wet, x, y), at(dry, x, y)) > 0.02f;
                if (above && at(dry, x, y).y > at(dry, x, y).x * 2.0f) CHECK_FALSE(differs); // The post
                moved += differs ? 1 : 0;
            }
        }
        CHECK(moved > 30);
    }
    SUBCASE("on the window it is blended over the ground") {
        GpuTexture window = device.createRenderTarget(kSize, kSize, kFormat);
        device.setWindowTarget(window.get());
        CommandBuffer cmd = device.acquireCommandBuffer();
        REQUIRE(renderer.begin(cmd, window.get(), kSize, kSize, {0.0f, 0.0f, 0.0f, 1.0f}));
        renderer.setCamera(eye.viewProjection, eye.position);
        solid();
        water.color = {0.0f, 0.0f, 1.0f};
        CHECK(renderer.drawWater(surface, kHere, water, 0.0));
        renderer.end();
        cmd.submitAndWait();
        device.setWindowTarget(nullptr);
        const mge_test::Image image{kSize, kSize, device.downloadTexture(window, kSize, kSize)};
        const glm::vec3 color = at(image, kSize / 4, kSize / 2);
        CHECK(difference(color, glm::mix(at(dry, kSize / 4, kSize / 2), glm::vec3(0, 0, 1), 0.75f)) < 0.02f);
    }
}

TEST_CASE("Render: the waves are where the CPU says (#526)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, kFormat);
    REQUIRE(renderer.valid());
    renderer.setLighting(Lighting::unlit());
    WaterMaterial water;
    water.waves.height = 1.5f;
    water.waves.length = 7.0f;
    water.waves.direction = {1.0f, 0.3f};
    // A thin strip along x, seen from the side
    const GpuMesh strip = device.uploadMesh(primitives::plane(10.0f, 0.02f, 200, 1));
    Eye side({0.0f, 0.0f, 10.0f}, {0.0f, 0.0f, 0.0f});
    side.viewProjection = glm::orthoRH_ZO(-4.0f, 4.0f, -4.0f, 4.0f, 0.1f, 20.0f) *
                          glm::lookAt(side.position, glm::vec3(0.0f), glm::vec3(0, 1, 0));
    // From below its rim is a line that is too thin: a wall of water down to the bottom of the image
    MeshData wall;
    for (int i = 0; i <= 200; i++) {
        const float x = -5.0f + 0.05f * float(i);
        wall.addVertex({x, 0.0f, 0.0f}, {0, 1, 0});
        wall.addVertex({x, -9.0f, 0.0f}, {0, 1, 0});
        if (i > 0) {
            const auto k = std::uint32_t(i * 2);
            wall.addQuad(k - 2, k - 1, k + 1, k);
        }
    }
    const GpuMesh curtain = device.uploadMesh(wall);
    for (const double time : {0.0, 1.3, 7200.5}) {
        const mge_test::Image image =
            render(device, renderer, side, [&] { CHECK(renderer.drawWater(curtain, kHere, water, time)); });
        for (std::uint32_t x = 4; x < kSize; x += 8) {
            std::uint32_t top = 0;
            while (top < kSize && difference(at(image, x, top), glm::vec3(0.0f)) < 0.004f) top++;
            const float height = 4.0f - float(top) * 8.0f / float(kSize);
            const float expected = waterHeight(water.waves, {-4.0f + (float(x) + 0.5f) * 0.05f, 0.0f}, time);
            CHECK(std::abs(height - expected) < 0.08f);
        }
    }
}

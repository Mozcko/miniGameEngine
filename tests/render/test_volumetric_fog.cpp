// Volumetric fog (#527), against a march along the same rays on the CPU
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/core/Particles.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/graphics/ParticleDraw.h>
#include <mge/graphics/ShadowMap.h>
#include <mge/graphics/DayNight.h>
#include <mge/graphics/Sky.h>
#include <mge/procgen/MeshOps.h>
#include <mge/procgen/Primitives.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    constexpr std::uint32_t kSize = 96;
    constexpr SDL_GPUTextureFormat kFormat = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;
    constexpr float kFov = glm::radians(60.0f);

    struct Eye {
        glm::vec3 position{0.0f};
        glm::mat4 view{1.0f};
        glm::mat4 viewProjection{1.0f};
        Eye(const glm::vec3& from, const glm::vec3& to,
            const glm::mat4& projection = glm::perspectiveRH_ZO(kFov, 1.0f, 0.1f, 200.0f))
            : position(from), view(glm::lookAt(from, to, glm::vec3(0, 1, 0))),
              viewProjection(projection * view) {}
        glm::vec3 unproject(float x, float y, float depth) const {
            const glm::vec4 p = glm::inverse(viewProjection) *
                                glm::vec4((x + 0.5f) / float(kSize) * 2.0f - 1.0f,
                                          1.0f - (y + 0.5f) / float(kSize) * 2.0f, depth, 1.0f);
            return glm::vec3(p) / p.w;
        }
    };

    // Half floats, as they come out of the GPU
    struct HalfImage {
        std::vector<std::uint8_t> bytes;
        glm::vec3 at(std::uint32_t x, std::uint32_t y) const {
            const auto channel = [&](std::uint32_t c) {
                const std::size_t i = ((y * kSize + x) * 4 + c) * 2;
                const int half = int(bytes[i]) | int(bytes[i + 1]) << 8;
                const int exponent = (half >> 10) & 31, mantissa = half & 1023;
                const float value = exponent == 0 ? std::ldexp(float(mantissa), -24)
                                                  : std::ldexp(float(1024 + mantissa), exponent - 25);
                return (half & 0x8000) != 0 ? -value : value;
            };
            return {channel(0), channel(1), channel(2)};
        }
    };

    HalfImage render(GpuDevice& device, MeshRenderer& renderer, const Eye& eye,
                     const std::function<void()>& draw,
                     const std::function<void(CommandBuffer&)>& before = {}) {
        GpuTexture target = device.createRenderTarget(kSize, kSize, kFormat);
        CommandBuffer cmd = device.acquireCommandBuffer();
        if (before) before(cmd);
        REQUIRE(renderer.begin(cmd, target.get(), kSize, kSize, {0.0f, 0.0f, 0.0f, 1.0f}));
        renderer.setCamera(eye.viewProjection, eye.position);
        draw();
        renderer.end();
        cmd.submitAndWait();
        return {device.downloadTexture(target, kSize, kSize, 8)};
    }

    float phase(float g, float cosine) { // × π
        return (1.0f - g * g) / (4.0f * std::pow(1.0f + g * g - 2.0f * g * cosine, 1.5f));
    }

    // What reaches the camera from `behind`, which is `length` metres away: light(p) = what one metre of fog
    // of density 1 sends to it
    glm::vec3 march(const glm::vec3& from, const glm::vec3& ray, float length, const glm::vec3& behind,
                    const std::function<float(const glm::vec3&)>& density,
                    const std::function<glm::vec3(const glm::vec3&)>& light) {
        constexpr int kSteps = 600;
        const float step = length / float(kSteps);
        glm::vec3 sum(0.0f);
        float left = 1.0f;
        for (int i = 0; i < kSteps; i++) {
            const glm::vec3 p = from + ray * ((float(i) + 0.5f) * step);
            const float d = density(p);
            sum += light(p) * (d * left * step);
            left *= std::exp(-d * step);
        }
        return behind * left + sum;
    }

    float difference(const glm::vec3& a, const glm::vec3& b) {
        const glm::vec3 d = glm::abs(a - b);
        return std::max({d.x, d.y, d.z});
    }

    // A wall that covers the whole view, at right angles to z
    struct Wall {
        float z = -20.0f;
        MeshData mesh(const glm::vec3& color) const {
            MeshData out;
            const glm::vec4 c(color, 1.0f);
            const auto v = [&](float x, float y) {
                return out.addVertex(glm::vec3(x, y, z), glm::vec3(0, 0, 1), c);
            };
            const auto a = v(-200, -200), b = v(200, -200), d = v(200, 200), e = v(-200, 200);
            out.addQuad(a, b, d, e);
            return out;
        }
    };
    const glm::mat4 kHere(1.0f);

    // Greatest and mean difference over a grid of pixels
    struct Comparison {
        float greatest = 0.0f;
        float mean = 0.0f;
        glm::uvec2 where{0};
        float brightest = 0.0f;
    };
    Comparison compare(const HalfImage& image,
                       const std::function<glm::vec3(std::uint32_t, std::uint32_t)>& expected) {
        Comparison out;
        int count = 0;
        for (std::uint32_t y = 2; y < kSize; y += 5)
            for (std::uint32_t x = 2; x < kSize; x += 5) {
                const glm::vec3 e = expected(x, y);
                const float d = difference(image.at(x, y), e);
                if (d > out.greatest) {
                    out.greatest = d;
                    out.where = {x, y};
                }
                out.brightest = std::max({out.brightest, e.x, e.y, e.z});
                out.mean += d;
                count++;
            }
        out.mean /= float(count);
        return out;
    }
    void checkClose(const Comparison& c, float mean, float greatest) {
        INFO("mean ", c.mean, ", greatest ", c.greatest, " at ", c.where.x, ", ", c.where.y, ", brightest ",
             c.brightest);
        CHECK(c.mean < mean);
        CHECK(c.greatest < greatest);
    }
} // namespace

TEST_CASE("Render: even fog dims what is behind it and adds its own light (#527)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, kFormat);
    Lighting lighting = Lighting::unlit();
    lighting.skyAmbient = {0.6f, 0.7f, 0.9f};
    lighting.groundAmbient = {0.2f, 0.3f, 0.1f};
    renderer.setLighting(lighting);
    const glm::vec3 paint(0.9f, 0.2f, 0.1f);
    const glm::vec3 ambient = (lighting.skyAmbient + lighting.groundAmbient) * 0.5f;

    VolumetricFogSettings fog;
    fog.density = 0.06f;
    fog.color = {0.9f, 1.0f, 0.5f};
    fog.distance = 40.0f;
    fog.cells = {32, 32, 48};
    const auto expect = [&](const Eye& eye, const Wall& wall, bool orthographic = false) {
        return [&, eye, wall, orthographic](std::uint32_t x, std::uint32_t y) {
            const glm::vec3 far01 = eye.unproject(float(x), float(y), 1.0f);
            const glm::vec3 from = orthographic ? eye.unproject(float(x), float(y), 0.0f) : eye.position;
            const glm::vec3 ray = glm::normalize(far01 - from);
            const float depth = std::min(from.z - wall.z, fog.distance); // The eye looks along -z
            const float left = std::exp(-fog.density * depth / -ray.z);
            return paint * ambient * left + fog.color * ambient * (1.0f - left);
        };
    };
    const Eye eye({1.0f, 2.0f, 5.0f}, {1.0f, 2.0f, 0.0f});
    for (const float z : {4.0f, 0.0f, -20.0f, -100.0f}) { // The last one is behind the end of the fog
        CAPTURE(z);
        const Wall wall{z};
        const GpuMesh mesh = device.uploadMesh(wall.mesh(paint));
        const auto draw = [&] { renderer.draw(mesh, kHere); };
        renderer.setVolumetricFog({});
        const HalfImage off = render(device, renderer, eye, draw);
        CHECK(difference(off.at(40, 40), paint * ambient) < 0.01f); // Off by default
        fog.enabled = true;
        renderer.setVolumetricFog(fog);
        const glm::vec3 lit = off.at(40, 40) / ambient / paint; // 1, unless the wall is lit differently
        CHECK(difference(lit, glm::vec3(1.0f)) < 0.02f);
        const HalfImage on = render(device, renderer, eye, draw);
        checkClose(compare(on, expect(eye, wall)), 0.004f, 0.01f);
    }

    // Without perspective the depth begins at the near plane
    const Eye flat({1.0f, 2.0f, 5.0f}, {1.0f, 2.0f, 0.0f},
                   glm::orthoRH_ZO(-6.0f, 6.0f, -6.0f, 6.0f, 0.0f, 100.0f));
    const Wall wall{-10.0f};
    const GpuMesh mesh = device.uploadMesh(wall.mesh(paint));
    checkClose(compare(render(device, renderer, flat, [&] { renderer.draw(mesh, kHere); }),
                       expect(flat, wall, true)),
               0.004f, 0.01f);
}

TEST_CASE("Render: the sun comes through a hole in shafts (#527)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, kFormat);
    ShadowSettings shadowSettings;
    shadowSettings.enabled = true;
    shadowSettings.maxDistance = 60.0f;
    ShadowMap shadows(device, shadowSettings);
    Lighting lighting = Lighting::unlit();
    lighting.sunDirection = glm::normalize(glm::vec3(0.5f, -1.0f, 0.2f));
    lighting.sunColor = {1.5f, 1.2f, 0.9f};
    lighting.skyAmbient = lighting.groundAmbient = glm::vec3(0.0f);
    renderer.setLighting(lighting);

    // A roof 6 m up with a square hole of 2 m
    constexpr float kRoof = 6.0f;
    MeshData roof;
    const auto slab = [&](const glm::vec2& low, const glm::vec2& high) {
        const glm::vec2 size = high - low, middle = (high + low) * 0.5f;
        MeshData part = primitives::box({size.x, 0.2f, size.y});
        transformMesh(part, glm::translate(glm::mat4(1.0f), {middle.x, kRoof, middle.y}));
        appendMesh(roof, part);
    };
    slab({-30, -30}, {30, -1});
    slab({-30, 1}, {30, 30});
    slab({-30, -1}, {-1, 1});
    slab({1, -1}, {30, 1});
    const GpuMesh roofMesh = device.uploadMesh(roof);
    const Wall wall{-8.0f};
    const GpuMesh wallMesh = device.uploadMesh(wall.mesh(glm::vec3(0.0f))); // Black
    const Eye eye({0.0f, 2.5f, 9.0f}, {0.5f, 2.5f, 0.0f});

    VolumetricFogSettings fog;
    fog.enabled = true;
    fog.density = 0.08f;
    fog.anisotropy = 0.6f;
    fog.distance = 25.0f;
    fog.cells = {96, 96, 64};
    fog.samples = 4;
    renderer.setVolumetricFog(fog);
    const glm::vec3 toSun = -lighting.sunDirection;
    const auto lit = [&](const glm::vec3& p) {
        const glm::vec3 q = p + toSun * ((kRoof - p.y) / toSun.y); // Where its sunlight crosses the roof
        return p.y > kRoof || (std::abs(q.x) < 1.0f && std::abs(q.z) < 1.0f);
    };
    const auto draw = [&] {
        renderer.setShadows(&shadows);
        renderer.draw(wallMesh, kHere);
    };
    const auto shadowPass = [&](CommandBuffer& cmd) {
        const ShadowCascades cascades =
            computeShadowCascades(eye.view, kFov, 1.0f, 0.1f, lighting.sunDirection, shadowSettings);
        shadows.render(cmd, cascades, [&](ShadowPass& pass) { pass.draw(roofMesh, kHere); });
    };
    const HalfImage image = render(device, renderer, eye, draw, shadowPass);
    const auto expected = [&](std::uint32_t x, std::uint32_t y) {
        const glm::vec3 ray = glm::normalize(eye.unproject(float(x), float(y), 1.0f) - eye.position);
        const float length = (wall.z - eye.position.z) / ray.z;
        const float scattering = phase(fog.anisotropy, glm::dot(toSun, ray));
        return march(
            eye.position, ray, length, glm::vec3(0.0f), [&](const glm::vec3&) { return fog.density; },
            [&](const glm::vec3& p) { return lit(p) ? lighting.sunColor * scattering : glm::vec3(0.0f); });
    };
    const Comparison result = compare(image, expected);
    CHECK(result.brightest > 0.04f); // There is a shaft
    checkClose(result, 0.002f, 0.02f);
    // Without shadows there is light everywhere
    const HalfImage open = render(device, renderer, eye, [&] {
        renderer.setShadows(nullptr);
        renderer.draw(wallMesh, kHere);
    });
    CHECK(open.at(5, 48).x > image.at(5, 48).x + 0.05f);
}

TEST_CASE("Render: local lights glow in fog that gets thinner upwards (#527)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, kFormat);
    Lighting lighting = Lighting::unlit();
    lighting.skyAmbient = lighting.groundAmbient = glm::vec3(0.0f);
    renderer.setLighting(lighting);
    const std::vector<LocalLight> lights = {
        LocalLight::point({-2.0f, 1.0f, -4.0f}, {1.0f, 0.4f, 0.1f}, 6.0f, 4.0f),
        LocalLight::spot({2.5f, 4.0f, -4.0f}, {-0.2f, -1.0f, 0.0f}, {0.2f, 0.5f, 1.0f}, 8.0f, 8.0f, 15.0f,
                         25.0f)};
    renderer.setLocalLights(lights);
    VolumetricFogSettings fog;
    fog.enabled = true;
    fog.density = 0.1f;
    fog.anisotropy = 0.3f;
    fog.localLights = 1.5f;
    fog.baseHeight = 0.5f;
    fog.heightFalloff = 0.4f;
    fog.distance = 20.0f;
    fog.cells = {96, 96, 96};
    fog.samples = 2;
    renderer.setVolumetricFog(fog);
    const Wall wall{-9.0f};
    const GpuMesh wallMesh = device.uploadMesh(wall.mesh(glm::vec3(0.0f)));
    const Eye eye({0.0f, 1.5f, 4.0f}, {0.0f, 1.5f, 0.0f});
    const HalfImage image = render(device, renderer, eye, [&] { renderer.draw(wallMesh, kHere); });
    const auto expected = [&](std::uint32_t x, std::uint32_t y) {
        const glm::vec3 ray = glm::normalize(eye.unproject(float(x), float(y), 1.0f) - eye.position);
        const float length = (wall.z - eye.position.z) / ray.z;
        return march(
            eye.position, ray, length, glm::vec3(0.0f),
            [&](const glm::vec3& p) {
                return fog.density * std::min(1.0f, std::exp(-(p.y - fog.baseHeight) * fog.heightFalloff));
            },
            [&](const glm::vec3& p) {
                glm::vec3 sum(0.0f);
                for (const LocalLight& light : lights) {
                    const glm::vec3 to = light.position - p;
                    const float d = glm::length(to);
                    const float cone = light.isSpot() ? glm::smoothstep(light.cosOuter, light.cosInner,
                                                                        glm::dot(-to / d, light.direction))
                                                      : 1.0f;
                    sum += light.color * (localLightAttenuation(d, light.range) * cone * fog.localLights *
                                          phase(fog.anisotropy, glm::dot(to / d, ray)));
                }
                return sum;
            });
    };
    const Comparison result = compare(image, expected);
    CHECK(result.brightest > 0.5f);
    checkClose(result, 0.004f, 0.03f);
}

TEST_CASE("Render: sky and particles are in the fog too, and each camera has its own (#527)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, kFormat);
    SkyRenderer sky(device, kFormat, device.depthFormat());
    ParticleRenderer particles(device, kFormat);
    Lighting lighting = Lighting::unlit();
    lighting.skyAmbient = lighting.groundAmbient = {0.2f, 0.4f, 0.6f};
    renderer.setLighting(lighting);
    SkySettings colors;
    colors.zenithColor = colors.horizonColor = colors.groundColor = {0.8f, 0.6f, 0.1f};
    colors.sunColor = glm::vec3(0.0f);
    colors.starsIntensity = 0.0f;

    VolumetricFogSettings fog;
    fog.enabled = true;
    fog.density = 0.05f;
    fog.distance = 20.0f;
    fog.cells = {16, 16, 32};
    renderer.setVolumetricFog(fog);
    const Eye eye({0, 0, 0}, {0, 0, -1});
    const auto fogged = [&](const glm::vec3& behind, float metres) {
        const float left = std::exp(-fog.density * metres);
        return behind * left + lighting.skyAmbient * (1.0f - left);
    };
    const auto drawSky = [&] { sky.draw(renderer, glm::inverse(eye.viewProjection), eye.position, colors); };
    const glm::vec3 skySeen = fogged(colors.zenithColor, fog.distance);
    CHECK(difference(render(device, renderer, eye, drawSky).at(48, 48), skySeen) < 0.01f);

    // One particle, 5 m away and larger than the view
    Texture2D white = Texture2D::white(device);
    ParticleBillboardOptions options;
    options.texture = &white;
    for (const ParticleBlend blend : {ParticleBlend::Alpha, ParticleBlend::Additive}) {
        CAPTURE(int(blend));
        ParticleEmitterDesc desc;
        desc.capacity = 1;
        desc.rate = 0.0f;
        desc.lifeMin = desc.lifeMax = 10.0f;
        desc.speedMin = desc.speedMax = 0.0f;
        desc.sizeMin = desc.sizeMax = 50.0f;
        desc.gravity = glm::vec3(0.0f);
        desc.colorOverLife = ParticleGradient::constant({0.5f, 0.1f, 0.3f, 0.4f});
        desc.sizeOverLife = ParticleCurve::constant(1.0f);
        desc.blend = blend;
        ParticleEmitter emitter(desc);
        emitter.burst(1, {0, 0, -5}, glm::quat(1, 0, 0, 0));
        REQUIRE(emitter.aliveCount() == 1);
        const HalfImage image = render(device, renderer, eye, [&] {
            drawSky();
            particles.add(emitter, eye.position, {1, 0, 0}, {0, 1, 0}, options);
            particles.flush(renderer);
        });
        const glm::vec3 smoke(0.5f, 0.1f, 0.3f);
        const glm::vec3 expected = blend == ParticleBlend::Alpha
                                       ? skySeen * 0.6f + fogged(smoke, 5.0f) * 0.4f
                                       : skySeen + smoke * (0.4f * std::exp(-fog.density * 5.0f));
        CHECK(difference(image.at(48, 48), expected) < 0.01f);
    }

    // Two cameras in one pass: 5 m and 15 m from the wall
    const GpuMesh wall = device.uploadMesh(Wall{-5.0f}.mesh(glm::vec3(1.0f)));
    const Eye behind({0, 0, 10}, {0, 0, 0});
    const HalfImage split = render(device, renderer, eye, [&] {
        renderer.setViewport({0, 0, kSize / 2, kSize});
        renderer.setCamera(eye.viewProjection, eye.position);
        renderer.draw(wall, kHere);
        renderer.setViewport({kSize / 2, 0, kSize / 2, kSize});
        renderer.setCamera(behind.viewProjection, behind.position);
        renderer.draw(wall, kHere);
    });
    CHECK(difference(split.at(kSize / 4, 48), fogged(lighting.skyAmbient, 5.0f)) < 0.01f);
    CHECK(difference(split.at(kSize * 3 / 4, 48), fogged(lighting.skyAmbient, 15.0f)) < 0.01f);
}

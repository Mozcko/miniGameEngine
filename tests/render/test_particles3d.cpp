// 3D particles (#213): ParticleRenderer billboards, additive/alpha pipelines and depth testing
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/graphics/ParticleDraw.h>
#include <mge/procgen/Primitives.h>

#include <glm/gtc/matrix_transform.hpp>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    constexpr std::uint32_t kSize = 128;
    const glm::vec3 kEye(0.0f, 1.5f, 6.0f);
    const glm::vec3 kTarget(0.0f, 1.0f, 0.0f);

    glm::mat4 viewProj() {
        return glm::perspectiveRH_ZO(glm::radians(50.0f), 1.0f, 0.1f, 50.0f) *
               glm::lookAt(kEye, kTarget, glm::vec3(0, 1, 0));
    }

    ParticleEmitter settled(ParticleEmitterDesc d, float seconds) {
        d.seed = 99;
        ParticleEmitter e(d);
        for (int i = 0; i < int(seconds * 60.0f); ++i) e.update(1.0f / 60.0f, {0.0f, 0.3f, 0.0f});
        return e;
    }
} // namespace

TEST_CASE("ParticleRenderer: billboards face the camera and batch by blend mode (#213)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    ParticleRenderer particles(gpu.device(), SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    REQUIRE(particles.valid());
    const ParticleEmitter fire = settled(particles::fire(), 1.0f);
    const ParticleEmitter smoke = settled(particles::smoke(), 2.0f);
    const glm::vec3 right(1, 0, 0), up(0, 1, 0);
    particles.add(fire, kEye, right, up);
    particles.add(fire, kEye, right, up); // Same blend and texture: merged
    particles.add(smoke, kEye, right, up);
    CHECK(particles.quadCount() > fire.aliveCount());
    // Every quad lies in a plane facing +Z (the camera's view axis)
    for (std::size_t q = 0; q < particles.quadCount(); ++q) {
        const auto& v = particles.vertices();
        const glm::vec3 n =
            glm::cross(v[q * 6 + 1].position - v[q * 6].position, v[q * 6 + 2].position - v[q * 6].position);
        CHECK(std::abs(glm::normalize(n).z) == doctest::Approx(1.0f).epsilon(1e-3));
    }
    particles.clear();
    CHECK(particles.quadCount() == 0);
}

TEST_CASE("Render: additive sparks and fire, alpha smoke, hidden behind a wall (#213)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    ParticleRenderer particles(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    REQUIRE(renderer.valid());
    REQUIRE(particles.valid());
    const GpuMesh floor =
        device.uploadMesh(primitives::plane(10.0f, 10.0f, 1, 1, {0.15f, 0.15f, 0.18f, 1.0f}));
    // A wall on the right half, between the camera and a second fire
    const GpuMesh wall = device.uploadMesh(primitives::box({1.5f, 3.0f, 0.2f}, {0.3f, 0.3f, 0.35f, 1.0f}));
    const ParticleEmitter fire = settled(particles::fire(), 1.0f);
    const ParticleEmitter smoke = settled(particles::smoke(), 2.5f);
    ParticleEmitterDesc hiddenDesc = particles::fire();
    ParticleEmitter hidden(hiddenDesc);
    for (int i = 0; i < 60; ++i) hidden.update(1.0f / 60.0f, {2.0f, 0.3f, -2.0f});

    GpuTexture target = device.createRenderTarget(kSize, kSize);
    CommandBuffer cmd = device.acquireCommandBuffer();
    if (renderer.begin(cmd, target.get(), kSize, kSize, {0.02f, 0.02f, 0.04f, 1.0f})) {
        renderer.setCamera(viewProj(), kEye);
        Lighting lighting = Lighting::unlit();
        lighting.skyAmbient = lighting.groundAmbient = glm::vec3(1.0f);
        renderer.setLighting(lighting);
        renderer.draw(floor, glm::mat4(1.0f));
        renderer.draw(wall, glm::translate(glm::mat4(1.0f), glm::vec3(2.0f, 1.5f, 0.0f)));
        const glm::mat4 invView = glm::inverse(glm::lookAt(kEye, kTarget, glm::vec3(0, 1, 0)));
        const glm::vec3 right(invView[0]), up(invView[1]);
        particles.add(smoke, kEye, right, up);
        particles.add(fire, kEye, right, up);
        particles.add(hidden, kEye, right, up);
        particles.flush(renderer);
        CHECK(particles.drawCalls() == 2); // Alpha smoke, then additive fire (+ the hidden fire)
        renderer.end();
    }
    REQUIRE(cmd.submitAndWait());
    const mge_test::Image image{kSize, kSize, device.downloadTexture(target, kSize, kSize)};
    auto pixel = [&](const glm::vec3& world) {
        const glm::vec4 clip = viewProj() * glm::vec4(world, 1.0f);
        const glm::vec2 ndc = glm::vec2(clip) / clip.w;
        const int x = int((ndc.x * 0.5f + 0.5f) * kSize);
        const int y = int((1.0f - (ndc.y * 0.5f + 0.5f)) * kSize);
        const std::uint8_t* p = &image.rgba[(std::size_t(y) * kSize + std::size_t(x)) * 4];
        return glm::ivec3(p[0], p[1], p[2]);
    };
    const glm::ivec3 flame = pixel({0.0f, 0.6f, 0.0f});
    CHECK(flame.r > 150);     // Bright, additive
    CHECK(flame.r > flame.b); // Warm
    const glm::ivec3 behindWall = pixel({2.0f, 0.8f, -2.0f});
    CHECK(behindWall.r < 120); // The wall (depth-tested particles stay hidden)
    const mge_test::GoldenResult result = mge_test::compareWithGolden("particles_fire_smoke_3d", image);
    CHECK_MESSAGE(result.passed, result.message);
}

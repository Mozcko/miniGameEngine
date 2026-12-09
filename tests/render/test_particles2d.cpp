// 2D particles (#213): drawParticles2D quads on the CPU and a burst rendered through Renderer2D
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/graphics/ParticleDraw.h>
#include <mge/graphics/Renderer2D.h>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    ParticleEmitter explosion2D() {
        ParticleEmitterDesc d = particles::explosion();
        d.seed = 42;
        d.burstCount = 120;
        ParticleEmitter e(d);
        for (int i = 0; i < 12; ++i) e.update(1.0f / 60.0f); // 0.2 s into the blast
        return e;
    }
} // namespace

TEST_CASE("drawParticles2D: one quad per visible particle, scaled and offset (#213)") {
    const ParticleEmitter e = explosion2D();
    REQUIRE(e.aliveCount() > 50);
    Batch2D batch;
    ParticleDraw2DOptions options;
    options.pixelsPerUnit = 10.0f;
    options.offset = {80.0f, 60.0f};
    drawParticles2D(batch, e, options);
    CHECK(batch.quadCount() <= e.aliveCount());
    CHECK(batch.quadCount() > e.aliveCount() / 2);
    // Quads are centred on the particles (pixel space)
    const Particle& p = e.particles()[0];
    const glm::vec2 expected = glm::vec2(p.position.x, p.position.y) * 10.0f + glm::vec2(80.0f, 60.0f);
    glm::vec2 lo(1e9f), hi(-1e9f);
    for (std::size_t i = 0; i < 6; ++i) {
        lo = glm::min(lo, glm::vec2(batch.vertices()[i].position));
        hi = glm::max(hi, glm::vec2(batch.vertices()[i].position));
    }
    CHECK(glm::distance((lo + hi) * 0.5f, expected) < 1e-3f);
    CHECK(hi.x - lo.x == doctest::Approx(e.sizeOf(p) * 10.0f));
}

TEST_CASE("Render: a 2D explosion burst (#213)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    Renderer2D ui(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    REQUIRE(ui.valid());
    const ParticleEmitter e = explosion2D();
    constexpr std::uint32_t kW = 160, kH = 120;
    GpuTexture target = device.createRenderTarget(kW, kH);
    CommandBuffer cmd = device.acquireCommandBuffer();
    {
        ColorTarget clear;
        clear.texture = target.get();
        clear.clearColor = {0.05f, 0.05f, 0.08f, 1.0f};
        RenderPass pass = cmd.beginRenderPass(clear);
    }
    ui.begin(kW, kH, 1);
    ParticleDraw2DOptions options;
    options.pixelsPerUnit = 12.0f;
    options.offset = {80.0f, 60.0f};
    drawParticles2D(ui, e, options);
    ui.flush(cmd, target.get());
    REQUIRE(cmd.submitAndWait());
    const mge_test::Image image{kW, kH, device.downloadTexture(target, kW, kH)};
    // Bright near the centre, background at the corner
    CHECK(int(image.rgba[(60 * kW + 80) * 4]) > 100);
    CHECK(int(image.rgba[0]) < 30);
    const mge_test::GoldenResult result = mge_test::compareWithGolden("particles_explosion_2d", image);
    CHECK_MESSAGE(result.passed, result.message);
}

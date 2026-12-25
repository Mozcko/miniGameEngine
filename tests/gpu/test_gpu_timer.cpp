#include "GpuTestContext.h"

#include <mge/core/Profiler.h>
#include <mge/gpu/CommandBuffer.h>
#include <mge/gpu/GpuTimer.h>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    constexpr std::uint32_t kSize = 512;

    void clearTarget(CommandBuffer& cmd, const GpuTexture& texture, float red) {
        ColorTarget target;
        target.texture = texture.get();
        target.clearColor = {red, 0.0f, 0.0f, 1.0f};
        cmd.beginRenderPass(target);
    }

    const Profiler::Entry* find(const Profiler& profiler, const std::string& name) {
        for (const Profiler::Entry& entry : profiler.entries()) {
            if (entry.name == name) return &entry;
        }
        return nullptr;
    }
} // namespace

TEST_CASE("GPU timer: a profiler line for each scope, nested ones included in the outer one (#530)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    const GpuTexture texture = device.createRenderTarget(kSize, kSize, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    REQUIRE(texture);
    Profiler profiler;
    GpuTimer timer(device);

    for (int frame = 0; frame < 2; frame++) {
        CAPTURE(frame);
        profiler.beginFrame();
        CommandBuffer cmd = device.acquireCommandBuffer();
        timer.beginFrame(cmd);
        {
            const GpuScope outer(cmd, "outer");
            clearTarget(cmd, texture, 0.2f);
            for (int i = 0; i < 3; i++) {
                const GpuScope inner(cmd, "inner");
                clearTarget(cmd, texture, 0.4f);
            }
        }
        if (frame == 0) {
            const GpuScope whole(cmd, "whole", GpuScope::Kind::Whole);
            const GpuScope hidden(cmd, "hidden");
            const GpuScope hiddenToo(cmd, "hidden", GpuScope::Kind::Whole);
            clearTarget(cmd, texture, 1.0f);
        }
        {
            const GpuScope outside(cmd, "same");
            const GpuScope inside(cmd, "same");
            clearTarget(cmd, texture, 1.0f);
        }
        clearTarget(cmd, texture, frame == 0 ? 0.0f : 1.0f); // Only in the frame
        timer.endFrame(cmd, profiler);
        CHECK_FALSE(cmd);
        profiler.endFrame();

        const auto calls = [&](const char* name) {
            const Profiler::Entry* entry = find(profiler, name);
            return entry ? int(entry->calls) : -1;
        };
        CHECK(calls("gpu.frame") == 1);
        CHECK(calls("gpu.outer") == 1);
        CHECK(calls("gpu.inner") == 3);
        CHECK(calls("gpu.whole") == (frame == 0 ? 1 : 0));
        CHECK(calls("gpu.same") == 2);
        CHECK(calls("gpu.hidden") == -1);
        const auto ms = [&](const char* name) { return find(profiler, name)->lastMs; };
        CHECK(ms("gpu.outer") >= ms("gpu.inner"));
        CHECK(ms("gpu.frame") * 1.001f >= ms("gpu.outer") + ms("gpu.whole") + ms("gpu.same"));
        CHECK(ms("gpu.frame") > 0.0f);

        // Every command buffer got to the GPU, the last one too
        const std::vector<std::uint8_t> pixels = device.downloadTexture(texture, kSize, kSize);
        REQUIRE(pixels.size() == std::size_t(kSize) * kSize * 4);
        CHECK(int(pixels[0]) == (frame == 0 ? 0 : 255));
    }
}

TEST_CASE("GPU timer: scopes left open and command buffers that move are fine (#530)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    const GpuTexture texture = device.createRenderTarget(16, 16, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    Profiler profiler;
    GpuTimer timer(device);

    profiler.beginFrame();
    CommandBuffer first = device.acquireCommandBuffer();
    timer.beginFrame(first);
    CommandBuffer cmd = std::move(first);
    const GpuScope nothing(first, "nothing"); // Of an empty command buffer
    {
        const GpuScope open(cmd, "open");
        clearTarget(cmd, texture, 1.0f);
        timer.endFrame(cmd, profiler);
    }
    profiler.endFrame();
    REQUIRE(find(profiler, "gpu.open"));
    CHECK(find(profiler, "gpu.open")->calls == 1);
    CHECK_FALSE(find(profiler, "gpu.nothing"));

    // Without a timer a scope is only a name for graphics debuggers
    CommandBuffer plain = device.acquireCommandBuffer();
    {
        const GpuScope scope(plain, "plain");
        clearTarget(plain, texture, 0.0f);
    }
    CHECK(plain.submitAndWait());
    CHECK_FALSE(find(profiler, "gpu.plain"));
}

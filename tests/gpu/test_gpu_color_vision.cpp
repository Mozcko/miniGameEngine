// The colour blindness filter (#535) does the same as applyColorVision
#include "GpuTestContext.h"

#include <mge/gpu/ColorVisionFilter.h>

#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <vector>

using namespace mge;
using mge_test::GpuTestContext;

TEST_CASE("GPU: the colour vision filter does the same as applyColorVision") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    const SDL_GPUTextureFormat format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    const ColorVisionFilter filter(device, format);
    REQUIRE(filter.valid());
    const GpuTexture source = device.createRenderTarget(4, 4, format);
    const GpuTexture target = device.createRenderTarget(4, 4, format);
    REQUIRE(source);
    REQUIRE(target);

    const glm::vec3 colors[] = {{0.8f, 0.36f, 0.2f}, {0.2f, 0.6f, 0.9f}, {1.0f, 1.0f, 1.0f}};
    const ColorVision visions[] = {{ColorDeficiency::Deutan, true},
                                   {ColorDeficiency::Protan, false, 0.6f},
                                   {ColorDeficiency::Tritan, true},
                                   {ColorDeficiency::Achromat, true},
                                   {}};
    for (const glm::vec3& color : colors)
        for (const ColorVision& vision : visions) {
            CommandBuffer cmd = device.acquireCommandBuffer();
            REQUIRE(cmd);
            {
                ColorTarget clear;
                clear.texture = source.get();
                clear.clearColor = glm::vec4(color, 1.0f);
                const RenderPass pass = cmd.beginRenderPass(clear);
            }
            filter.apply(cmd, source.get(), target.get(), vision);
            REQUIRE(cmd.submitAndWait());
            const std::vector<std::uint8_t> pixels = device.downloadTexture(target, 4, 4);
            REQUIRE(pixels.size() == 64);
            const glm::vec3 expected = applyColorVision(vision, color) * 255.0f;
            CAPTURE(int(vision.deficiency));
            for (int i = 0; i < 3; ++i)
                CHECK(std::abs(float(pixels[std::size_t(20 + i)]) - expected[i]) <= 2.0f);
            CHECK(pixels[23] == 255);
        }
}

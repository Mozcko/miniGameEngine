// The picture of a video on the GPU (#532)
#include "../gpu/GpuTestContext.h"

#include <doctest/doctest.h>
#include <mge/graphics/Renderer2D.h>
#include <mge/video/VideoTexture.h>

using namespace mge;
using mge_test::GpuTestContext;

TEST_CASE("VideoTexture: has the picture of the moment (#532)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    VideoPlayer video; // Without jobs: update() decodes
    VideoTexture screen;
    CHECK_FALSE(screen.update(device, video));
    REQUIRE(video.open(MGE_VIDEO_CLIP));
    const std::uint32_t width = std::uint32_t(video.info().width);
    const std::uint32_t height = std::uint32_t(video.info().height);
    Renderer2D ui(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    REQUIRE(ui.valid());
    const auto drawn = [&] {
        const GpuTexture target = device.createRenderTarget(width, height);
        CommandBuffer cmd = device.acquireCommandBuffer();
        ui.begin(width, height, 1.0f);
        ui.image(&screen.texture(), {0, 0}, {width, height});
        ui.flush(cmd, target.get());
        cmd.submitAndWait();
        return device.downloadTexture(target, width, height);
    };

    REQUIRE(video.update(0.0f));
    REQUIRE(screen.update(device, video));
    CHECK(screen.texture().width() == width);
    const std::vector<std::uint8_t> first = video.pixels();
    CHECK(drawn() == first);
    REQUIRE(video.update(0.5f));
    CHECK(drawn() == first); // Not uploaded yet
    REQUIRE(screen.update(device, video));
    CHECK(video.pixels() != first);
    CHECK(drawn() == video.pixels());
}

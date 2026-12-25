// InspectRenderer (#414): an inspected prop drawn over a finished frame keeps the frame's colour around it
// and is never clipped by scene geometry closer to the camera
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/graphics/InspectRenderer.h>
#include <mge/procgen/Primitives.h>

#include <glm/gtc/matrix_transform.hpp>

using namespace mge;
using mge_test::GpuTestContext;

TEST_CASE("Render: InspectRenderer draws the prop over the frame with cleared depth and a light rig (#414)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    constexpr std::uint32_t kSize = 96;
    constexpr SDL_GPUTextureFormat kFormat = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    MeshRenderer renderer(device, kFormat);
    REQUIRE(renderer.valid());
    const GpuMesh wall =
        device.uploadMesh(primitives::box(glm::vec3(10.0f, 10.0f, 0.1f), {0.1f, 0.5f, 0.1f, 1.0f}));
    const GpuMesh prop = device.uploadMesh(primitives::box(glm::vec3(0.3f), {0.8f, 0.8f, 0.8f, 1.0f}));

    GpuTexture target = device.createRenderTarget(kSize, kSize, kFormat);
    CommandBuffer cmd = device.acquireCommandBuffer();
    // The room: a wall 0.2 m in front of the camera fills the frame (unlit green)
    const glm::mat4 projection = glm::perspectiveRH_ZO(glm::radians(50.0f), 1.0f, 0.05f, 50.0f);
    REQUIRE(renderer.begin(cmd, target.get(), kSize, kSize, {0, 0, 0, 1}));
    renderer.setCamera(projection, glm::vec3(0.0f));
    renderer.setLighting(Lighting::unlit());
    renderer.draw(wall, glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, -0.2f)));
    renderer.end();

    // The inspected prop 1 m away: behind the wall in scene depth, drawn anyway
    InspectRenderer inspect(renderer);
    REQUIRE(inspect.begin(cmd, target.get(), kSize, kSize, glm::radians(40.0f)));
    const glm::mat4 model = glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, -1.0f)) *
                            glm::rotate(glm::mat4(1.0f), glm::radians(30.0f), glm::vec3(0, 1, 0));
    inspect.draw(prop, model);
    inspect.end();
    REQUIRE(cmd.submitAndWait());
    const mge_test::Image image{kSize, kSize, device.downloadTexture(target, kSize, kSize)};

    const std::uint8_t* corner = image.pixel(2, 2);
    CHECK(int(corner[1]) > int(corner[0]) + 40); // The room's green stays around the prop
    const std::uint8_t* centre = image.pixel(kSize / 2, kSize / 2);
    CHECK(std::abs(int(centre[0]) - int(centre[1])) < 30); // Grey prop, not the wall
    CHECK(int(centre[0]) > 60);                            // Lit by the key + fill

    const std::optional<glm::vec2> anchor = inspect.screenAnchor(glm::vec3(0.0f), model);
    REQUIRE(anchor);
    CHECK(anchor->x == doctest::Approx(kSize / 2.0f).epsilon(0.01));
    CHECK(anchor->y == doctest::Approx(kSize / 2.0f).epsilon(0.01));

    const mge_test::GoldenResult result = mge_test::compareWithGolden("inspect_overlay", image);
    if (!result.message.empty()) MESSAGE(result.message);
    CHECK(result.passed);
}

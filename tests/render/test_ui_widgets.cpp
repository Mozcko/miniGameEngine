// UI toolkit (#207): a sample menu built with mge::ui and drawn through drawUi + Renderer2D
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/graphics/Renderer2D.h>
#include <mge/graphics/UiDraw.h>
#include <mge/ui/Ui.h>

using namespace mge;
using mge_test::GpuTestContext;

TEST_CASE("Render: a pause menu built with the UI toolkit (#207)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    constexpr std::uint32_t kW = 320, kH = 240;

    ui::Context menu;
    menu.style().fontScale = 1.0f; // Small golden: the 8×8 font at 1×
    menu.style().padding = 6.0f;
    menu.style().framePadding = 3.0f;
    menu.style().spacing = 4.0f;
    menu.style().sliderWidth = 90.0f;
    float music = 0.7f;
    bool vsync = true;
    auto build = [&] {
        menu.beginPanel("pause", ui::Anchor::Center, {200, 0});
        ui::TextOptions title;
        title.align = ui::Align::Center;
        menu.label("PAUSED", title);
        menu.button("Resume");
        menu.button("Settings");
        menu.slider("Music", music, 0.0f, 1.0f, 0.1f);
        menu.toggle("VSync", vsync);
        menu.progressBar(0.4f, "HP 40/100", {0.85f, 0.25f, 0.2f, 1.0f});
        ui::TextOptions wrap;
        wrap.wrap = true;
        wrap.muted = true;
        menu.label("Progress is saved at every campfire you rest at.", wrap);
        menu.beginRow();
        menu.button("Quit");
        menu.button("Back");
        menu.endLayout();
        menu.endPanel();
    };
    ui::UiInput focusSecond;
    // Two frames: the auto-height panel is centred with its measured size; "Settings" focused
    menu.begin({kW, kH}, {});
    build();
    menu.end();
    focusSecond.navDown = true;
    menu.begin({kW, kH}, focusSecond);
    build();
    menu.end();
    menu.begin({kW, kH}, focusSecond);
    build();
    menu.end();

    Renderer2D renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    REQUIRE(renderer.valid());
    GpuTexture target = device.createRenderTarget(kW, kH);
    CommandBuffer cmd = device.acquireCommandBuffer();
    {
        ColorTarget clear;
        clear.texture = target.get();
        clear.clearColor = {0.25f, 0.35f, 0.3f, 1.0f}; // The "game" behind the menu
        RenderPass pass = cmd.beginRenderPass(clear);
    }
    renderer.begin(kW, kH, 1.0f);
    drawUi(renderer, menu.drawList());
    renderer.flush(cmd, target.get());
    REQUIRE(cmd.submitAndWait());
    const mge_test::Image image{kW, kH, device.downloadTexture(target, kW, kH)};

    // The panel is centred and opaque; the focus outline (yellow) is drawn
    const std::uint8_t* centre = &image.rgba[(std::size_t(kH / 2) * kW + kW / 2) * 4];
    CHECK(centre[2] < 160); // Not the green background
    bool yellow = false;
    for (std::size_t i = 0; i < image.rgba.size(); i += 4)
        yellow = yellow || (image.rgba[i] > 230 && image.rgba[i + 1] > 180 && image.rgba[i + 2] < 110);
    CHECK(yellow);
    const mge_test::GoldenResult golden = mge_test::compareWithGolden("ui_pause_menu", image);
    CHECK_MESSAGE(golden.passed, golden.message);
}

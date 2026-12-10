// UI toolkit (#207): a sample menu built with mge::ui and drawn through drawUi + Renderer2D
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/graphics/Renderer2D.h>
#include <mge/graphics/UiDraw.h>
#include <mge/ui/Ui.h>

#include <string>
#include <vector>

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

TEST_CASE("Render: inventory grid, rich text, text field, scroll list and a modal (#207)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    constexpr std::uint32_t kW = 360, kH = 240;
    // Item icons: flat colour squares
    std::vector<Texture2D> icons;
    for (const glm::vec4& c : {glm::vec4(0.9f, 0.2f, 0.25f, 1), glm::vec4(0.2f, 0.85f, 0.4f, 1),
                               glm::vec4(0.95f, 0.8f, 0.25f, 1)}) {
        std::vector<std::uint8_t> px(8 * 8 * 4);
        for (std::size_t i = 0; i < px.size(); i += 4) {
            px[i] = std::uint8_t(c.r * 255);
            px[i + 1] = std::uint8_t(c.g * 255);
            px[i + 2] = std::uint8_t(c.b * 255);
            px[i + 3] = 255;
        }
        icons.push_back(Texture2D::fromPixels(device, 8, 8, px.data()));
    }
    ui::Context ui;
    ui.style().fontScale = 1.0f;
    ui.style().padding = 5.0f;
    ui.style().framePadding = 3.0f;
    ui.style().spacing = 3.0f;
    ui.style().sliderWidth = 70.0f;
    std::string name = "Ash";
    auto build = [&] {
        ui.beginPanel("bag", ui::Rect{{8, 8}, {0, 0}}, ui::Axis::Row);
        ui.beginGrid("grid", 4, {22, 22});
        for (int i = 0; i < 12; ++i)
            ui.imageButton("s" + std::to_string(i), i % 4 == 3 ? nullptr : &icons[std::size_t(i % 3)],
                           {14, 14});
        ui.endGrid();
        ui.beginColumn(ui::Size::fixed(140));
        ui::TextOptions wrap;
        wrap.wrap = true;
        ui.richLabel("A {#ff5050}red{/} gem worth {b}40{/b} gold.", wrap);
        ui.textField("Name", name);
        ui.beginScroll("log", 40);
        for (int i = 0; i < 6; ++i) ui.label("Quest " + std::to_string(i + 1));
        ui.endScroll();
        ui.endLayout();
        ui.endPanel();
        ui.beginModal("save", "Saved!", 120);
        ui.button("OK");
        ui.endModal();
    };
    for (int i = 0; i < 2; ++i) {
        ui.begin({kW, kH}, {});
        build();
        ui.end();
    }
    Renderer2D renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    GpuTexture target = device.createRenderTarget(kW, kH);
    CommandBuffer cmd = device.acquireCommandBuffer();
    {
        ColorTarget clear;
        clear.texture = target.get();
        clear.clearColor = {0.25f, 0.35f, 0.3f, 1.0f};
        RenderPass pass = cmd.beginRenderPass(clear);
    }
    renderer.begin(kW, kH, 1.0f);
    drawUi(renderer, ui.drawList());
    renderer.flush(cmd, target.get());
    REQUIRE(cmd.submitAndWait());
    const mge_test::Image image{kW, kH, device.downloadTexture(target, kW, kH)};
    const mge_test::GoldenResult golden = mge_test::compareWithGolden("ui_inventory_modal", image);
    CHECK_MESSAGE(golden.passed, golden.message);
}

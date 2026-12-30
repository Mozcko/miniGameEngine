#pragma once

#include <mge/core/Module.h>
#include <mge/core/ColorVision.h>
#include <mge/gpu/ColorVisionFilter.h>
#include <mge/gpu/CommandBuffer.h>
#include <mge/gpu/GpuDevice.h>
#include <mge/gpu/GpuTimer.h>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

namespace mge {

    class PlatformModule;

    // What the game needs to draw the current frame
    struct GpuFrame {
        CommandBuffer* cmd = nullptr;        // Automatically submitted at the end of the frame
        SDL_GPUTexture* swapchain = nullptr; // The image presented to the window
        std::uint32_t width = 0;             // Actual swapchain size (changes on resize)
        std::uint32_t height = 0;
        // Display scale (SDL_GetWindowDisplayScale: DPI and user preference). For UI
        // (Renderer2D::begin); with the 8x8 font it is best rounded to an integer
        float displayScale = 1.0f;
        // Milliseconds this frame waited for the swapchain image (vsync or busy GPU): the rest of the
        // frame is CPU time. For the performance overlay (#43)
        float acquireMs = 0.0f;
    };

    // GPU module: creates the device (SDL3 GPU), claims the window from PlatformModule, and each frame
    // acquires a command buffer + swapchain image and submits them at frame end.
    // Add it AFTER PlatformModule: it initializes after (the window already exists) and shuts down before.
    class GpuModule : public Module {
    public:
        explicit GpuModule(GpuDeviceOptions options = {}) : m_options(options) {}

        const char* name() const override { return "Gpu"; }

        bool onInit(Application& app) override;
        void onFrameBegin(Application& app) override;
        void onFrameEnd(Application& app) override;
        void onShutdown(Application& app) override;

        // Valid between onInit and onShutdown
        GpuDevice& device() { return *m_device; }
        // nullptr if there is no image this frame (minimized window, or outside onUpdate/onRender)
        const GpuFrame* frame() const { return m_frame.swapchain ? &m_frame : nullptr; }
        SDL_GPUTextureFormat swapchainFormat() const;

        // Runtime vsync toggle (initial value comes from ApplicationConfig::vsync). Without vsync, uses
        // MAILBOX or IMMEDIATE if supported by the window (choosePresentMode); returns the resulting mode.
        // During a frame it waits for its end: a new mode replaces the images of the window, and the frame is
        // drawing into one
        SDL_GPUPresentMode setVsync(bool vsync);
        bool vsync() const { return m_vsync; }

        // Frame capture (#357): MGE_CAPTURE=<frame>[,<frame>…]:<dir> (see <mge/core/Inspect.h>). On a listed
        // frame the game renders into an offscreen copy of the swapchain (frame()->swapchain points at it),
        // which is then shown in the window and written as <dir>/frame_<n>.png + .json. MGE_CAPTURE_EXIT=1
        // stops after the last.
        bool capturing() const { return m_capturing; }

        // GPU times (#530): from the next frame on, each GpuScope is a "gpu.<name>" line of the profiler. The
        // frames take longer, see GpuTimer. MGE_GPU_TIMING=1 starts with it.
        void setTiming(bool timing) { m_timing = timing; }
        bool timing() const { return m_timing; }

        // Colour blindness (#535), from the next frame on: everything the game draws, with its UI, goes
        // through it. An option for the player (correct), or to check a game (simulate).
        // MGE_COLOR_VISION=deutan starts any game with it, see parseColorVision.
        void setColorVision(const ColorVision& vision) { m_colorVision = vision; }
        const ColorVision& colorVision() const { return m_colorVision; }

    private:
        bool setPresentMode(SDL_GPUPresentMode mode);
        // The one that belongs to the swapchain image: the game's, unless the frame is timed
        CommandBuffer& presentCmd() { return m_timer ? m_presentCmd : m_cmd; }
        void showOffscreen(); // In the window
        void finishCapture(Application& app);

        GpuDeviceOptions m_options;
        std::unique_ptr<GpuDevice> m_device;
        PlatformModule* m_platform = nullptr;
        CommandBuffer m_cmd;
        GpuFrame m_frame;
        bool m_vsync = true;
        std::optional<SDL_GPUPresentMode>
            m_nextPresentMode; // From setVsync, for the end of this frame (#639)
        // Capture
        std::vector<std::uint64_t> m_captureFrames;
        std::filesystem::path m_captureDir;
        bool m_captureExit = false;
        bool m_capturing = false;
        // GPU times
        bool m_timing = false;
        std::unique_ptr<GpuTimer> m_timer; // For this frame
        CommandBuffer m_presentCmd;
        ColorVision m_colorVision;
        bool m_filtering = false; // This frame
        std::unique_ptr<ColorVisionFilter> m_filter;
        GpuTexture m_filtered; // Only for captures: a swapchain image can't be read back
        std::uint32_t m_filteredWidth = 0, m_filteredHeight = 0;
        // What the game draws into on a captured, timed or filtered frame
        GpuTexture m_offscreen;
        std::uint32_t m_offscreenWidth = 0, m_offscreenHeight = 0;
        SDL_GPUTexture* m_realSwapchain = nullptr; // Null on the others
        std::uint64_t m_nextShaderPoll = 0;        // SDL_GetTicks() ms
    };
}

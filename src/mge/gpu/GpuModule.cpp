#include <mge/gpu/GpuModule.h>

#include <mge/core/Application.h>
#include <mge/Version.h>
#include <mge/core/Inspect.h>
#include <mge/core/Log.h>
#include <mge/gpu/FrameCapture.h>
#include <mge/gpu/Swapchain.h>
#include <mge/platform/PlatformModule.h>

#include <chrono>
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <string>

namespace mge {

    bool GpuModule::onInit(Application& app) {
        m_platform = app.getModule<PlatformModule>();
        if (!m_platform) {
            MGE_LOG_FATAL("Gpu", "GpuModule requires a PlatformModule added before it (the window)");
            return false;
        }
        // MGE_GPU_DEBUG=0/1 overrides the option (e.g. validation in a Release build)
        GpuDeviceOptions options = m_options;
        if (const char* debug = std::getenv("MGE_GPU_DEBUG")) options.debug = std::string(debug) != "0";
        m_device = GpuDevice::create(options);
        if (!m_device) return false;
        if (!SDL_ClaimWindowForGPUDevice(m_device->get(), m_platform->getWindow().getSDLWindow())) {
            MGE_LOG_FATAL("Gpu", "GPU failed to claim the window: ", SDL_GetError());
            m_device.reset();
            return false;
        }
        setVsync(app.getConfig().vsync);
        // Frame capture (#357)
        if (const char* env = std::getenv("MGE_CAPTURE"); env && *env) {
            if (const std::optional<CaptureRequest> request = parseCaptureRequest(env)) {
                m_captureFrames = request->frames;
                m_captureDir = request->dir;
                m_captureExit = envFlag("MGE_CAPTURE_EXIT");
                MGE_LOG_INFO("Gpu", "MGE_CAPTURE: ", m_captureFrames.size(), " frame(s) into ",
                             m_captureDir.string(), m_captureExit ? ", then exit" : "");
            } else {
                MGE_LOG_WARN("Gpu", "Invalid MGE_CAPTURE ('", env,
                             "'): use <frame>[,<frame>...]:<dir>; ignored");
            }
        }
        m_timing = envFlag("MGE_GPU_TIMING");
        if (m_timing)
            MGE_LOG_INFO("Gpu",
                         "MGE_GPU_TIMING: the profiler shows GPU times; the frame rate is lower than usual");
        if (const char* env = std::getenv("MGE_COLOR_VISION"); env && *env) {
            if (const std::optional<ColorVision> vision = parseColorVision(env))
                m_colorVision = *vision;
            else
                MGE_LOG_WARN("Gpu", "Invalid MGE_COLOR_VISION ('", env,
                             "'): use protan, deutan, tritan or achromat, or one with -correct; ignored");
        }
        // Inspection files (MGE_INSPECT, #360): driver, swapchain and live GPU resources
        app.addInspectSection("gpu", [this] {
            json::Value::Object gpu;
            if (!m_device) return json::Value(std::move(gpu));
            gpu["driver"] = std::string(m_device->driverName() ? m_device->driverName() : "");
            gpu["vsync"] = m_vsync;
            gpu["timing"] = m_timing;
            gpu["width"] = double(m_frame.width);
            gpu["height"] = double(m_frame.height);
            json::Value::Object resources;
            for (const auto& [kind, count] : m_device->tracker().countsByKind())
                resources[kind] = double(count);
            gpu["trackedResources"] = std::move(resources);
            gpu["trackedTotal"] = double(m_device->tracker().trackedCount());
            return json::Value(std::move(gpu));
        });
        if (m_device->shaderHotReload())
            MGE_LOG_INFO(
                "Gpu",
                "Shader hot reload on: saved .vert/.frag files are recompiled (MGE_SHADER_HOT_RELOAD=0 "
                "turns it off)");
        return true;
    }

    SDL_GPUPresentMode GpuModule::setVsync(bool vsync) {
        SDL_Window* window = m_platform->getWindow().getSDLWindow();
        const SDL_GPUPresentMode mode = choosePresentMode(vsync, [&](SDL_GPUPresentMode candidate) {
            return SDL_WindowSupportsGPUPresentMode(m_device->get(), window, candidate);
        });
        if (!vsync && mode == SDL_GPU_PRESENTMODE_VSYNC)
            MGE_LOG_WARN("Gpu", "Window does not support disabling vsync: keeping it enabled");
        if (m_frame.cmd)
            m_nextPresentMode = mode;
        else if (!setPresentMode(mode))
            return mode;
        m_vsync = mode == SDL_GPU_PRESENTMODE_VSYNC;
        return mode;
    }

    bool GpuModule::setPresentMode(SDL_GPUPresentMode mode) {
        if (!SDL_SetGPUSwapchainParameters(m_device->get(), m_platform->getWindow().getSDLWindow(),
                                           SDL_GPU_SWAPCHAINCOMPOSITION_SDR, mode)) {
            MGE_LOG_ERROR("Gpu", "Failed to change present mode: ", SDL_GetError());
            return false;
        }
        MGE_LOG_INFO("Gpu", "Present mode: ", presentModeName(mode));
        return true;
    }

    void GpuModule::onFrameBegin(Application& app) {
        // Shader hot reload (#361): poll the shader files twice a second, before any pipeline is bound
        if (m_device->shaderHotReload() && SDL_GetTicks() >= m_nextShaderPoll) {
            m_nextShaderPoll = SDL_GetTicks() + 500;
            m_device->reloadChangedShaders();
        }
        m_frame = {};
        m_realSwapchain = nullptr;
        if (m_timing != (m_timer != nullptr))
            m_timer = m_timing ? std::make_unique<GpuTimer>(*m_device) : nullptr;
        presentCmd() = m_device->acquireCommandBuffer();
        if (!presentCmd()) return;
        SDL_GPUTexture* swapchain = nullptr;
        std::uint32_t width = 0, height = 0;
        const auto waitStart = std::chrono::steady_clock::now();
        if (!SDL_WaitAndAcquireGPUSwapchainTexture(presentCmd().get(), m_platform->getWindow().getSDLWindow(),
                                                   &swapchain, &width, &height)) {
            MGE_LOG_ERROR("Gpu", "Failed to acquire swapchain texture: ", SDL_GetError());
            return;
        }
        const float acquireMs =
            std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - waitStart).count();
        // swapchain == nullptr is normal (minimized window): skip the frame without error
        const float scale = SDL_GetWindowDisplayScale(m_platform->getWindow().getSDLWindow());
        m_frame = {&m_cmd, swapchain, width, height, scale > 0.0f ? scale : 1.0f, acquireMs};
        if (swapchain) app.setViewport({width, height}); // Cameras (CameraSystem) follow the actual size

        // On some frames the game draws into an offscreen texture: swapchain images can't be read back for a
        // capture, sampled by a filter, nor used by the several command buffers of a timed frame
        m_capturing = false;
        const bool capture =
            std::binary_search(m_captureFrames.begin(), m_captureFrames.end(), app.getFrameCount() + 1);
        m_filtering = false;
        if (swapchain && m_colorVision.active() && !m_filter)
            m_filter = std::make_unique<ColorVisionFilter>(*m_device, swapchainFormat());
        const bool filter = m_colorVision.active() && m_filter && m_filter->valid();
        if (swapchain && (capture || filter || m_timer)) {
            if (!m_offscreen || m_offscreenWidth != width || m_offscreenHeight != height) {
                m_offscreen = m_device->createRenderTarget(width, height, swapchainFormat());
                m_offscreenWidth = width;
                m_offscreenHeight = height;
            }
            if (m_offscreen) {
                m_realSwapchain = swapchain;
                m_frame.swapchain = m_offscreen.get();
                m_capturing = capture;
                m_filtering = filter;
            }
        }
        m_device->setWindowTarget(m_frame.swapchain); // Also the offscreen one: a capture shows the same
        if (m_timer) {
            if (m_realSwapchain) m_cmd = m_device->acquireCommandBuffer();
            if (m_cmd) {
                m_timer->beginFrame(m_cmd);
            } else {
                m_frame = {};
            }
        }
    }

    void GpuModule::onFrameEnd(Application& app) {
        if (m_timer && m_frame.cmd) m_timer->endFrame(m_cmd, app.profiler());
        if (m_realSwapchain) showOffscreen();
        if (m_capturing) {
            finishCapture(app);
        } else {
            presentCmd().submit();
        }
        m_frame = {};
        if (m_nextPresentMode) {
            setPresentMode(*m_nextPresentMode);
            m_nextPresentMode.reset();
        }
    }

    void GpuModule::showOffscreen() {
        SDL_GPUTexture* image = m_offscreen.get();
        if (m_filtering && !m_capturing) {
            m_filter->apply(presentCmd(), image, m_realSwapchain, m_colorVision);
            return;
        }
        if (m_filtering) {
            if (!m_filtered || m_filteredWidth != m_offscreenWidth || m_filteredHeight != m_offscreenHeight) {
                m_filtered =
                    m_device->createRenderTarget(m_offscreenWidth, m_offscreenHeight, swapchainFormat());
                m_filteredWidth = m_offscreenWidth;
                m_filteredHeight = m_offscreenHeight;
            }
            m_filter->apply(presentCmd(), image, m_filtered.get(), m_colorVision);
            if (m_filtered) image = m_filtered.get();
        }
        SDL_GPUBlitInfo blit{};
        blit.source.texture = image;
        blit.source.w = m_offscreenWidth;
        blit.source.h = m_offscreenHeight;
        blit.destination.texture = m_realSwapchain;
        blit.destination.w = m_offscreenWidth;
        blit.destination.h = m_offscreenHeight;
        blit.load_op = SDL_GPU_LOADOP_DONT_CARE;
        blit.filter = SDL_GPU_FILTER_NEAREST;
        SDL_BlitGPUTexture(presentCmd().get(), &blit);
    }

    void GpuModule::finishCapture(Application& app) {
        m_capturing = false;
        presentCmd().submitAndWait();

        const std::uint64_t frame = app.getFrameCount() + 1;
        const std::string stem = "frame_" + std::to_string(frame);
        std::error_code error;
        std::filesystem::create_directories(m_captureDir, error);
        const Image image = downloadImage(*m_device, m_filtering ? m_filtered : m_offscreen, m_offscreenWidth,
                                          m_offscreenHeight, swapchainFormat());
        if (image.empty() || !writePng(image, m_captureDir / (stem + ".png"), PngCompression::Deflate)) {
            MGE_LOG_ERROR("Gpu", "MGE_CAPTURE: could not write ", (m_captureDir / (stem + ".png")).string());
        } else {
            json::Value::Object info;
            info["frame"] = double(frame);
            info["image"] = stem + ".png";
            info["width"] = double(m_offscreenWidth);
            info["height"] = double(m_offscreenHeight);
            info["time"] = app.time().elapsed();
            info["fixedDelta"] = double(app.time().fixedDelta());
            info["deterministic"] = envFlag("MGE_DETERMINISTIC");
            const char* seed = std::getenv("MGE_SEED");
            info["seed"] = seed ? json::Value(std::string(seed)) : json::Value();
            info["engineVersion"] = std::string(kVersionString);
            info["driver"] = std::string(m_device->driverName() ? m_device->driverName() : "");
            json::Value::Object sections; // Render stats and anything else the game registered (#360)
            for (const auto& [name, section] : app.inspectSections()) sections[name] = section();
            info["sections"] = std::move(sections);
            std::ofstream(m_captureDir / (stem + ".json"), std::ios::binary) << json::write(info, 2) << '\n';
            MGE_LOG_INFO("Gpu", "Captured ", (m_captureDir / (stem + ".png")).string());
        }
        if (m_captureExit && frame >= m_captureFrames.back()) app.requestStop();
    }

    void GpuModule::onShutdown(Application& /*app*/) {
        m_cmd.cancel();
        m_presentCmd.cancel();
        m_frame = {};
        m_timer.reset();
        if (m_device) {
            m_device->waitIdle();
            m_offscreen = {};
            m_filtered = {};
            m_filter.reset();
            m_device->tracker().releaseAll();
            SDL_ReleaseWindowFromGPUDevice(m_device->get(), m_platform->getWindow().getSDLWindow());
            m_device.reset();
        }
    }

    SDL_GPUTextureFormat GpuModule::swapchainFormat() const {
        return SDL_GetGPUSwapchainTextureFormat(m_device->get(), m_platform->getWindow().getSDLWindow());
    }
}

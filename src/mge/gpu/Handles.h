#pragma once

#include <SDL3/SDL_gpu.h>

#include <memory>
#include <utility>

namespace mge {

    // Uniquely owned GPU resource: releases itself (using the device that created it) and is non-copyable,
    // preventing double frees. Move-only. Must be destroyed before its GpuDevice.
    template <typename T, void (*Release)(SDL_GPUDevice*, T*)> class GpuHandle {
    public:
        GpuHandle() = default;
        GpuHandle(SDL_GPUDevice* device, T* handle) : m_device(device), m_handle(handle) {}
        ~GpuHandle() { reset(); }

        GpuHandle(const GpuHandle&) = delete;
        GpuHandle& operator=(const GpuHandle&) = delete;
        GpuHandle(GpuHandle&& other) noexcept
            : m_device(std::exchange(other.m_device, nullptr)),
              m_handle(std::exchange(other.m_handle, nullptr)) {}
        GpuHandle& operator=(GpuHandle&& other) noexcept {
            if (this != &other) {
                reset();
                m_device = std::exchange(other.m_device, nullptr);
                m_handle = std::exchange(other.m_handle, nullptr);
            }
            return *this;
        }

        // Releases immediately (SDL waits until the GPU is done using it before actually freeing it)
        void reset() {
            if (m_handle) Release(m_device, m_handle);
            m_handle = nullptr;
            m_device = nullptr;
        }

        T* get() const { return m_handle; }
        explicit operator bool() const { return m_handle != nullptr; }

    private:
        SDL_GPUDevice* m_device = nullptr;
        T* m_handle = nullptr;
    };

    using GpuBuffer = GpuHandle<SDL_GPUBuffer, SDL_ReleaseGPUBuffer>;
    using GpuTransferBuffer = GpuHandle<SDL_GPUTransferBuffer, SDL_ReleaseGPUTransferBuffer>;
    using GpuTexture = GpuHandle<SDL_GPUTexture, SDL_ReleaseGPUTexture>;
    using GpuSampler = GpuHandle<SDL_GPUSampler, SDL_ReleaseGPUSampler>;
    using GpuShader = GpuHandle<SDL_GPUShader, SDL_ReleaseGPUShader>;
    using GpuComputePipeline = GpuHandle<SDL_GPUComputePipeline, SDL_ReleaseGPUComputePipeline>;

    // The SDL pipeline behind a GpuGraphicsPipeline. Shader hot reload (#361) swaps `pipeline` in place, so
    // every owner draws with the new code at its next bind without being told.
    struct GpuPipelineSlot {
        SDL_GPUDevice* device = nullptr;
        SDL_GPUGraphicsPipeline* pipeline = nullptr;
    };

    // Uniquely owned graphics pipeline, like GpuHandle (move-only, release before the device). Call get() at
    // bind time rather than caching the raw pointer: hot reload may replace it between frames.
    class GpuGraphicsPipeline {
    public:
        GpuGraphicsPipeline() = default;
        GpuGraphicsPipeline(SDL_GPUDevice* device, SDL_GPUGraphicsPipeline* pipeline) {
            if (pipeline) m_slot = std::make_shared<GpuPipelineSlot>(GpuPipelineSlot{device, pipeline});
        }
        ~GpuGraphicsPipeline() { reset(); }

        GpuGraphicsPipeline(const GpuGraphicsPipeline&) = delete;
        GpuGraphicsPipeline& operator=(const GpuGraphicsPipeline&) = delete;
        GpuGraphicsPipeline(GpuGraphicsPipeline&& other) noexcept = default;
        GpuGraphicsPipeline& operator=(GpuGraphicsPipeline&& other) noexcept {
            if (this != &other) {
                reset();
                m_slot = std::move(other.m_slot);
            }
            return *this;
        }

        void reset() {
            if (m_slot && m_slot->pipeline) SDL_ReleaseGPUGraphicsPipeline(m_slot->device, m_slot->pipeline);
            if (m_slot) m_slot->pipeline = nullptr;
            m_slot.reset();
        }

        SDL_GPUGraphicsPipeline* get() const { return m_slot ? m_slot->pipeline : nullptr; }
        explicit operator bool() const { return get() != nullptr; }
        // For GpuDevice's shader hot reload: the registry keeps a weak reference to the slot
        const std::shared_ptr<GpuPipelineSlot>& slot() const { return m_slot; }

    private:
        std::shared_ptr<GpuPipelineSlot> m_slot;
    };
}

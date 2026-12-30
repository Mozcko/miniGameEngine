#pragma once

#include <mge/gpu/CommandBuffer.h>
#include <mge/gpu/GpuMesh.h>
#include <mge/gpu/GpuResourceTracker.h>
#include <mge/gpu/Handles.h>
#include <mge/gpu/Pipeline.h>
#include <mge/gpu/Shader.h>
#include <mge/procgen/MeshData.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace mge {

    struct GpuDeviceOptions {
#ifdef MGE_GPU_DEBUG_DEFAULT
        bool debug = true; // Validation layers (if installed): API usage errors logged
#else
        bool debug = false;
#endif
        const char* driver = nullptr; // nullptr = best available ("vulkan", "metal", "direct3d12")
    };

    // What GpuDevice::reloadChangedShaders did (#361)
    struct ShaderReloadResult {
        int compiled = 0;  // Changed shader files recompiled successfully
        int failed = 0;    // Changed files that did not compile (their pipelines keep the previous code)
        int pipelines = 0; // Pipelines rebuilt with the new code
    };

    // Owner of SDL_GPUDevice and resource factory. All resources it creates must be destroyed before
    // the device. Requires the SDL video subsystem to be initialized (to load Vulkan).
    class GpuDevice {
    public:
        // nullptr if no compatible GPU is available (reason is logged)
        static std::unique_ptr<GpuDevice> create(const GpuDeviceOptions& options = {});
        ~GpuDevice();
        GpuDevice(const GpuDevice&) = delete;
        GpuDevice& operator=(const GpuDevice&) = delete;

        SDL_GPUDevice* get() const { return m_device; }
        const char* driverName() const; // "vulkan", "metal", "direct3d12"
        // What some phones can't do (the rest of the engine then does without): depth outside of near and far
        // is cut instead of clamped, and there is neither anisotropic filtering nor GpuScene
        bool fullFeatures() const { return m_fullFeatures; }
        // Depth format chosen when creating the device (chooseDepthFormat: D32/D24/D16)
        SDL_GPUTextureFormat depthFormat() const { return m_depthFormat; }

        // What GpuModule gives the game to draw the window into, for this frame. Shaders can't read it, nor
        // can it be copied from; those that need that have to draw into a texture of their own first
        void setWindowTarget(const SDL_GPUTexture* target) { m_windowTarget = target; }
        bool isWindowTarget(const SDL_GPUTexture* texture) const {
            return texture && texture == m_windowTarget;
        }
        // Whether shaders can read what createDepthTarget(…, true) gives
        bool canSampleDepth() const;

        // --- Resources ---
        GpuBuffer createBuffer(SDL_GPUBufferUsageFlags usage, std::uint32_t size);
        GpuTransferBuffer createTransferBuffer(SDL_GPUTransferBufferUsage usage, std::uint32_t size);
        // How many it has created. It shouldn't grow every frame: the driver allocates memory for each (#641)
        std::uint64_t transferBuffersCreated() const { return m_transferBuffersCreated; }
        GpuTexture createTexture(const SDL_GPUTextureCreateInfo& info);
        // 2D texture that can be rendered to and then read back (or sampled)
        GpuTexture createRenderTarget(std::uint32_t width, std::uint32_t height,
                                      SDL_GPUTextureFormat format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
        // Depth buffer (depthFormat()) for a render pass of the given size
        GpuTexture createDepthTarget(std::uint32_t width, std::uint32_t height);
        // sampled: also readable from shaders (post-processing, #366) when the depth format allows it
        GpuTexture createDepthTarget(std::uint32_t width, std::uint32_t height, bool sampled);
        GpuSampler createSampler(const SDL_GPUSamplerCreateInfo& info);
        GpuShader createShader(const SDL_GPUShaderCreateInfo& info);
        // Embedded vertex or fragment shader (mge_add_shaders), with the resources it uses
        GpuShader createShader(const ShaderCode& code, const ShaderResources& resources = {});
        GpuGraphicsPipeline createGraphicsPipeline(const SDL_GPUGraphicsPipelineCreateInfo& info);
        GpuGraphicsPipeline createGraphicsPipeline(const GraphicsPipelineDesc& desc);
        GpuComputePipeline createComputePipeline(const SDL_GPUComputePipelineCreateInfo& info);
        GpuComputePipeline createComputePipeline(const ComputePipelineDesc& desc);

        // --- Work ---
        CommandBuffer acquireCommandBuffer();
        // Copies bytes from the CPU to a GPU buffer (using its own command buffer, without waiting)
        // cycle = true for buffers rewritten every frame (SDL avoids overwriting data the GPU is still
        // using); their staging memory is kept and used again (#641)
        bool uploadToBuffer(const GpuBuffer& buffer, const void* data, std::uint32_t size,
                            bool cycle = false);
        // Updates a [offset, offset + size) range of a GPU buffer via a copy pass.
        // cycle = true only applies when overwriting from offset == 0.
        bool updateBuffer(const GpuBuffer& buffer, const void* data, std::uint32_t size,
                          std::uint32_t offset = 0, bool cycle = false);
        // Copies RGBA8 pixels from the CPU to a texture region (rows in texture order)
        bool uploadToTexture(const GpuTexture& texture, std::uint32_t x, std::uint32_t y, std::uint32_t width,
                             std::uint32_t height, const void* rgba);
        // The same for any format and layer: size bytes, tightly packed (#525)
        bool uploadTextureRegion(const GpuTexture& texture, const glm::uvec2& position,
                                 const glm::uvec2& extent, const void* data, std::size_t size,
                                 std::uint32_t layer = 0, std::uint32_t mipLevel = 0);
        // Copies a whole mip level of one layer (a cubemap face, an array slice) from tightly packed pixels
        // of bytesPerPixel bytes each, e.g. 16 for RGBA32_FLOAT (#364)
        bool uploadTextureLayer(const GpuTexture& texture, std::uint32_t width, std::uint32_t height,
                                const void* data, std::uint32_t bytesPerPixel, std::uint32_t layer = 0,
                                std::uint32_t mipLevel = 0);
        // One mip level from raw bytes in the texture's format, tightly packed (e.g. BC7 / ASTC blocks, #385)
        // Fills mip levels 1.. of a texture from level 0 (needs SAMPLER | COLOR_TARGET usage, #407)
        bool generateMipmaps(const GpuTexture& texture);
        bool uploadTextureLevel(const GpuTexture& texture, std::uint32_t mipLevel, std::uint32_t width,
                                std::uint32_t height, const void* data, std::size_t size,
                                std::uint32_t layer = 0);
        // Whether textures of `format` can be created and sampled as 2D textures on this device
        bool supportsSampledFormat(SDL_GPUTextureFormat format) const;
        // Uploads a MeshData (interleaved vertices + indices). Empty mesh → empty GpuMesh
        GpuMesh uploadMesh(const MeshData& mesh);
        // Mesh + skinning attributes (one joints/weights entry per vertex; weights are normalised) (#201)
        // Only the slot-1 skinning buffer (for a mesh uploaded separately). Empty buffer on mismatched sizes
        GpuBuffer uploadSkinAttributes(const std::vector<glm::u16vec4>& joints,
                                       const std::vector<glm::vec4>& weights);
        GpuSkinnedMesh uploadSkinnedMesh(const MeshData& mesh, const std::vector<glm::u16vec4>& joints,
                                         const std::vector<glm::vec4>& weights);
        // Several meshes in one vertex buffer and one index buffer (#448): result[i] is sources[i] as a range
        // of the shared buffers (GpuMesh::shared). With joints and weights on every source (one per
        // vertex), the skin attributes go in one shared skin buffer too (GpuMesh::skinBuffer()). Sources
        // without indices give empty meshes. Fewer GPU allocations (each may hold a file descriptor, #447)
        // and fewer binds. All empty on failure, or when the data doesn't fit 32-bit offsets.
        struct MeshSource {
            const MeshData* mesh = nullptr;
            const std::vector<glm::u16vec4>* joints = nullptr;
            const std::vector<glm::vec4>* weights = nullptr;
        };
        std::vector<GpuMesh> uploadMeshesPacked(const std::vector<MeshSource>& sources);
        // Reads an RGBA8 texture back to the CPU (blocks until the GPU finishes). For tests and screenshots.
        std::vector<std::uint8_t> downloadTexture(const GpuTexture& texture, std::uint32_t width,
                                                  std::uint32_t height);
        // Any format: one layer (cubemap face) and mip level of width × height pixels of bytesPerPixel bytes
        std::vector<std::uint8_t> downloadTexture(const GpuTexture& texture, std::uint32_t width,
                                                  std::uint32_t height, std::uint32_t bytesPerPixel,
                                                  std::uint32_t layer = 0, std::uint32_t mipLevel = 0);
        // Reads bytes from a GPU buffer back to the CPU (blocks until the GPU finishes). For tests and
        // tools.
        std::vector<std::uint8_t> downloadBuffer(const GpuBuffer& buffer, std::size_t size);
        void waitIdle();

        // --- Shader hot reload (#361) ---
        // On in MGE_SHADER_HOT_RELOAD builds with a SPIR-V driver, unless MGE_SHADER_HOT_RELOAD=0 at runtime.
        // Pipelines made with createGraphicsPipeline(GraphicsPipelineDesc) from shaders that carry a source
        // path (ShaderCode::sourcePath) are tracked; GpuModule calls reloadChangedShaders every 0.5 s.
        bool shaderHotReload() const { return m_hotReload != nullptr; }
        // Recompiles tracked shader files whose source (or a file in their include directories) changed since
        // the last call and swaps the new pipelines in (GpuGraphicsPipeline::get() returns them). Compile
        // errors are logged with file:line and the old pipeline stays.
        ShaderReloadResult reloadChangedShaders();
        std::size_t hotReloadPipelineCount() const; // Live tracked pipelines

        // GPU resource tracker (for bindings and preventing hangs on shutdown)
        GpuResourceTracker& tracker() { return m_tracker; }
        const GpuResourceTracker& tracker() const { return m_tracker; }

    private:
        explicit GpuDevice(SDL_GPUDevice* device);
        SDL_GPUGraphicsPipeline* createRawPipeline(const GraphicsPipelineDesc& desc, SDL_GPUShader* vertex,
                                                   SDL_GPUShader* fragment);
        SDL_GPUShader* createRawShader(const std::uint8_t* code, std::size_t size, ShaderStage stage,
                                       const ShaderResources& resources);

        struct HotReloadState;
        std::unique_ptr<HotReloadState> m_hotReload;

        // Staging memory of the buffers rewritten every frame, by size: 4 KiB, 8 KiB … 16 MiB (#641)
        static constexpr std::uint32_t kSmallestStaging = 4096;
        SDL_GPUTransferBuffer* frameStaging(std::uint32_t size); // Null: too big, or no memory
        std::array<GpuTransferBuffer, 13> m_frameStaging;
        std::mutex m_frameStagingMutex;
        std::atomic<std::uint64_t> m_transferBuffersCreated{0};

        SDL_GPUDevice* m_device = nullptr;
        const SDL_GPUTexture* m_windowTarget = nullptr;
        SDL_GPUTextureFormat m_depthFormat = SDL_GPU_TEXTUREFORMAT_D16_UNORM;
        bool m_fullFeatures = true;
        GpuResourceTracker m_tracker;
    };
}

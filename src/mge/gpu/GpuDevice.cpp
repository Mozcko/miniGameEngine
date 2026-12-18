#include <mge/gpu/GpuDevice.h>

#include <mge/core/Log.h>
#include <mge/gpu/Swapchain.h>

#include <algorithm>
#include <cstring>
#include <limits>

namespace mge {

    namespace {
        template <typename Handle, typename T> Handle wrap(SDL_GPUDevice* device, T* raw, const char* what) {
            if (!raw) MGE_LOG_ERROR("Gpu", "Failed to create ", what, ": ", SDL_GetError());
            return Handle(device, raw);
        }
    }

    std::unique_ptr<GpuDevice> GpuDevice::create(const GpuDeviceOptions& options) {
        SDL_GPUShaderFormat formats = SDL_GPU_SHADERFORMAT_SPIRV;
#ifdef MGE_SHADERS_MSL
        formats |= SDL_GPU_SHADERFORMAT_MSL;
#endif
        SDL_GPUDevice* device = SDL_CreateGPUDevice(formats, options.debug, options.driver);
        if (!device) {
            MGE_LOG_ERROR("Gpu", "No compatible GPU found (SDL GPU): ", SDL_GetError());
            return nullptr;
        }
        auto result = std::unique_ptr<GpuDevice>(new GpuDevice(device));
        result->m_depthFormat = chooseDepthFormat([device](SDL_GPUTextureFormat format) {
            return SDL_GPUTextureSupportsFormat(device, format, SDL_GPU_TEXTURETYPE_2D,
                                                SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET);
        });

        // Which GPU and driver were selected (properties are optional depending on the backend)
        const SDL_PropertiesID props = SDL_GetGPUDeviceProperties(device);
        const char* name = SDL_GetStringProperty(props, SDL_PROP_GPU_DEVICE_NAME_STRING, "?");
        const char* driver = SDL_GetStringProperty(props, SDL_PROP_GPU_DEVICE_DRIVER_NAME_STRING, "?");
        const char* version = SDL_GetStringProperty(props, SDL_PROP_GPU_DEVICE_DRIVER_INFO_STRING, nullptr);
        if (!version) version = SDL_GetStringProperty(props, SDL_PROP_GPU_DEVICE_DRIVER_VERSION_STRING, "?");
        MGE_LOG_INFO("Gpu", "Device ", SDL_GetGPUDeviceDriver(device), ": ", name, " (", driver, " ", version,
                     "), depth ",
                     result->m_depthFormat == SDL_GPU_TEXTUREFORMAT_D32_FLOAT   ? "D32"
                     : result->m_depthFormat == SDL_GPU_TEXTUREFORMAT_D24_UNORM ? "D24"
                                                                                : "D16",
                     options.debug ? ", debug mode (validation if layers are installed)" : "");
        return result;
    }

    GpuDevice::~GpuDevice() {
        if (m_device) {
            SDL_WaitForGPUIdle(m_device);
            SDL_DestroyGPUDevice(m_device);
        }
    }

    const char* GpuDevice::driverName() const {
        return SDL_GetGPUDeviceDriver(m_device);
    }

    GpuBuffer GpuDevice::createBuffer(SDL_GPUBufferUsageFlags usage, std::uint32_t size) {
        SDL_GPUBufferCreateInfo info{};
        info.usage = usage;
        info.size = size;
        return wrap<GpuBuffer>(m_device, SDL_CreateGPUBuffer(m_device, &info), "buffer");
    }

    GpuTransferBuffer GpuDevice::createTransferBuffer(SDL_GPUTransferBufferUsage usage, std::uint32_t size) {
        SDL_GPUTransferBufferCreateInfo info{};
        info.usage = usage;
        info.size = size;
        return wrap<GpuTransferBuffer>(m_device, SDL_CreateGPUTransferBuffer(m_device, &info),
                                       "transfer buffer");
    }

    GpuTexture GpuDevice::createTexture(const SDL_GPUTextureCreateInfo& info) {
        return wrap<GpuTexture>(m_device, SDL_CreateGPUTexture(m_device, &info), "texture");
    }

    GpuTexture GpuDevice::createRenderTarget(std::uint32_t width, std::uint32_t height,
                                             SDL_GPUTextureFormat format) {
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = format;
        info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        info.width = width;
        info.height = height;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        info.sample_count = SDL_GPU_SAMPLECOUNT_1;
        return createTexture(info);
    }

    GpuTexture GpuDevice::createDepthTarget(std::uint32_t width, std::uint32_t height) {
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = m_depthFormat;
        info.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
        info.width = width;
        info.height = height;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        info.sample_count = SDL_GPU_SAMPLECOUNT_1;
        return createTexture(info);
    }

    GpuSampler GpuDevice::createSampler(const SDL_GPUSamplerCreateInfo& info) {
        return wrap<GpuSampler>(m_device, SDL_CreateGPUSampler(m_device, &info), "sampler");
    }

    GpuShader GpuDevice::createShader(const SDL_GPUShaderCreateInfo& info) {
        return wrap<GpuShader>(m_device, SDL_CreateGPUShader(m_device, &info), "shader");
    }

    GpuShader GpuDevice::createShader(const ShaderCode& code, const ShaderResources& resources) {
        if (code.stage == ShaderStage::Compute) {
            MGE_LOG_ERROR("Gpu", "createShader: compute shaders belong in createComputePipeline");
            return {};
        }
        const SDL_GPUShaderFormat supported = SDL_GetGPUShaderFormats(m_device);
        SDL_GPUShaderCreateInfo info{};
        if ((supported & SDL_GPU_SHADERFORMAT_SPIRV) && code.code && code.size > 0) {
            info.code = code.code;
            info.code_size = code.size;
            info.entrypoint = "main";
            info.format = SDL_GPU_SHADERFORMAT_SPIRV;
        } else if ((supported & SDL_GPU_SHADERFORMAT_MSL) && code.mslCode && code.mslSize > 0) {
            info.code = code.mslCode;
            info.code_size = code.mslSize;
            info.entrypoint = "main0";
            info.format = SDL_GPU_SHADERFORMAT_MSL;
        } else {
            MGE_LOG_ERROR("Gpu", "createShader: no compatible shader bytecode for driver '", driverName(),
                          "'");
            return {};
        }
        info.stage =
            code.stage == ShaderStage::Vertex ? SDL_GPU_SHADERSTAGE_VERTEX : SDL_GPU_SHADERSTAGE_FRAGMENT;
        info.num_samplers = resources.samplers;
        info.num_storage_textures = resources.storageTextures;
        info.num_storage_buffers = resources.storageBuffers;
        info.num_uniform_buffers = resources.uniformBuffers;
        return createShader(info);
    }

    GpuGraphicsPipeline GpuDevice::createGraphicsPipeline(const GraphicsPipelineDesc& desc) {
        if (!desc.vertexShader || !desc.fragmentShader || !*desc.vertexShader || !*desc.fragmentShader) {
            MGE_LOG_ERROR("Gpu", "createGraphicsPipeline: missing shaders");
            return {};
        }
        SDL_GPUColorTargetDescription color{};
        color.format = desc.colorFormat;
        if (desc.blend != BlendMode::None) {
            SDL_GPUColorTargetBlendState& blend = color.blend_state;
            blend.enable_blend = true;
            blend.color_blend_op = SDL_GPU_BLENDOP_ADD;
            blend.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
            blend.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
            blend.dst_color_blendfactor = desc.blend == BlendMode::Alpha
                                              ? SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA
                                              : SDL_GPU_BLENDFACTOR_ONE;
            blend.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
            blend.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        }

        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = desc.vertexShader->get();
        info.fragment_shader = desc.fragmentShader->get();
        info.primitive_type = desc.primitive;
        info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        info.rasterizer_state.cull_mode = desc.cullMode;
        info.rasterizer_state.front_face = desc.frontFace;
        if (desc.colorFormat != SDL_GPU_TEXTUREFORMAT_INVALID) {
            info.target_info.color_target_descriptions = &color;
            info.target_info.num_color_targets = 1;
        }
        if (desc.depthBiasConstant != 0.0f || desc.depthBiasSlope != 0.0f) {
            info.rasterizer_state.enable_depth_bias = true;
            info.rasterizer_state.depth_bias_constant_factor = desc.depthBiasConstant;
            info.rasterizer_state.depth_bias_slope_factor = desc.depthBiasSlope;
        }

        const SDL_GPUVertexBufferDescription buffer = gpuVertexBufferDescription();
        const auto attributes = gpuVertexAttributes();
        const std::array<SDL_GPUVertexBufferDescription, 2> skinnedBuffers{buffer,
                                                                           gpuSkinVertexBufferDescription()};
        std::array<SDL_GPUVertexAttribute, 6> skinnedAttributes{};
        std::copy(attributes.begin(), attributes.end(), skinnedAttributes.begin());
        const auto skin = gpuSkinVertexAttributes();
        std::copy(skin.begin(), skin.end(), skinnedAttributes.begin() + attributes.size());
        if (desc.gpuVertexInput && desc.skinnedVertexInput) {
            info.vertex_input_state.vertex_buffer_descriptions = skinnedBuffers.data();
            info.vertex_input_state.num_vertex_buffers = static_cast<Uint32>(skinnedBuffers.size());
            info.vertex_input_state.vertex_attributes = skinnedAttributes.data();
            info.vertex_input_state.num_vertex_attributes = static_cast<Uint32>(skinnedAttributes.size());
        } else if (desc.gpuVertexInput) {
            info.vertex_input_state.vertex_buffer_descriptions = &buffer;
            info.vertex_input_state.num_vertex_buffers = 1;
            info.vertex_input_state.vertex_attributes = attributes.data();
            info.vertex_input_state.num_vertex_attributes = static_cast<Uint32>(attributes.size());
        }
        if (desc.depthFormat != SDL_GPU_TEXTUREFORMAT_INVALID) {
            info.target_info.has_depth_stencil_target = true;
            info.target_info.depth_stencil_format = desc.depthFormat;
            info.depth_stencil_state.enable_depth_test = desc.depthTest;
            info.depth_stencil_state.enable_depth_write = desc.depthWrite;
            info.depth_stencil_state.compare_op = desc.compareOp;
        }
        return createGraphicsPipeline(info);
    }

    GpuGraphicsPipeline GpuDevice::createGraphicsPipeline(const SDL_GPUGraphicsPipelineCreateInfo& info) {
        return wrap<GpuGraphicsPipeline>(m_device, SDL_CreateGPUGraphicsPipeline(m_device, &info),
                                         "graphics pipeline");
    }

    GpuComputePipeline GpuDevice::createComputePipeline(const SDL_GPUComputePipelineCreateInfo& info) {
        return wrap<GpuComputePipeline>(m_device, SDL_CreateGPUComputePipeline(m_device, &info),
                                        "compute pipeline");
    }

    GpuComputePipeline GpuDevice::createComputePipeline(const ComputePipelineDesc& desc) {
        if (desc.bytecode.stage != ShaderStage::Compute) {
            MGE_LOG_ERROR("Gpu",
                          "createComputePipeline: shader must be a compute shader (ShaderStage::Compute)");
            return GpuComputePipeline{};
        }
        const SDL_GPUShaderFormat supported = SDL_GetGPUShaderFormats(m_device);
        SDL_GPUComputePipelineCreateInfo info{};
        if ((supported & SDL_GPU_SHADERFORMAT_SPIRV) && desc.bytecode.code && desc.bytecode.size > 0) {
            info.code = desc.bytecode.code;
            info.code_size = desc.bytecode.size;
            info.entrypoint = desc.entrypoint ? desc.entrypoint : "main";
            info.format = SDL_GPU_SHADERFORMAT_SPIRV;
        } else if ((supported & SDL_GPU_SHADERFORMAT_MSL) && desc.bytecode.mslCode &&
                   desc.bytecode.mslSize > 0) {
            info.code = desc.bytecode.mslCode;
            info.code_size = desc.bytecode.mslSize;
            info.entrypoint = "main0";
            info.format = SDL_GPU_SHADERFORMAT_MSL;
        } else {
            MGE_LOG_ERROR("Gpu", "createComputePipeline: no compatible shader bytecode for driver '",
                          driverName(), "'");
            return GpuComputePipeline{};
        }
        info.num_samplers = desc.samplers;
        info.num_readonly_storage_textures = desc.readonlyStorageTextures;
        info.num_readonly_storage_buffers = desc.readonlyStorageBuffers;
        info.num_readwrite_storage_textures = desc.readwriteStorageTextures;
        info.num_readwrite_storage_buffers = desc.readwriteStorageBuffers;
        info.num_uniform_buffers = desc.uniformBuffers;
        info.threadcount_x = desc.threadcountX;
        info.threadcount_y = desc.threadcountY;
        info.threadcount_z = desc.threadcountZ;
        return createComputePipeline(info);
    }

    CommandBuffer GpuDevice::acquireCommandBuffer() {
        SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(m_device);
        if (!cmd) MGE_LOG_ERROR("Gpu", "Failed to acquire command buffer: ", SDL_GetError());
        return CommandBuffer(m_device, cmd);
    }

    bool GpuDevice::uploadToBuffer(const GpuBuffer& buffer, const void* data, std::uint32_t size,
                                   bool cycle) {
        return updateBuffer(buffer, data, size, 0, cycle);
    }

    bool GpuDevice::updateBuffer(const GpuBuffer& buffer, const void* data, std::uint32_t size,
                                 std::uint32_t offset, bool cycle) {
        if (!buffer || !data || size == 0) return false;
        GpuTransferBuffer staging = createTransferBuffer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, size);
        if (!staging) return false;
        void* mapped = SDL_MapGPUTransferBuffer(m_device, staging.get(), false);
        if (!mapped) {
            MGE_LOG_ERROR("Gpu", "Failed to map transfer buffer: ", SDL_GetError());
            return false;
        }
        std::memcpy(mapped, data, size);
        SDL_UnmapGPUTransferBuffer(m_device, staging.get());

        CommandBuffer cmd = acquireCommandBuffer();
        if (!cmd) return false;
        {
            CopyPass copy = cmd.beginCopyPass();
            SDL_GPUTransferBufferLocation source{staging.get(), 0};
            SDL_GPUBufferRegion destination{buffer.get(), offset, size};
            const bool allowCycle = cycle && offset == 0;
            SDL_UploadToGPUBuffer(copy.get(), &source, &destination, allowCycle);
        }
        // The transfer buffer can be released now: SDL keeps it alive until the copy completes
        return cmd.submit();
    }

    bool GpuDevice::uploadToTexture(const GpuTexture& texture, std::uint32_t x, std::uint32_t y,
                                    std::uint32_t width, std::uint32_t height, const void* rgba) {
        if (!texture || width == 0 || height == 0) return false;
        const std::uint32_t size = width * height * 4;
        GpuTransferBuffer staging = createTransferBuffer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, size);
        if (!staging) return false;
        void* mapped = SDL_MapGPUTransferBuffer(m_device, staging.get(), false);
        if (!mapped) {
            MGE_LOG_ERROR("Gpu", "Failed to map transfer buffer: ", SDL_GetError());
            return false;
        }
        std::memcpy(mapped, rgba, size);
        SDL_UnmapGPUTransferBuffer(m_device, staging.get());

        CommandBuffer cmd = acquireCommandBuffer();
        if (!cmd) return false;
        {
            CopyPass copy = cmd.beginCopyPass();
            SDL_GPUTextureTransferInfo source{};
            source.transfer_buffer = staging.get();
            SDL_GPUTextureRegion destination{};
            destination.texture = texture.get();
            destination.x = x;
            destination.y = y;
            destination.w = width;
            destination.h = height;
            destination.d = 1;
            SDL_UploadToGPUTexture(copy.get(), &source, &destination, false);
        }
        return cmd.submit();
    }

    bool GpuDevice::uploadTextureLayer(const GpuTexture& texture, std::uint32_t width, std::uint32_t height,
                                       const void* data, std::uint32_t bytesPerPixel, std::uint32_t layer,
                                       std::uint32_t mipLevel) {
        if (!texture || !data || width == 0 || height == 0 || bytesPerPixel == 0) return false;
        const std::uint32_t size = width * height * bytesPerPixel;
        GpuTransferBuffer staging = createTransferBuffer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, size);
        if (!staging) return false;
        void* mapped = SDL_MapGPUTransferBuffer(m_device, staging.get(), false);
        if (!mapped) {
            MGE_LOG_ERROR("Gpu", "Failed to map transfer buffer: ", SDL_GetError());
            return false;
        }
        std::memcpy(mapped, data, size);
        SDL_UnmapGPUTransferBuffer(m_device, staging.get());

        CommandBuffer cmd = acquireCommandBuffer();
        if (!cmd) return false;
        {
            CopyPass copy = cmd.beginCopyPass();
            SDL_GPUTextureTransferInfo source{};
            source.transfer_buffer = staging.get();
            SDL_GPUTextureRegion destination{};
            destination.texture = texture.get();
            destination.layer = layer;
            destination.mip_level = mipLevel;
            destination.w = width;
            destination.h = height;
            destination.d = 1;
            SDL_UploadToGPUTexture(copy.get(), &source, &destination, false);
        }
        return cmd.submit();
    }

    GpuMesh GpuDevice::uploadMesh(const MeshData& mesh) {
        GpuMesh result;
        if (mesh.indices.empty()) return result;
        const std::vector<GpuVertex> vertices = interleave(mesh);
        const auto vertexBytes = static_cast<std::uint32_t>(vertices.size() * sizeof(GpuVertex));
        const auto indexBytes = static_cast<std::uint32_t>(mesh.indices.size() * sizeof(std::uint32_t));
        result.vertices = createBuffer(SDL_GPU_BUFFERUSAGE_VERTEX, vertexBytes);
        result.indices = createBuffer(SDL_GPU_BUFFERUSAGE_INDEX, indexBytes);
        if (!uploadToBuffer(result.vertices, vertices.data(), vertexBytes) ||
            !uploadToBuffer(result.indices, mesh.indices.data(), indexBytes))
            return GpuMesh{};
        result.vertexCount = static_cast<std::uint32_t>(vertices.size());
        result.indexCount = static_cast<std::uint32_t>(mesh.indices.size());
        if (!mesh.positions.empty()) {
            glm::vec3 lo = mesh.positions.front(), hi = lo;
            for (const glm::vec3& p : mesh.positions) {
                lo = glm::min(lo, p);
                hi = glm::max(hi, p);
            }
            result.boundsCenter = (lo + hi) * 0.5f;
            result.boundsRadius = glm::length(hi - lo) * 0.5f;
        }
        return result;
    }

    GpuBuffer GpuDevice::uploadSkinAttributes(const std::vector<glm::u16vec4>& joints,
                                              const std::vector<glm::vec4>& weights) {
        if (joints.empty() || joints.size() != weights.size()) return GpuBuffer{};
        std::vector<GpuSkinVertex> skin(joints.size());
        for (std::size_t i = 0; i < skin.size(); ++i) {
            // Weights normalised to sum 1 (exporters may leave them slightly off); all zero → joint 0
            const float sum = weights[i].x + weights[i].y + weights[i].z + weights[i].w;
            skin[i].joints = joints[i];
            skin[i].weights = sum > 0.0f ? weights[i] / sum : glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
        }
        const auto bytes = static_cast<std::uint32_t>(skin.size() * sizeof(GpuSkinVertex));
        GpuBuffer buffer = createBuffer(SDL_GPU_BUFFERUSAGE_VERTEX, bytes);
        if (!uploadToBuffer(buffer, skin.data(), bytes)) return GpuBuffer{};
        return buffer;
    }

    GpuSkinnedMesh GpuDevice::uploadSkinnedMesh(const MeshData& mesh, const std::vector<glm::u16vec4>& joints,
                                                const std::vector<glm::vec4>& weights) {
        GpuSkinnedMesh result;
        if (joints.size() != mesh.positions.size() || weights.size() != mesh.positions.size()) {
            MGE_LOG_ERROR("Gpu", "uploadSkinnedMesh: ", mesh.positions.size(), " vertices but ",
                          joints.size(), " joints and ", weights.size(), " weights");
            return result;
        }
        result.mesh = uploadMesh(mesh);
        if (result.mesh.empty()) return GpuSkinnedMesh{};
        result.skin = uploadSkinAttributes(joints, weights);
        if (!result.skin) return GpuSkinnedMesh{};
        return result;
    }

    std::vector<std::uint8_t> GpuDevice::downloadTexture(const GpuTexture& texture, std::uint32_t width,
                                                         std::uint32_t height) {
        return downloadTexture(texture, width, height, 4);
    }

    std::vector<std::uint8_t> GpuDevice::downloadTexture(const GpuTexture& texture, std::uint32_t width,
                                                         std::uint32_t height, std::uint32_t bytesPerPixel,
                                                         std::uint32_t layer, std::uint32_t mipLevel) {
        if (!texture || width == 0 || height == 0 || bytesPerPixel == 0) return {};
        const std::uint32_t size = width * height * bytesPerPixel;
        GpuTransferBuffer readback = createTransferBuffer(SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, size);
        CommandBuffer cmd = acquireCommandBuffer();
        if (!readback || !cmd) return {};
        {
            CopyPass copy = cmd.beginCopyPass();
            SDL_GPUTextureRegion source{};
            source.texture = texture.get();
            source.layer = layer;
            source.mip_level = mipLevel;
            source.w = width;
            source.h = height;
            source.d = 1;
            SDL_GPUTextureTransferInfo destination{};
            destination.transfer_buffer = readback.get();
            SDL_DownloadFromGPUTexture(copy.get(), &source, &destination);
        }
        if (!cmd.submitAndWait()) return {};

        std::vector<std::uint8_t> pixels(size);
        const void* mapped = SDL_MapGPUTransferBuffer(m_device, readback.get(), false);
        if (!mapped) return {};
        std::memcpy(pixels.data(), mapped, size);
        SDL_UnmapGPUTransferBuffer(m_device, readback.get());
        return pixels;
    }

    std::vector<std::uint8_t> GpuDevice::downloadBuffer(const GpuBuffer& buffer, std::size_t size) {
        if (!buffer || size == 0) return {};
        if (size > std::numeric_limits<std::uint32_t>::max()) {
            MGE_LOG_ERROR("Gpu", "downloadBuffer: size exceeds UINT32_MAX: ", size);
            return {};
        }
        const auto byteSize = static_cast<std::uint32_t>(size);
        GpuTransferBuffer readback = createTransferBuffer(SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, byteSize);
        CommandBuffer cmd = acquireCommandBuffer();
        if (!readback || !cmd) return {};
        {
            CopyPass copy = cmd.beginCopyPass();
            SDL_GPUBufferRegion source{};
            source.buffer = buffer.get();
            source.offset = 0;
            source.size = byteSize;
            SDL_GPUTransferBufferLocation destination{};
            destination.transfer_buffer = readback.get();
            destination.offset = 0;
            SDL_DownloadFromGPUBuffer(copy.get(), &source, &destination);
        }
        if (!cmd.submitAndWait()) return {};

        std::vector<std::uint8_t> data(size);
        const void* mapped = SDL_MapGPUTransferBuffer(m_device, readback.get(), false);
        if (!mapped) return {};
        std::memcpy(data.data(), mapped, size);
        SDL_UnmapGPUTransferBuffer(m_device, readback.get());
        return data;
    }

    void GpuDevice::waitIdle() {
        SDL_WaitForGPUIdle(m_device);
    }
}

#include <mge/gpu/GpuDevice.h>

#include <mge/core/CrashReport.h>
#include <mge/core/Log.h>
#include <mge/gpu/ShaderHotReload.h>
#include <mge/gpu/Swapchain.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>

namespace mge {

    namespace {
        template <typename Handle, typename T> Handle wrap(SDL_GPUDevice* device, T* raw, const char* what) {
            if (!raw) MGE_LOG_ERROR("Gpu", "Failed to create ", what, ": ", SDL_GetError());
            return Handle(device, raw);
        }
    }

    // Shader hot reload (#361): which files the live shaders and pipelines came from
    struct GpuDevice::HotReloadState {
        struct SourceFile {
            std::string includeDirs;
            ShaderStage stage = ShaderStage::Vertex;
            std::vector<std::uint8_t> spirv; // Latest good code
            // The file and everything it #includes, with their write times when last compiled (or registered)
            std::map<std::string, std::filesystem::file_time_type> stamps;
        };
        struct ShaderInfo {
            std::string path;
            ShaderResources resources;
        };
        struct Pipeline {
            std::weak_ptr<GpuPipelineSlot> slot;
            GraphicsPipelineDesc desc; // Shader pointers cleared: they are recreated from the files
            ShaderInfo vertex, fragment;
        };
        std::map<std::string, SourceFile> files;
        std::unordered_map<SDL_GPUShader*, ShaderInfo> shaders; // Live shaders with a source file
        std::vector<Pipeline> pipelines;

        static std::filesystem::file_time_type stampOf(const std::filesystem::path& path) {
            std::error_code ec;
            const auto time = std::filesystem::last_write_time(path, ec);
            return ec ? std::filesystem::file_time_type::min() : time;
        }
        // `path` and the files it includes, recursively (#include "x" / <x>, resolved like glslang: the
        // including file's directory first, then the include directories)
        static void collectDependencies(const std::filesystem::path& path,
                                        const std::vector<std::string>& dirs,
                                        std::map<std::string, std::filesystem::file_time_type>& out) {
            if (out.count(path.string()) || out.size() > 256) return;
            out[path.string()] = stampOf(path);
            std::ifstream in(path);
            for (std::string line; std::getline(in, line);) {
                const std::size_t hash = line.find_first_not_of(" \t");
                if (hash == std::string::npos || line.compare(hash, 1, "#") != 0) continue;
                const std::size_t directive = line.find_first_not_of(" \t", hash + 1);
                if (directive == std::string::npos || line.compare(directive, 7, "include") != 0) continue;
                const std::size_t open = line.find_first_of("\"<", directive + 7);
                if (open == std::string::npos) continue;
                const std::size_t close = line.find_first_of("\">", open + 1);
                if (close == std::string::npos) continue;
                const std::string name = line.substr(open + 1, close - open - 1);
                std::vector<std::filesystem::path> candidates = {path.parent_path() / name};
                for (const std::string& dir : dirs) candidates.push_back(std::filesystem::path(dir) / name);
                for (const std::filesystem::path& candidate : candidates) {
                    std::error_code ec;
                    if (std::filesystem::is_regular_file(candidate, ec)) {
                        collectDependencies(candidate.lexically_normal(), dirs, out);
                        break;
                    }
                }
            }
        }
        bool changed(const SourceFile& file) const {
            for (const auto& [dependency, stamp] : file.stamps)
                if (stampOf(dependency) != stamp) return true;
            return false;
        }
        static std::vector<std::string> split(const std::string& dirs) {
            std::vector<std::string> out;
            std::stringstream in(dirs);
            for (std::string dir; std::getline(in, dir, ';');)
                if (!dir.empty()) out.push_back(dir);
            return out;
        }
    };

    GpuDevice::GpuDevice(SDL_GPUDevice* device) : m_device(device) {}

    namespace {
        bool envIs(const char* name, std::string_view value) {
            const char* text = std::getenv(name);
            return text && text == value;
        }

        // full: with the features that every desktop GPU has, but not every phone
        SDL_GPUDevice* createDevice(SDL_GPUShaderFormat formats, const GpuDeviceOptions& options, bool full) {
            const SDL_PropertiesID props = SDL_CreateProperties();
            SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN,
                                   (formats & SDL_GPU_SHADERFORMAT_SPIRV) != 0);
            SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_MSL_BOOLEAN,
                                   (formats & SDL_GPU_SHADERFORMAT_MSL) != 0);
            SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_DEBUGMODE_BOOLEAN, options.debug);
            if (options.driver)
                SDL_SetStringProperty(props, SDL_PROP_GPU_DEVICE_CREATE_NAME_STRING, options.driver);
            for (const char* feature :
                 {SDL_PROP_GPU_DEVICE_CREATE_FEATURE_CLIP_DISTANCE_BOOLEAN,
                  SDL_PROP_GPU_DEVICE_CREATE_FEATURE_DEPTH_CLAMPING_BOOLEAN,
                  SDL_PROP_GPU_DEVICE_CREATE_FEATURE_INDIRECT_DRAW_FIRST_INSTANCE_BOOLEAN,
                  SDL_PROP_GPU_DEVICE_CREATE_FEATURE_ANISOTROPY_BOOLEAN})
                SDL_SetBooleanProperty(props, feature, full);
            SDL_GPUDevice* device = SDL_CreateGPUDeviceWithProperties(props);
            SDL_DestroyProperties(props);
            return device;
        }
    }

    std::unique_ptr<GpuDevice> GpuDevice::create(const GpuDeviceOptions& options) {
        SDL_GPUShaderFormat formats = SDL_GPU_SHADERFORMAT_SPIRV;
#ifdef MGE_SHADERS_MSL
        formats |= SDL_GPU_SHADERFORMAT_MSL;
#endif
        bool fullFeatures = !envIs("MGE_GPU_MINIMAL", "1"); // =1: as on a phone without them, to try it
        SDL_GPUDevice* device = createDevice(formats, options, fullFeatures);
        if (!device && fullFeatures) {
            fullFeatures = false;
            device = createDevice(formats, options, false);
        }
        if (!device) {
            MGE_LOG_ERROR("Gpu", "No compatible GPU found (SDL GPU): ", SDL_GetError());
            return nullptr;
        }
        auto result = std::unique_ptr<GpuDevice>(new GpuDevice(device));
        result->m_fullFeatures = fullFeatures;
        if (!fullFeatures)
            MGE_LOG_INFO("Gpu", "Without depth clamping, anisotropic filtering and indirect instances");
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
        setCrashNote("gpu",
                     Log::format(SDL_GetGPUDeviceDriver(device), ", ", name, ", ", driver, " ", version));
        const char* hotReloadEnv = std::getenv("MGE_SHADER_HOT_RELOAD");
        const bool hotReloadWanted = !(hotReloadEnv && std::string(hotReloadEnv) == "0");
        if (!shaderCompilerPath().empty() && hotReloadWanted) {
            if (SDL_GetGPUShaderFormats(device) & SDL_GPU_SHADERFORMAT_SPIRV)
                result->m_hotReload = std::make_unique<HotReloadState>();
            else
                MGE_LOG_INFO("Gpu", "Shader hot reload needs a SPIR-V driver; off on ",
                             SDL_GetGPUDeviceDriver(device));
        }
        return result;
    }

    GpuDevice::~GpuDevice() {
        if (m_device) {
            SDL_WaitForGPUIdle(m_device);
            for (GpuTransferBuffer& staging : m_frameStaging) staging = GpuTransferBuffer();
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
        ++m_transferBuffersCreated;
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

    bool GpuDevice::canSampleDepth() const {
        return SDL_GPUTextureSupportsFormat(m_device, m_depthFormat, SDL_GPU_TEXTURETYPE_2D,
                                            SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET |
                                                SDL_GPU_TEXTUREUSAGE_SAMPLER);
    }

    GpuTexture GpuDevice::createDepthTarget(std::uint32_t width, std::uint32_t height) {
        return createDepthTarget(width, height, false);
    }

    GpuTexture GpuDevice::createDepthTarget(std::uint32_t width, std::uint32_t height, bool sampled) {
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = m_depthFormat;
        info.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
        if (sampled && canSampleDepth()) info.usage |= SDL_GPU_TEXTUREUSAGE_SAMPLER;
        info.width = width;
        info.height = height;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        info.sample_count = SDL_GPU_SAMPLECOUNT_1;
        return createTexture(info);
    }

    GpuSampler GpuDevice::createSampler(const SDL_GPUSamplerCreateInfo& info) {
        SDL_GPUSamplerCreateInfo supported = info;
        if (!m_fullFeatures) supported.enable_anisotropy = false;
        return wrap<GpuSampler>(m_device, SDL_CreateGPUSampler(m_device, &supported), "sampler");
    }

    GpuShader GpuDevice::createShader(const SDL_GPUShaderCreateInfo& info) {
        GpuShader shader = wrap<GpuShader>(m_device, SDL_CreateGPUShader(m_device, &info), "shader");
        if (m_hotReload && shader) m_hotReload->shaders.erase(shader.get()); // A reused address has no source
        return shader;
    }

    SDL_GPUShader* GpuDevice::createRawShader(const std::uint8_t* code, std::size_t size, ShaderStage stage,
                                              const ShaderResources& resources) {
        SDL_GPUShaderCreateInfo info{};
        info.code = code;
        info.code_size = size;
        info.entrypoint = "main";
        info.format = SDL_GPU_SHADERFORMAT_SPIRV;
        info.stage = stage == ShaderStage::Vertex ? SDL_GPU_SHADERSTAGE_VERTEX : SDL_GPU_SHADERSTAGE_FRAGMENT;
        info.num_samplers = resources.samplers;
        info.num_storage_textures = resources.storageTextures;
        info.num_storage_buffers = resources.storageBuffers;
        info.num_uniform_buffers = resources.uniformBuffers;
        return SDL_CreateGPUShader(m_device, &info);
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
        GpuShader shader = createShader(info);
        if (m_hotReload && shader && code.sourcePath && info.format == SDL_GPU_SHADERFORMAT_SPIRV) {
            HotReloadState& state = *m_hotReload;
            auto [file, added] = state.files.try_emplace(code.sourcePath);
            if (added) {
                file->second.includeDirs = code.includeDirs ? code.includeDirs : "";
                file->second.stage = code.stage;
                file->second.spirv.assign(code.code, code.code + code.size);
                HotReloadState::collectDependencies(
                    code.sourcePath, HotReloadState::split(file->second.includeDirs), file->second.stamps);
            }
            state.shaders[shader.get()] = {code.sourcePath, resources};
        }
        return shader;
    }

    GpuGraphicsPipeline GpuDevice::createGraphicsPipeline(const GraphicsPipelineDesc& desc) {
        if (!desc.vertexShader || !desc.fragmentShader || !*desc.vertexShader || !*desc.fragmentShader) {
            MGE_LOG_ERROR("Gpu", "createGraphicsPipeline: missing shaders");
            return {};
        }
        GpuGraphicsPipeline pipeline = wrap<GpuGraphicsPipeline>(
            m_device, createRawPipeline(desc, desc.vertexShader->get(), desc.fragmentShader->get()),
            "graphics pipeline");
        if (m_hotReload && pipeline) {
            const auto vertex = m_hotReload->shaders.find(desc.vertexShader->get());
            const auto fragment = m_hotReload->shaders.find(desc.fragmentShader->get());
            if (vertex != m_hotReload->shaders.end() && fragment != m_hotReload->shaders.end()) {
                HotReloadState::Pipeline tracked{pipeline.slot(), desc, vertex->second, fragment->second};
                tracked.desc.vertexShader = tracked.desc.fragmentShader = nullptr;
                m_hotReload->pipelines.push_back(std::move(tracked));
            }
        }
        return pipeline;
    }

    SDL_GPUGraphicsPipeline* GpuDevice::createRawPipeline(const GraphicsPipelineDesc& desc,
                                                          SDL_GPUShader* vertex, SDL_GPUShader* fragment) {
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
        info.vertex_shader = vertex;
        info.fragment_shader = fragment;
        info.primitive_type = desc.primitive;
        info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        info.rasterizer_state.cull_mode = desc.cullMode;
        info.rasterizer_state.front_face = desc.frontFace;
        info.rasterizer_state.enable_depth_clip = desc.depthClip || !m_fullFeatures;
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
        const std::array<SDL_GPUVertexBufferDescription, 2> indexedBuffers{
            buffer,
            SDL_GPUVertexBufferDescription{1, sizeof(std::uint32_t), SDL_GPU_VERTEXINPUTRATE_INSTANCE, 0}};
        std::array<SDL_GPUVertexAttribute, 5> indexedAttributes{};
        std::copy(attributes.begin(), attributes.end(), indexedAttributes.begin());
        indexedAttributes[4] = {4, 1, SDL_GPU_VERTEXELEMENTFORMAT_UINT, 0};
        if (desc.gpuVertexInput && desc.instanceIndexInput) {
            info.vertex_input_state.vertex_buffer_descriptions = indexedBuffers.data();
            info.vertex_input_state.num_vertex_buffers = static_cast<Uint32>(indexedBuffers.size());
            info.vertex_input_state.vertex_attributes = indexedAttributes.data();
            info.vertex_input_state.num_vertex_attributes = static_cast<Uint32>(indexedAttributes.size());
        } else if (desc.gpuVertexInput && desc.skinnedVertexInput) {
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
        return SDL_CreateGPUGraphicsPipeline(m_device, &info);
    }

    std::size_t GpuDevice::hotReloadPipelineCount() const {
        if (!m_hotReload) return 0;
        return std::size_t(
            std::count_if(m_hotReload->pipelines.begin(), m_hotReload->pipelines.end(),
                          [](const HotReloadState::Pipeline& p) { return !p.slot.expired(); }));
    }

    ShaderReloadResult GpuDevice::reloadChangedShaders() {
        ShaderReloadResult result;
        if (!m_hotReload) return result;
        HotReloadState& state = *m_hotReload;

        std::set<std::string> recompiled;
        for (auto& [path, file] : state.files) {
            if (!state.changed(file)) continue;
            // New stamps (and includes) right away: a broken edit is retried at the next save, not every poll
            file.stamps.clear();
            HotReloadState::collectDependencies(path, HotReloadState::split(file.includeDirs), file.stamps);
            ShaderCompileResult compiled = compileShaderFile(path, file.stage, file.includeDirs);
            if (!compiled.ok) {
                result.failed++;
                for (const std::string& line : compiled.errors) MGE_LOG_ERROR("Gpu", line);
                MGE_LOG_ERROR("Gpu", "Shader ", path, " did not compile; keeping the previous version");
                continue;
            }
            file.spirv = std::move(compiled.spirv);
            recompiled.insert(path);
            result.compiled++;
        }
        if (recompiled.empty()) return result;

        state.pipelines.erase(
            std::remove_if(state.pipelines.begin(), state.pipelines.end(),
                           [](const HotReloadState::Pipeline& p) { return p.slot.expired(); }),
            state.pipelines.end());
        for (HotReloadState::Pipeline& tracked : state.pipelines) {
            if (!recompiled.count(tracked.vertex.path) && !recompiled.count(tracked.fragment.path)) continue;
            const HotReloadState::SourceFile& vs = state.files.at(tracked.vertex.path);
            const HotReloadState::SourceFile& fs = state.files.at(tracked.fragment.path);
            SDL_GPUShader* vertex = createRawShader(vs.spirv.data(), vs.spirv.size(), ShaderStage::Vertex,
                                                    tracked.vertex.resources);
            SDL_GPUShader* fragment = createRawShader(fs.spirv.data(), fs.spirv.size(), ShaderStage::Fragment,
                                                      tracked.fragment.resources);
            SDL_GPUGraphicsPipeline* pipeline =
                vertex && fragment ? createRawPipeline(tracked.desc, vertex, fragment) : nullptr;
            if (vertex) SDL_ReleaseGPUShader(m_device, vertex);
            if (fragment) SDL_ReleaseGPUShader(m_device, fragment);
            const std::shared_ptr<GpuPipelineSlot> slot = tracked.slot.lock();
            if (!pipeline || !slot) {
                if (pipeline) SDL_ReleaseGPUGraphicsPipeline(m_device, pipeline);
                if (!pipeline)
                    MGE_LOG_ERROR("Gpu", "Rebuilding the pipeline for ", tracked.vertex.path, " + ",
                                  tracked.fragment.path, " failed: ", SDL_GetError());
                continue;
            }
            SDL_ReleaseGPUGraphicsPipeline(m_device, slot->pipeline); // Freed once the GPU is done with it
            slot->pipeline = pipeline;
            result.pipelines++;
        }
        for (const std::string& path : recompiled) MGE_LOG_INFO("Gpu", "Shader reloaded: ", path);
        return result;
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

    SDL_GPUTransferBuffer* GpuDevice::frameStaging(std::uint32_t size) {
        std::size_t slot = 0;
        while (slot < m_frameStaging.size() && (kSmallestStaging << slot) < size) ++slot;
        if (slot == m_frameStaging.size()) return nullptr;
        if (!m_frameStaging[slot])
            m_frameStaging[slot] =
                createTransferBuffer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, kSmallestStaging << slot);
        return m_frameStaging[slot].get();
    }

    bool GpuDevice::updateBuffer(const GpuBuffer& buffer, const void* data, std::uint32_t size,
                                 std::uint32_t offset, bool cycle) {
        if (!buffer || !data || size == 0) return false;
        // What is rewritten every frame has staging memory that stays. SDL gives it another block while the
        // GPU still reads the last one, and must not do so for two threads at once
        std::unique_lock<std::mutex> lock(m_frameStagingMutex, std::defer_lock);
        GpuTransferBuffer temporary;
        SDL_GPUTransferBuffer* staging = nullptr;
        if (cycle) {
            lock.lock();
            staging = frameStaging(size);
        }
        const bool kept = staging != nullptr;
        if (!kept) {
            if (lock.owns_lock()) lock.unlock();
            temporary = createTransferBuffer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, size);
            staging = temporary.get();
        }
        if (!staging) return false;
        void* mapped = SDL_MapGPUTransferBuffer(m_device, staging, kept);
        if (!mapped) {
            MGE_LOG_ERROR("Gpu", "Failed to map transfer buffer: ", SDL_GetError());
            return false;
        }
        std::memcpy(mapped, data, size);
        SDL_UnmapGPUTransferBuffer(m_device, staging);

        CommandBuffer cmd = acquireCommandBuffer();
        if (!cmd) return false;
        {
            CopyPass copy = cmd.beginCopyPass();
            SDL_GPUTransferBufferLocation source{staging, 0};
            SDL_GPUBufferRegion destination{buffer.get(), offset, size};
            const bool allowCycle = cycle && offset == 0;
            SDL_UploadToGPUBuffer(copy.get(), &source, &destination, allowCycle);
        }
        // A temporary one can be released now: SDL keeps it alive until the copy completes
        return cmd.submit();
    }

    bool GpuDevice::uploadToTexture(const GpuTexture& texture, std::uint32_t x, std::uint32_t y,
                                    std::uint32_t width, std::uint32_t height, const void* rgba) {
        return uploadTextureRegion(texture, {x, y}, {width, height}, rgba, std::size_t(width) * height * 4);
    }

    bool GpuDevice::uploadTextureLayer(const GpuTexture& texture, std::uint32_t width, std::uint32_t height,
                                       const void* data, std::uint32_t bytesPerPixel, std::uint32_t layer,
                                       std::uint32_t mipLevel) {
        if (bytesPerPixel == 0) return false;
        return uploadTextureLevel(texture, mipLevel, width, height, data,
                                  std::size_t(width) * height * bytesPerPixel, layer);
    }

    bool GpuDevice::uploadTextureLevel(const GpuTexture& texture, std::uint32_t mipLevel, std::uint32_t width,
                                       std::uint32_t height, const void* data, std::size_t size,
                                       std::uint32_t layer) {
        return uploadTextureRegion(texture, {0, 0}, {width, height}, data, size, layer, mipLevel);
    }

    bool GpuDevice::uploadTextureRegion(const GpuTexture& texture, const glm::uvec2& position,
                                        const glm::uvec2& extent, const void* data, std::size_t size,
                                        std::uint32_t layer, std::uint32_t mipLevel) {
        if (!texture || !data || extent.x == 0 || extent.y == 0 || size == 0 ||
            size > std::numeric_limits<std::uint32_t>::max())
            return false;
        GpuTransferBuffer staging =
            createTransferBuffer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, static_cast<std::uint32_t>(size));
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
            destination.x = position.x;
            destination.y = position.y;
            destination.w = extent.x;
            destination.h = extent.y;
            destination.d = 1;
            SDL_UploadToGPUTexture(copy.get(), &source, &destination, false);
        }
        return cmd.submit();
    }

    bool GpuDevice::generateMipmaps(const GpuTexture& texture) {
        if (!texture) return false;
        CommandBuffer cmd = acquireCommandBuffer();
        if (!cmd) return false;
        SDL_GenerateMipmapsForGPUTexture(cmd.get(), texture.get());
        return cmd.submit();
    }

    bool GpuDevice::supportsSampledFormat(SDL_GPUTextureFormat format) const {
        return m_device && SDL_GPUTextureSupportsFormat(m_device, format, SDL_GPU_TEXTURETYPE_2D,
                                                        SDL_GPU_TEXTUREUSAGE_SAMPLER);
    }

    GpuMesh GpuDevice::uploadMesh(const MeshData& mesh) {
        GpuMesh result;
        if (mesh.indices.empty()) return result;
        const std::size_t count = mesh.positions.size();
        if (mesh.normals.size() != count || mesh.colors.size() != count || mesh.uvs.size() != count) {
            MGE_LOG_ERROR("Gpu", "uploadMesh: every vertex needs a normal, a color and a uv");
            return result;
        }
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
        const std::vector<GpuSkinVertex> skin = skinVertices(joints, weights);
        if (skin.empty()) return GpuBuffer{};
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

    std::vector<GpuMesh> GpuDevice::uploadMeshesPacked(const std::vector<MeshSource>& sources) {
        std::vector<GpuMesh> result(sources.size());
        bool skinned = !sources.empty();
        std::uint64_t vertexTotal = 0, indexTotal = 0;
        for (const MeshSource& source : sources) {
            if (!source.mesh || source.mesh->indices.empty()) continue;
            const std::size_t count = source.mesh->positions.size();
            vertexTotal += count;
            indexTotal += source.mesh->indices.size();
            skinned = skinned && source.joints && source.weights && source.joints->size() == count &&
                      source.weights->size() == count;
        }
        if (indexTotal == 0) return result;
        constexpr std::uint64_t kMaxBytes = 0xFFFFFFFFull;
        if (vertexTotal * sizeof(GpuVertex) > kMaxBytes || indexTotal * sizeof(std::uint32_t) > kMaxBytes ||
            vertexTotal > 0x7FFFFFFFull) {
            MGE_LOG_ERROR("Gpu", "uploadMeshesPacked: ", vertexTotal, " vertices / ", indexTotal,
                          " indices do not fit one buffer");
            return std::vector<GpuMesh>(sources.size());
        }

        std::vector<GpuVertex> vertices;
        std::vector<std::uint32_t> indices;
        std::vector<GpuSkinVertex> skin;
        vertices.reserve(vertexTotal);
        indices.reserve(indexTotal);
        if (skinned) skin.reserve(vertexTotal);
        for (std::size_t i = 0; i < sources.size(); ++i) {
            const MeshData* mesh = sources[i].mesh;
            if (!mesh || mesh->indices.empty()) continue;
            GpuMesh& out = result[i];
            out.firstIndex = static_cast<std::uint32_t>(indices.size());
            out.vertexOffset = static_cast<std::int32_t>(vertices.size());
            out.vertexCount = static_cast<std::uint32_t>(mesh->positions.size());
            out.indexCount = static_cast<std::uint32_t>(mesh->indices.size());
            const std::vector<GpuVertex> interleaved = interleave(*mesh);
            vertices.insert(vertices.end(), interleaved.begin(), interleaved.end());
            indices.insert(indices.end(), mesh->indices.begin(), mesh->indices.end());
            if (skinned) {
                const std::vector<GpuSkinVertex> attributes =
                    skinVertices(*sources[i].joints, *sources[i].weights);
                skin.insert(skin.end(), attributes.begin(), attributes.end());
            }
            if (!mesh->positions.empty()) {
                glm::vec3 lo = mesh->positions.front(), hi = lo;
                for (const glm::vec3& p : mesh->positions) {
                    lo = glm::min(lo, p);
                    hi = glm::max(hi, p);
                }
                out.boundsCenter = (lo + hi) * 0.5f;
                out.boundsRadius = glm::length(hi - lo) * 0.5f;
            }
        }

        auto buffers = std::make_shared<GpuMeshBuffers>();
        const auto vertexBytes = static_cast<std::uint32_t>(vertices.size() * sizeof(GpuVertex));
        const auto indexBytes = static_cast<std::uint32_t>(indices.size() * sizeof(std::uint32_t));
        buffers->vertices = createBuffer(SDL_GPU_BUFFERUSAGE_VERTEX, vertexBytes);
        buffers->indices = createBuffer(SDL_GPU_BUFFERUSAGE_INDEX, indexBytes);
        bool ok = uploadToBuffer(buffers->vertices, vertices.data(), vertexBytes) &&
                  uploadToBuffer(buffers->indices, indices.data(), indexBytes);
        if (ok && skinned) {
            const auto skinBytes = static_cast<std::uint32_t>(skin.size() * sizeof(GpuSkinVertex));
            buffers->skin = createBuffer(SDL_GPU_BUFFERUSAGE_VERTEX, skinBytes);
            ok = uploadToBuffer(buffers->skin, skin.data(), skinBytes);
        }
        if (!ok) return std::vector<GpuMesh>(sources.size());
        const std::shared_ptr<const GpuMeshBuffers> shared = std::move(buffers);
        for (GpuMesh& mesh : result)
            if (!mesh.empty()) mesh.shared = shared;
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

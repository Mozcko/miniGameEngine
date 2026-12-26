#include <mge/graphics/DecalSet.h>

#include <mge/core/Log.h>

#include <shaders/decal_pack_frag.h>
#include <shaders/post_vert.h>

#include <algorithm>
#include <cmath>

namespace mge {

    struct DecalSet::Data {
        glm::vec4 boxX;
        glm::vec4 boxY;
        glm::vec4 boxZ;
        glm::vec4 color;
        glm::vec4 params;
        glm::vec4 surface;
    };

    namespace {
        constexpr SDL_GPUTextureFormat kFormat = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        constexpr std::size_t kInitialDecals = 64;
        constexpr std::size_t kMaxDecals = 65536; // The clusters hold 16 bits per decal
        constexpr std::uint32_t kInitialLayers = 4;
        constexpr float kAngleFade = 15.0f; // Degrees before maxAngle where it begins to fade

        GpuSampler createSampler(GpuDevice& device, float anisotropy) {
            SDL_GPUSamplerCreateInfo info{};
            info.min_filter = SDL_GPU_FILTER_LINEAR;
            info.mag_filter = SDL_GPU_FILTER_LINEAR;
            info.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
            info.address_mode_u = info.address_mode_v = info.address_mode_w =
                SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
            info.max_lod = 1000.0f;
            info.enable_anisotropy = anisotropy > 1.0f;
            info.max_anisotropy = std::clamp(anisotropy, 1.0f, 16.0f);
            return device.createSampler(info);
        }
    } // namespace

    DecalSet::DecalSet(GpuDevice& device, const DecalSettings& settings)
        : m_device(device), m_settings(settings) {
        m_settings.textureSize = std::clamp(m_settings.textureSize, 1u, 4096u);
        m_color = createArray(1, 1); // Nothing reads them before the first material
        m_surface = createArray(1, 1);
        m_sampler = createSampler(device, settings.maxAnisotropy);
        reserve(1);
    }

    GpuTexture DecalSet::createArray(std::uint32_t size, std::uint32_t layers) const {
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
        info.format = kFormat;
        info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
        info.width = info.height = size;
        info.layer_count_or_depth = layers;
        info.num_levels = Texture2D::fullMipCount(size, size);
        info.sample_count = SDL_GPU_SAMPLECOUNT_1;
        return m_device.createTexture(info);
    }

    bool DecalSet::createPipeline() {
        if (m_pack) return true;
        ShaderResources resources;
        resources.samplers = 2;
        resources.uniformBuffers = 1;
        const GpuShader vertex = m_device.createShader(shaders::kPostVert, ShaderResources{});
        const GpuShader fragment = m_device.createShader(shaders::kDecalPackFrag, resources);
        if (!vertex || !fragment) return false;
        GraphicsPipelineDesc desc;
        desc.vertexShader = &vertex;
        desc.fragmentShader = &fragment;
        desc.colorFormat = kFormat;
        desc.gpuVertexInput = false;
        desc.cullMode = SDL_GPU_CULLMODE_NONE;
        m_pack = m_device.createGraphicsPipeline(desc);
        m_white = Texture2D::white(m_device);
        return m_pack && m_white;
    }

    bool DecalSet::reserveLayers(std::uint32_t count) {
        if (count <= m_layers) return true;
        const std::uint32_t layers = std::max(m_layers * 2, kInitialLayers);
        const std::uint32_t size = m_settings.textureSize;
        GpuTexture color = createArray(size, layers);
        GpuTexture surface = createArray(size, layers);
        CommandBuffer cmd = color && surface ? m_device.acquireCommandBuffer() : CommandBuffer();
        if (!cmd) return false;
        if (m_layers > 0) {
            CopyPass copy = cmd.beginCopyPass();
            const auto move = [&](const GpuTexture& from, const GpuTexture& to) {
                for (std::uint32_t layer = 0; layer < m_layers; layer++) {
                    SDL_GPUTextureLocation source{};
                    source.texture = from.get();
                    source.layer = layer;
                    SDL_GPUTextureLocation destination = source;
                    destination.texture = to.get();
                    SDL_CopyGPUTextureToTexture(copy.get(), &source, &destination, size, size, 1, false);
                }
            };
            move(m_color, color);
            move(m_surface, surface);
        }
        if (!cmd.submit()) return false;
        m_color = std::move(color);
        m_surface = std::move(surface);
        m_layers = layers;
        return true;
    }

    bool DecalSet::setMaterial(const std::string& name, const DecalMaterial& material) {
        const auto known = m_materials.find(name);
        Material entry;
        entry.layer =
            known != m_materials.end() ? known->second.layer : static_cast<std::uint32_t>(m_materials.size());
        const auto has = [](const Texture2D* t) { return t && *t; };
        entry.surface =
            glm::vec4(material.roughness, material.metallic, material.emissive, material.albedoStrength);
        entry.normalScale = has(material.normal) ? material.normalScale : 0.0f;

        CommandBuffer cmd = valid() && createPipeline() && reserveLayers(entry.layer + 1)
                                ? m_device.acquireCommandBuffer()
                                : CommandBuffer();
        if (!cmd) {
            MGE_LOG_ERROR("Graphics", "The decal material \"", name, "\" could not be created");
            return false;
        }
        const auto pack = [&](const GpuTexture& target, const Texture2D* first, const Texture2D* second,
                              bool surface) {
            ColorTarget color;
            color.texture = target.get();
            color.layer = entry.layer;
            // The other layers stay, so the texture must not be replaced by a new one: no clearing
            color.clear = false;
            RenderPass pass = cmd.beginRenderPass(color);
            if (!pass) return;
            SDL_BindGPUGraphicsPipeline(pass.get(), m_pack.get());
            const SDL_GPUTextureSamplerBinding textures[2] = {
                {(has(first) ? *first : m_white).gpu().get(), m_sampler.get()},
                {(has(second) ? *second : m_white).gpu().get(), m_sampler.get()}};
            SDL_BindGPUFragmentSamplers(pass.get(), 0, textures, 2);
            const glm::vec4 params(1.0f / float(m_settings.textureSize), surface ? 1.0f : 0.0f,
                                   has(first) ? 1.0f : 0.0f, 0.0f);
            SDL_PushGPUFragmentUniformData(cmd.get(), 0, &params, sizeof(params));
            SDL_DrawGPUPrimitives(pass.get(), 3, 1, 0, 0);
        };
        pack(m_color, material.albedo, nullptr, false);
        pack(m_surface, material.normal, material.metallicRoughness, true);
        SDL_GenerateMipmapsForGPUTexture(cmd.get(), m_color.get());
        SDL_GenerateMipmapsForGPUTexture(cmd.get(), m_surface.get());
        if (!cmd.submit()) return false;
        m_materials[name] = entry;
        return true;
    }

    bool DecalSet::reserve(std::size_t count) {
        if (count <= m_capacity) return true;
        std::size_t capacity = std::max(m_capacity, kInitialDecals);
        while (capacity < count) capacity *= 2;
        const auto bytes = static_cast<std::uint32_t>(capacity * sizeof(Data));
        GpuBuffer buffer = m_device.createBuffer(SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, bytes);
        GpuTransferBuffer staging = m_device.createTransferBuffer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, bytes);
        if (!buffer || !staging) return false; // Logged by the device
        m_buffer = std::move(buffer);
        m_staging = std::move(staging);
        m_capacity = capacity;
        return true;
    }

    void DecalSet::update(Registry& registry) {
        gatherDecals(registry, m_placed);
        update(m_placed);
    }

    void DecalSet::update(const std::vector<PlacedDecal>& decals) {
        m_bounds.clear();
        if (decals.empty() || !valid()) return;
        const std::size_t most = std::min(decals.size(), kMaxDecals);
        void* mapped =
            reserve(most) ? SDL_MapGPUTransferBuffer(m_device.get(), m_staging.get(), true) : nullptr;
        if (!mapped) {
            MGE_LOG_ERROR("Graphics", "No memory for ", most, " decals: they are left out");
            return;
        }
        Data* out = static_cast<Data*>(mapped);
        std::string name;
        for (const PlacedDecal& d : decals) {
            if (m_bounds.size() == most) break;
            name.assign(d.material);
            const auto material = m_materials.find(name);
            if (material == m_materials.end()) {
                if (std::find(m_missing.begin(), m_missing.end(), name) == m_missing.end()) {
                    MGE_LOG_WARN("Graphics", "There is no decal material \"", name, "\"");
                    m_missing.push_back(name);
                }
                continue;
            }
            const glm::mat4 rows = glm::transpose(d.toBox);
            const float end = std::clamp(d.maxAngle, 0.0f, 180.0f);
            // At 180 degrees there is no limit
            const float cosEnd = end < 180.0f ? std::cos(glm::radians(end)) : -3.0f;
            const float cosStart =
                end < 180.0f ? std::cos(glm::radians(std::max(end - kAngleFade, 0.0f))) : -2.0f;
            Data data;
            data.boxX = rows[0];
            data.boxY = rows[1];
            data.boxZ = rows[2];
            data.color = d.color;
            data.params = glm::vec4(float(material->second.layer), material->second.normalScale, cosEnd,
                                    std::max(cosStart, cosEnd + 1e-4f));
            data.surface = material->second.surface;
            *out++ = data;
            m_bounds.push_back(LocalLight::point(d.center, glm::vec3(0.0f), 0.0f, d.radius));
        }
        SDL_UnmapGPUTransferBuffer(m_device.get(), m_staging.get());
        if (m_bounds.empty()) return;
        CommandBuffer cmd = m_device.acquireCommandBuffer();
        if (!cmd) {
            m_bounds.clear();
            return;
        }
        {
            CopyPass copy = cmd.beginCopyPass();
            const SDL_GPUTransferBufferLocation source{m_staging.get(), 0};
            const SDL_GPUBufferRegion destination{m_buffer.get(), 0,
                                                  static_cast<std::uint32_t>(m_bounds.size() * sizeof(Data))};
            SDL_UploadToGPUBuffer(copy.get(), &source, &destination, true);
        }
        if (!cmd.submit()) m_bounds.clear();
    }

} // namespace mge

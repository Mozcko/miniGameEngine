#include <mge/graphics/detail/MaterialLayers.h>

#include <mge/gpu/CommandBuffer.h>

#include <shaders/decal_pack_frag.h>
#include <shaders/post_vert.h>

#include <algorithm>
#include <utility>

namespace mge::detail {

    namespace {
        constexpr SDL_GPUTextureFormat kLayerFormat = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        constexpr std::uint32_t kInitialLayers = 4;

        GpuSampler createSampler(GpuDevice& device, float anisotropy, bool repeat) {
            SDL_GPUSamplerCreateInfo info{};
            info.min_filter = SDL_GPU_FILTER_LINEAR;
            info.mag_filter = SDL_GPU_FILTER_LINEAR;
            info.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
            info.address_mode_u = info.address_mode_v = info.address_mode_w =
                repeat ? SDL_GPU_SAMPLERADDRESSMODE_REPEAT : SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
            info.max_lod = 1000.0f;
            info.enable_anisotropy = anisotropy > 1.0f;
            info.max_anisotropy = std::clamp(anisotropy, 1.0f, 16.0f);
            return device.createSampler(info);
        }
    } // namespace

    MaterialLayers::MaterialLayers(GpuDevice& device, std::uint32_t textureSize, float maxAnisotropy,
                                   bool repeat)
        : m_device(device), m_size(std::clamp(textureSize, 1u, 4096u)) {
        m_color = createArray(1, 1); // Nothing reads them before the first material
        m_surface = createArray(1, 1);
        m_sampler = createSampler(device, maxAnisotropy, repeat);
    }

    GpuTexture MaterialLayers::createArray(std::uint32_t size, std::uint32_t layers) const {
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D_ARRAY;
        info.format = kLayerFormat;
        info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
        info.width = info.height = size;
        info.layer_count_or_depth = layers;
        info.num_levels = Texture2D::fullMipCount(size, size);
        info.sample_count = SDL_GPU_SAMPLECOUNT_1;
        return m_device.createTexture(info);
    }

    bool MaterialLayers::createPipeline() {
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
        desc.colorFormat = kLayerFormat;
        desc.gpuVertexInput = false;
        desc.cullMode = SDL_GPU_CULLMODE_NONE;
        m_pack = m_device.createGraphicsPipeline(desc);
        m_white = Texture2D::white(m_device);
        return m_pack && m_white;
    }

    bool MaterialLayers::reserve(std::uint32_t count) {
        if (count <= m_layers) return true;
        const std::uint32_t layers = std::max({m_layers * 2, count, kInitialLayers});
        GpuTexture color = createArray(m_size, layers);
        GpuTexture surface = createArray(m_size, layers);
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
                    SDL_CopyGPUTextureToTexture(copy.get(), &source, &destination, m_size, m_size, 1, false);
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

    bool MaterialLayers::set(std::uint32_t layer, const Textures& textures) {
        CommandBuffer cmd =
            createPipeline() && reserve(layer + 1) ? m_device.acquireCommandBuffer() : CommandBuffer();
        if (!cmd) return false;
        const auto has = [](const Texture2D* t) { return t && *t; };
        const auto pack = [&](const GpuTexture& target, const Texture2D* first, const Texture2D* second,
                              bool surface) {
            ColorTarget color;
            color.texture = target.get();
            color.layer = layer;
            // The other layers stay, so the texture must not be replaced by a new one: no clearing
            color.clear = false;
            RenderPass pass = cmd.beginRenderPass(color);
            if (!pass) return;
            SDL_BindGPUGraphicsPipeline(pass.get(), m_pack.get());
            const SDL_GPUTextureSamplerBinding bindings[2] = {
                {(has(first) ? *first : m_white).gpu().get(), m_sampler.get()},
                {(has(second) ? *second : m_white).gpu().get(), m_sampler.get()}};
            SDL_BindGPUFragmentSamplers(pass.get(), 0, bindings, 2);
            const glm::vec4 params(1.0f / float(m_size), surface ? 1.0f : 0.0f, has(first) ? 1.0f : 0.0f,
                                   textures.premultiply ? 1.0f : 0.0f);
            SDL_PushGPUFragmentUniformData(cmd.get(), 0, &params, sizeof(params));
            SDL_DrawGPUPrimitives(pass.get(), 3, 1, 0, 0);
        };
        pack(m_color, textures.albedo, nullptr, false);
        pack(m_surface, textures.normal, textures.metallicRoughness, true);
        if (m_size > 1) {
            SDL_GenerateMipmapsForGPUTexture(cmd.get(), m_color.get());
            SDL_GenerateMipmapsForGPUTexture(cmd.get(), m_surface.get());
        }
        return cmd.submit();
    }

} // namespace mge::detail

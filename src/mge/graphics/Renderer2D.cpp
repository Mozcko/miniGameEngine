#include <mge/graphics/Renderer2D.h>

#include <mge/core/Log.h>
#include <mge/gpu/GpuTimer.h>

#include <shaders/ui_frag.h>
#include <shaders/ui_lit_frag.h>
#include <shaders/ui_lit_vert.h>
#include <shaders/ui_vert.h>

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

namespace mge {

    GpuFont GpuFont::create(GpuDevice& device, Font font) {
        GpuFont result;
        if (!font.valid()) return result;
        const Image& atlas = font.atlas();
        result.texture = Texture2D::fromPixels(device, atlas.width(), atlas.height(), atlas.data());
        result.font = std::move(font);
        return result;
    }

    namespace {
        GpuSampler makeSampler(GpuDevice& device, SDL_GPUFilter filter) {
            SDL_GPUSamplerCreateInfo info{};
            info.min_filter = filter;
            info.mag_filter = filter;
            info.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
            info.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
            info.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
            info.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
            return device.createSampler(info);
        }
    }

    Renderer2D::Renderer2D(GpuDevice& device, SDL_GPUTextureFormat colorFormat)
        : m_device(device), m_format(colorFormat) {
        ShaderResources vertexResources;
        vertexResources.uniformBuffers = 1; // Projection
        ShaderResources fragmentResources;
        fragmentResources.samplers = 1;
        fragmentResources.uniformBuffers = 1; // Text
        const GpuShader vertex = device.createShader(shaders::kUiVert, vertexResources);
        const GpuShader fragment = device.createShader(shaders::kUiFrag, fragmentResources);

        // No depth or culling, with alpha blending: drawn in order, on top of the scene
        GraphicsPipelineDesc desc;
        desc.vertexShader = &vertex;
        desc.fragmentShader = &fragment;
        desc.colorFormat = colorFormat;
        desc.cullMode = SDL_GPU_CULLMODE_NONE;
        desc.blend = BlendMode::Alpha;
        m_pipeline = device.createGraphicsPipeline(desc);

        m_nearest = makeSampler(device, SDL_GPU_FILTER_NEAREST);
        m_linear = makeSampler(device, SDL_GPU_FILTER_LINEAR);
        m_white = Texture2D::white(device);
        m_builtin = GpuFont::create(device, Font::builtin());
        if (!valid()) MGE_LOG_ERROR("Graphics", "Failed to create Renderer2D");
    }

    void Renderer2D::begin(std::uint32_t width, std::uint32_t height, float scale) {
        clear();
        m_width = width;
        m_height = height;
        m_scale = scale > 0.0f ? scale : 1.0f;
        m_logicalSize = glm::vec2(float(width), float(height)) / m_scale;
        m_hasLighting = false;
    }

    bool Renderer2D::uploadStorage(GpuBuffer& buffer, std::uint32_t& capacity, const void* data,
                                   std::size_t size) {
        // SDL needs a buffer to bind, also without lights
        constexpr std::uint32_t kLeast = 256;
        const auto bytes = static_cast<std::uint32_t>(size);
        if (!buffer || bytes > capacity) {
            capacity = std::max({kLeast, bytes, capacity * 2});
            buffer = m_device.createBuffer(SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, capacity);
        }
        return buffer && (bytes == 0 || m_device.uploadToBuffer(buffer, data, bytes, true));
    }

    void Renderer2D::setLighting(Lighting2D& lighting, const Camera2D& camera, JobSystem* jobs) {
        m_hasLighting = false;
        if (!valid() || m_litFailed) return;
        if (!m_litPipeline) {
            ShaderResources vertexResources;
            vertexResources.uniformBuffers = 2; // Projection, view
            ShaderResources fragmentResources;
            fragmentResources.samplers = 2;
            fragmentResources.storageBuffers = 3;
            fragmentResources.uniformBuffers = 2; // Lights, text
            const GpuShader vertex = m_device.createShader(shaders::kUiLitVert, vertexResources);
            const GpuShader fragment = m_device.createShader(shaders::kUiLitFrag, fragmentResources);
            GraphicsPipelineDesc desc;
            desc.vertexShader = &vertex;
            desc.fragmentShader = &fragment;
            desc.colorFormat = m_format;
            desc.cullMode = SDL_GPU_CULLMODE_NONE;
            desc.blend = BlendMode::Alpha;
            m_litPipeline = m_device.createGraphicsPipeline(desc);
            if (!m_litPipeline) {
                m_litFailed = true;
                MGE_LOG_ERROR("Graphics", "Failed to create the pipeline of 2D lights: drawing without them");
                return;
            }
        }

        lighting.build(camera.visibleBounds(), jobs);
        m_hasLighting = uploadStorage(m_lights, m_lightsCapacity, lighting.lights().data(),
                                      lighting.lights().size() * sizeof(Lighting2D::GpuLight)) &&
                        uploadStorage(m_cells, m_cellsCapacity, lighting.cells().data(),
                                      lighting.cells().size() * sizeof(std::uint32_t)) &&
                        uploadStorage(m_shadows, m_shadowsCapacity, lighting.shadows().data(),
                                      lighting.shadows().size() * sizeof(glm::vec2));

        const glm::vec2 origin = camera.screenToWorld({0.0f, 0.0f});
        m_litView.axes = {camera.screenToWorld({1.0f, 0.0f}) - origin,
                          camera.screenToWorld({0.0f, 1.0f}) - origin};
        m_litView.origin = glm::vec4(origin, 0.0f, 0.0f);
        const Rect2& view = lighting.view();
        m_litUniform.view = {view.min, 1.0f / glm::max(view.size(), glm::vec2(1e-3f))};
        m_litUniform.ambient = {lighting.ambient, static_cast<float>(lighting.resolution())};
        m_litUniform.cells = {Lighting2D::kCellsX, Lighting2D::kCellsY, 0, 0};
    }

    void Renderer2D::flush(CommandBuffer& cmd, SDL_GPUTexture* target) {
        m_drawCalls = 0;
        m_vertexCount = 0;
        sortLayers();
        const auto count = static_cast<std::uint32_t>(vertices().size());
        if (!valid() || !target || count == 0 || m_width == 0 || m_height == 0) {
            clear();
            return;
        }
        if (count > m_capacity) {
            m_capacity = std::max(count, m_capacity * 2);
            m_buffer = m_device.createBuffer(SDL_GPU_BUFFERUSAGE_VERTEX,
                                             m_capacity * std::uint32_t(sizeof(GpuVertex)));
        }
        // cycle: if the previous frame still uses the buffer, SDL provides another behind the scenes (without
        // overwriting it)
        if (!m_buffer || !m_device.uploadToBuffer(m_buffer, vertices().data(),
                                                  count * std::uint32_t(sizeof(GpuVertex)), true)) {
            clear();
            return;
        }

        ColorTarget color;
        color.texture = target;
        color.clear = false;
        const GpuScope scope(cmd, "ui", GpuScope::Kind::Whole);
        RenderPass pass = cmd.beginRenderPass(color);
        if (!pass) {
            clear();
            return;
        }
        SDL_BindGPUGraphicsPipeline(pass.get(), (m_hasLighting ? m_litPipeline : m_pipeline).get());
        // Logical pixels -> NDC (SDL GPU: y pointing up): y = 0 at top
        const glm::mat4 projection =
            glm::orthoRH_ZO(0.0f, m_logicalSize.x, m_logicalSize.y, 0.0f, -1.0f, 1.0f);
        SDL_PushGPUVertexUniformData(cmd.get(), 0, &projection, sizeof(projection));
        SDL_GPUBufferBinding binding{m_buffer.get(), 0};
        SDL_BindGPUVertexBuffers(pass.get(), 0, &binding, 1);
        if (m_hasLighting) {
            SDL_PushGPUVertexUniformData(cmd.get(), 1, &m_litView, sizeof(m_litView));
            SDL_PushGPUFragmentUniformData(cmd.get(), 0, &m_litUniform, sizeof(m_litUniform));
            SDL_GPUBuffer* const storage[3] = {m_lights.get(), m_cells.get(), m_shadows.get()};
            SDL_BindGPUFragmentStorageBuffers(pass.get(), 0, storage, 3);
        }

        for (const Draw2DCommand& command : commands()) {
            if (command.vertexCount == 0) continue;
            // Scissor in physical pixels, clamped to the image
            SDL_Rect scissor{0, 0, int(m_width), int(m_height)};
            if (command.clip) {
                const glm::vec2 lo = glm::clamp(glm::floor(command.clip->pos * m_scale), glm::vec2(0.0f),
                                                glm::vec2(float(m_width), float(m_height)));
                const glm::vec2 hi = glm::clamp(glm::ceil(command.clip->max() * m_scale), lo,
                                                glm::vec2(float(m_width), float(m_height)));
                scissor = {int(lo.x), int(lo.y), int(hi.x - lo.x), int(hi.y - lo.y)};
                if (scissor.w == 0 || scissor.h == 0) continue;
            }
            SDL_SetGPUScissor(pass.get(), &scissor);
            const Texture2D& texture = command.texture && *command.texture ? *command.texture : m_white;
            SDL_GPUSampler* const filter = command.nearest ? m_nearest.get() : m_linear.get();
            // White as a normal map is not flat, but it isn't read without one
            const Texture2D& normals = command.normalMap && *command.normalMap ? *command.normalMap : m_white;
            const SDL_GPUTextureSamplerBinding samplers[2] = {{texture.gpu().get(), filter},
                                                              {normals.gpu().get(), filter}};
            SDL_BindGPUFragmentSamplers(pass.get(), 0, samplers, m_hasLighting ? 2 : 1);
            const glm::vec4 text(command.text.range, command.text.grow, command.text.soft, 0.0f);
            SDL_PushGPUFragmentUniformData(cmd.get(), m_hasLighting ? 1 : 0, &text, sizeof(text));
            SDL_DrawGPUPrimitives(pass.get(), command.vertexCount, 1, command.firstVertex, 0);
            m_drawCalls++;
        }
        m_vertexCount = count;
        pass.end();
        clear();
    }
}

#include <mge/gpu/ColorVisionFilter.h>

#include <mge/core/Log.h>
#include <mge/gpu/GpuTimer.h>

#include <shaders/color_vision_frag.h>
#include <shaders/color_vision_vert.h>

namespace mge {

    ColorVisionFilter::ColorVisionFilter(GpuDevice& device, SDL_GPUTextureFormat targetFormat) {
        ShaderResources resources;
        resources.samplers = 1;
        resources.uniformBuffers = 1;
        const GpuShader vertex = device.createShader(shaders::kColorVisionVert);
        const GpuShader fragment = device.createShader(shaders::kColorVisionFrag, resources);
        GraphicsPipelineDesc desc;
        desc.vertexShader = &vertex;
        desc.fragmentShader = &fragment;
        desc.colorFormat = targetFormat;
        desc.gpuVertexInput = false;
        desc.cullMode = SDL_GPU_CULLMODE_NONE;
        m_pipeline = device.createGraphicsPipeline(desc);
        SDL_GPUSamplerCreateInfo info{};
        info.address_mode_u = info.address_mode_v = info.address_mode_w =
            SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        m_nearest = device.createSampler(info);
        if (!valid()) MGE_LOG_ERROR("Gpu", "Could not create the colour vision filter");
    }

    void ColorVisionFilter::apply(CommandBuffer& cmd, SDL_GPUTexture* source, SDL_GPUTexture* target,
                                  const ColorVision& vision) const {
        if (!valid() || !source || !target) return;
        const GpuScope scope(cmd, "color vision");
        ColorTarget color;
        color.texture = target;
        RenderPass pass = cmd.beginRenderPass(color);
        if (!pass) return;
        const glm::mat3 matrix = vision.active() ? colorVisionMatrix(vision) : glm::mat3(1.0f);
        const glm::vec4 columns[3] = {
            {matrix[0], 0.0f},
            {matrix[1], 0.0f},
            {matrix[2], 0.0f},
        };
        const SDL_GPUTextureSamplerBinding binding{source, m_nearest.get()};
        SDL_BindGPUGraphicsPipeline(pass.get(), m_pipeline.get());
        SDL_BindGPUFragmentSamplers(pass.get(), 0, &binding, 1);
        SDL_PushGPUFragmentUniformData(cmd.get(), 0, columns, sizeof(columns));
        SDL_DrawGPUPrimitives(pass.get(), 3, 1, 0, 0);
    }

} // namespace mge

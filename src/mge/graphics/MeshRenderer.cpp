#include <mge/graphics/MeshRenderer.h>

#include <mge/core/Log.h>

#include <shaders/debug_lines_frag.h>
#include <shaders/debug_lines_vert.h>
#include <shaders/mesh_cutout_frag.h>
#include <shaders/mesh_frag.h>
#include <shaders/mesh_instanced_vert.h>
#include <shaders/mesh_skinned_vert.h>
#include <shaders/mesh_vert.h>

#include <algorithm>
#include <array>
namespace mge {

    namespace {
        struct Transforms {
            glm::mat4 viewProjection;
            glm::mat4 model;
            glm::vec4 material; // x: detail scale, y: strength
        };

        // mesh_skinned.vert's Transforms block
        struct SkinnedTransforms {
            glm::mat4 viewProjection;
            glm::mat4 model;
            glm::vec4 material;
            glm::uvec4 skin; // x: first joint, y: joint count
        };

        // Matches the Lighting block in mesh.frag (all vec4: no std140 alignment surprises)
        struct LightingUniform {
            glm::vec4 toSun;
            glm::vec4 sunColor;
            glm::vec4 skyAmbient;
            glm::vec4 groundAmbient;
            glm::vec4 fogColor;
            glm::vec4 fogParams;
            glm::vec4 cameraPosition;
        };

        // mesh_instanced.vert's Transforms block
        struct InstancedTransforms {
            glm::mat4 viewProjection;
            glm::vec4 material;
            glm::uvec4 range; // x: first instance
        };

        // Matches the LocalLights block in lighting.glsl (MGE_LOCAL_LIGHTS)
        struct LocalLightsUniform {
            glm::uvec4 count{0u};
            std::array<glm::vec4, kMaxLightsPerDraw> positionRange{};
            std::array<glm::vec4, kMaxLightsPerDraw> color{};
            std::array<glm::vec4, kMaxLightsPerDraw> direction{};
        };

        LightingUniform toUniform(const Lighting& l, const glm::vec3& cameraPosition) {
            return {glm::vec4(-glm::normalize(l.sunDirection), 0.0f),
                    glm::vec4(l.sunColor, 0.0f),
                    glm::vec4(l.skyAmbient, 0.0f),
                    glm::vec4(l.groundAmbient, 0.0f),
                    glm::vec4(l.fogColor, 0.0f),
                    glm::vec4(l.fogStart, l.fogEnd, l.fog ? 1.0f : 0.0f, 0.0f),
                    glm::vec4(cameraPosition, 1.0f)};
        }
    }

    MeshRenderer::MeshRenderer(GpuDevice& device, SDL_GPUTextureFormat colorFormat) : m_device(device) {
        ShaderResources vertexResources;
        vertexResources.uniformBuffers = 1; // Transforms
        ShaderResources fragmentResources;
        fragmentResources.samplers = 1;       // albedo
        fragmentResources.uniformBuffers = 2; // Lighting, LocalLights
        const GpuShader vertex = device.createShader(shaders::kMeshVert, vertexResources);
        const GpuShader fragment = device.createShader(shaders::kMeshFrag, fragmentResources);
        const GpuShader cutoutFragment = device.createShader(shaders::kMeshCutoutFrag, fragmentResources);

        GraphicsPipelineDesc desc;
        desc.vertexShader = &vertex;
        desc.fragmentShader = &fragment;
        desc.colorFormat = colorFormat;
        desc.depthFormat = device.depthFormat();
        m_opaque = device.createGraphicsPipeline(desc);

        // Cutout: discards alpha < 0.5 and writes depth. With back-face culling, like an opaque cube with
        // holes (crossed plants already provide both sides as separate quads)
        desc.fragmentShader = &cutoutFragment;
        m_cutout = device.createGraphicsPipeline(desc);
        desc.fragmentShader = &fragment;

        desc.blend = BlendMode::Alpha;
        desc.depthWrite = false;
        m_transparent = device.createGraphicsPipeline(desc);

        // Skinned variants (#201): same fragment shaders, skinning vertex shader with the joint palette
        ShaderResources skinnedResources;
        skinnedResources.storageBuffers = 1; // JointPalette
        skinnedResources.uniformBuffers = 1; // SkinnedTransforms
        const GpuShader skinnedVertex = device.createShader(shaders::kMeshSkinnedVert, skinnedResources);
        GraphicsPipelineDesc skinned;
        skinned.vertexShader = &skinnedVertex;
        skinned.fragmentShader = &fragment;
        skinned.colorFormat = colorFormat;
        skinned.depthFormat = device.depthFormat();
        skinned.skinnedVertexInput = true;
        m_skinnedOpaque = device.createGraphicsPipeline(skinned);
        skinned.fragmentShader = &cutoutFragment;
        m_skinnedCutout = device.createGraphicsPipeline(skinned);
        skinned.fragmentShader = &fragment;
        skinned.blend = BlendMode::Alpha;
        skinned.depthWrite = false;
        m_skinnedTransparent = device.createGraphicsPipeline(skinned);

        // Instanced variants (#214): per-instance data from a storage buffer, same fragment shaders
        ShaderResources instancedResources;
        instancedResources.storageBuffers = 1; // InstanceBuffer
        instancedResources.uniformBuffers = 1; // InstancedTransforms
        const GpuShader instancedVertex =
            device.createShader(shaders::kMeshInstancedVert, instancedResources);
        GraphicsPipelineDesc instanced;
        instanced.vertexShader = &instancedVertex;
        instanced.fragmentShader = &fragment;
        instanced.colorFormat = colorFormat;
        instanced.depthFormat = device.depthFormat();
        m_instancedOpaque = device.createGraphicsPipeline(instanced);
        instanced.fragmentShader = &cutoutFragment;
        m_instancedCutout = device.createGraphicsPipeline(instanced);
        instanced.fragmentShader = &fragment;
        instanced.blend = BlendMode::Alpha;
        instanced.depthWrite = false;
        m_instancedTransparent = device.createGraphicsPipeline(instanced);

        // Debug lines: line list, no culling, depth-tested without depth writes
        ShaderResources lineVertexResources;
        lineVertexResources.uniformBuffers = 1;
        const GpuShader lineVertex = device.createShader(shaders::kDebugLinesVert, lineVertexResources);
        const GpuShader lineFragment = device.createShader(shaders::kDebugLinesFrag);
        GraphicsPipelineDesc lines;
        lines.vertexShader = &lineVertex;
        lines.fragmentShader = &lineFragment;
        lines.colorFormat = colorFormat;
        lines.depthFormat = device.depthFormat();
        lines.depthWrite = false;
        lines.primitive = SDL_GPU_PRIMITIVETYPE_LINELIST;
        lines.cullMode = SDL_GPU_CULLMODE_NONE;
        lines.blend = BlendMode::Alpha;
        m_lines = device.createGraphicsPipeline(lines);

        // Crisp pixels (pixel-art style textures) without repeating outside [0, 1], matching the GL renderer
        SDL_GPUSamplerCreateInfo sampler{};
        sampler.min_filter = SDL_GPU_FILTER_NEAREST;
        sampler.mag_filter = SDL_GPU_FILTER_NEAREST;
        sampler.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
        sampler.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        sampler.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        sampler.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        m_sampler = device.createSampler(sampler);
        m_white = Texture2D::white(device);
        if (!valid()) MGE_LOG_ERROR("Graphics", "Failed to create MeshRenderer");
    }

    bool MeshRenderer::begin(CommandBuffer& cmd, SDL_GPUTexture* target, std::uint32_t width,
                             std::uint32_t height, const glm::vec4& clearColor) {
        if (!valid() || !target || width == 0 || height == 0) return false;
        if (!m_depth || m_depthWidth != width || m_depthHeight != height) {
            m_depth = m_device.createDepthTarget(width, height);
            m_depthWidth = width;
            m_depthHeight = height;
        }
        ColorTarget color;
        color.texture = target;
        color.clearColor = clearColor;
        DepthTarget depth;
        depth.texture = m_depth.get();
        m_pass = cmd.beginRenderPass(color, &depth);
        m_cmd = &cmd;
        m_boundPipeline = nullptr;
        m_stats = {};
        m_lightingDirty = true; // New command buffer: must re-upload lighting uniforms
        m_localLightsDirty = true;
        return static_cast<bool>(m_pass);
    }

    SDL_GPUGraphicsPipeline* MeshRenderer::pipelineFor(MeshPass pass, bool skinned) const {
        switch (pass) {
        case MeshPass::Opaque: return skinned ? m_skinnedOpaque.get() : m_opaque.get();
        case MeshPass::Cutout: return skinned ? m_skinnedCutout.get() : m_cutout.get();
        case MeshPass::Transparent: break;
        }
        return skinned ? m_skinnedTransparent.get() : m_transparent.get();
    }

    void MeshRenderer::prepareDraw(SDL_GPUGraphicsPipeline* pipeline, const Texture2D* texture) {
        if (pipeline != m_boundPipeline) {
            SDL_BindGPUGraphicsPipeline(m_pass.get(), pipeline);
            m_boundPipeline = pipeline;
        }
        if (m_lightingDirty) {
            const LightingUniform lighting = toUniform(m_lighting, m_cameraPosition);
            SDL_PushGPUFragmentUniformData(m_cmd->get(), 0, &lighting, sizeof(lighting));
            m_lightingDirty = false;
        }
        const Texture2D& albedo = texture && *texture ? *texture : m_white;
        SDL_GPUTextureSamplerBinding binding{albedo.gpu().get(), m_sampler.get()};
        SDL_BindGPUFragmentSamplers(m_pass.get(), 0, &binding, 1);
    }

    void MeshRenderer::pushLocalLights(const GpuMesh& mesh, const glm::mat4& model) {
        const float scale = std::max({glm::length(glm::vec3(model[0])), glm::length(glm::vec3(model[1])),
                                      glm::length(glm::vec3(model[2]))});
        pushLocalLights(glm::vec3(model * glm::vec4(mesh.boundsCenter, 1.0f)),
                        mesh.boundsRadius > 0.0f ? mesh.boundsRadius * scale : 1e6f);
    }

    void MeshRenderer::pushLocalLights(const glm::vec3& center, float radius) {
        std::array<std::uint32_t, kMaxLightsPerDraw> chosen{};
        std::size_t count = 0;
        if (!m_localLights.empty()) count = selectLocalLights(m_localLights, center, radius, chosen.data());
        if (!m_localLightsDirty && count == m_pushedLightCount &&
            std::equal(chosen.begin(), chosen.begin() + std::ptrdiff_t(count), m_pushedLights.begin()))
            return;
        LocalLightsUniform data;
        data.count.x = std::uint32_t(count);
        for (std::size_t i = 0; i < count; ++i) {
            const LocalLight& l = m_localLights[chosen[i]];
            data.positionRange[i] = glm::vec4(l.position, l.range);
            data.color[i] = glm::vec4(l.color, l.cosInner);
            data.direction[i] = glm::vec4(l.direction, l.cosOuter);
        }
        SDL_PushGPUFragmentUniformData(m_cmd->get(), 1, &data, sizeof(data));
        m_pushedLights = chosen;
        m_pushedLightCount = count;
        m_localLightsDirty = false;
        m_stats.localLightUploads++;
    }

    void MeshRenderer::countDraw(MeshPass pass, std::uint32_t indexCount) {
        const auto index = static_cast<std::size_t>(pass);
        m_stats.drawCalls[index]++;
        m_stats.triangles[index] += indexCount / 3;
    }

    void MeshRenderer::draw(const GpuMesh& mesh, const glm::mat4& model, const Texture2D* texture,
                            MeshPass pass, const MeshMaterial& material) {
        if (!m_pass || mesh.empty()) return;
        prepareDraw(pipelineFor(pass, false), texture);
        pushLocalLights(mesh, model);
        const Transforms transforms{m_viewProjection, model,
                                    glm::vec4(material.detailScale, material.detailStrength, 0.0f, 0.0f)};
        SDL_PushGPUVertexUniformData(m_cmd->get(), 0, &transforms, sizeof(transforms));

        SDL_GPUBufferBinding vertices{mesh.vertices.get(), 0};
        SDL_GPUBufferBinding indices{mesh.indices.get(), 0};
        SDL_BindGPUVertexBuffers(m_pass.get(), 0, &vertices, 1);
        SDL_BindGPUIndexBuffer(m_pass.get(), &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_DrawGPUIndexedPrimitives(m_pass.get(), mesh.indexCount, 1, 0, 0, 0);
        countDraw(pass, mesh.indexCount);
    }

    void MeshRenderer::drawSkinned(const GpuSkinnedMesh& mesh, const JointPalette& palette,
                                   std::uint32_t firstJoint, std::uint32_t jointCount, const glm::mat4& model,
                                   const Texture2D* texture, MeshPass pass, const MeshMaterial& material) {
        drawSkinned(mesh.mesh, mesh.skin, palette, firstJoint, jointCount, model, texture, pass, material);
    }

    void MeshRenderer::drawSkinned(const GpuMesh& mesh, const GpuBuffer& skin, const JointPalette& palette,
                                   std::uint32_t firstJoint, std::uint32_t jointCount, const glm::mat4& model,
                                   const Texture2D* texture, MeshPass pass, const MeshMaterial& material) {
        if (!m_pass || mesh.empty() || !skin || !palette.valid() || jointCount == 0) return;
        if (std::uint64_t(firstJoint) + jointCount > palette.capacity()) {
            MGE_LOG_ERROR("Graphics", "drawSkinned: joints [", firstJoint, ", ", firstJoint + jointCount,
                          ") outside the palette (", palette.capacity(), ")");
            return;
        }
        prepareDraw(pipelineFor(pass, true), texture);
        pushLocalLights(mesh, model);
        const SkinnedTransforms transforms{
            m_viewProjection, model, glm::vec4(material.detailScale, material.detailStrength, 0.0f, 0.0f),
            glm::uvec4(firstJoint, jointCount, 0u, 0u)};
        SDL_PushGPUVertexUniformData(m_cmd->get(), 0, &transforms, sizeof(transforms));
        SDL_GPUBuffer* storage = palette.buffer().get();
        SDL_BindGPUVertexStorageBuffers(m_pass.get(), 0, &storage, 1);

        const SDL_GPUBufferBinding vertices[2] = {{mesh.vertices.get(), 0}, {skin.get(), 0}};
        SDL_GPUBufferBinding indices{mesh.indices.get(), 0};
        SDL_BindGPUVertexBuffers(m_pass.get(), 0, vertices, 2);
        SDL_BindGPUIndexBuffer(m_pass.get(), &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_DrawGPUIndexedPrimitives(m_pass.get(), mesh.indexCount, 1, 0, 0, 0);
        countDraw(pass, mesh.indexCount);
    }

    void MeshRenderer::submit(const RenderQueue& queue) {
        for (const DrawItem& item : queue.items())
            draw(*item.mesh, item.model, item.texture, item.pass, item.material);
    }

    void MeshRenderer::drawInstanced(const GpuMesh& mesh, const InstanceBuffer& instances,
                                     std::uint32_t first, std::uint32_t count, const Texture2D* texture,
                                     MeshPass pass, const MeshMaterial& material) {
        if (!m_pass || mesh.empty() || count == 0 || !instances.valid()) return;
        if (std::uint64_t(first) + count > instances.capacity() ||
            std::uint64_t(first) + count > instances.size()) {
            MGE_LOG_ERROR("Graphics", "drawInstanced: instances [", first, ", ", first + count,
                          ") outside the buffer (", instances.size(), ")");
            return;
        }
        SDL_GPUGraphicsPipeline* pipeline = pass == MeshPass::Opaque   ? m_instancedOpaque.get()
                                            : pass == MeshPass::Cutout ? m_instancedCutout.get()
                                                                       : m_instancedTransparent.get();
        prepareDraw(pipeline, texture);
        // Local lights for the bounding sphere of all the instances
        if (!m_localLights.empty()) {
            glm::vec3 lo(1e30f), hi(-1e30f);
            for (std::uint32_t i = first; i < first + count; ++i) {
                const Sphere s = worldBounds(mesh, instances.instances()[i].model);
                lo = glm::min(lo, s.center - glm::vec3(s.radius));
                hi = glm::max(hi, s.center + glm::vec3(s.radius));
            }
            pushLocalLights((lo + hi) * 0.5f, glm::length(hi - lo) * 0.5f);
        } else {
            pushLocalLights(glm::vec3(0.0f), 0.0f);
        }
        const InstancedTransforms transforms{
            m_viewProjection, glm::vec4(material.detailScale, material.detailStrength, 0.0f, 0.0f),
            glm::uvec4(first, count, 0u, 0u)};
        SDL_PushGPUVertexUniformData(m_cmd->get(), 0, &transforms, sizeof(transforms));
        SDL_GPUBuffer* storage = instances.buffer().get();
        SDL_BindGPUVertexStorageBuffers(m_pass.get(), 0, &storage, 1);
        SDL_GPUBufferBinding vertices{mesh.vertices.get(), 0};
        SDL_GPUBufferBinding indices{mesh.indices.get(), 0};
        SDL_BindGPUVertexBuffers(m_pass.get(), 0, &vertices, 1);
        SDL_BindGPUIndexBuffer(m_pass.get(), &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_DrawGPUIndexedPrimitives(m_pass.get(), mesh.indexCount, count, 0, 0, 0);
        countDraw(pass, mesh.indexCount * count);
        m_stats.instances += count;
    }

    void MeshRenderer::submit(const std::vector<InstanceBatch>& batches, const InstanceBuffer& instances) {
        for (const InstanceBatch& b : batches) {
            if (!b.mesh) continue;
            if (b.instanced)
                drawInstanced(*b.mesh, instances, b.first, b.count, b.texture, b.pass, b.material);
            else
                draw(*b.mesh, b.model, b.texture, b.pass, b.material);
        }
    }

    void MeshRenderer::drawLines(const GpuBuffer& vertices, std::uint32_t vertexCount) {
        if (!m_pass || !vertices || vertexCount == 0) return;
        SDL_BindGPUGraphicsPipeline(m_pass.get(), m_lines.get());
        m_boundPipeline = m_lines.get();
        SDL_PushGPUVertexUniformData(m_cmd->get(), 0, &m_viewProjection, sizeof(m_viewProjection));
        SDL_GPUBufferBinding binding{vertices.get(), 0};
        SDL_BindGPUVertexBuffers(m_pass.get(), 0, &binding, 1);
        SDL_DrawGPUPrimitives(m_pass.get(), vertexCount, 1, 0, 0);
        // The next mesh re-uploads its uniforms (this pipeline used vertex slot 0 with a different layout)
    }

    void MeshRenderer::end() {
        m_pass.end();
        m_cmd = nullptr;
        m_boundPipeline = nullptr;
    }
}

#include <mge/graphics/MotionVectors.h>

#include <mge/core/Log.h>
#include <mge/gpu/GpuTimer.h>
#include <mge/gpu/Pipeline.h>
#include <mge/graphics/GpuScene.h>
#include <mge/graphics/JointPalette.h>

#include <shaders/motion_camera_frag.h>
#include <shaders/motion_cutout_frag.h>
#include <shaders/motion_frag.h>
#include <shaders/motion_morph_vert.h>
#include <shaders/motion_skinned_morph_vert.h>
#include <shaders/motion_skinned_vert.h>
#include <shaders/motion_vert.h>
#include <shaders/post_vert.h>

#include <algorithm>
#include <utility>

namespace mge {

    namespace {
        struct CameraUniform {
            glm::mat4 toPrevious;
            glm::vec4 jitter;
        };
        // As in motion.glsl
        struct MotionUniform {
            glm::mat4 viewProjection;
            glm::mat4 model;
            glm::mat4 previous;
            glm::vec4 jitter;
            glm::uvec4 skin{0u};
            glm::uvec4 morph{0u};
            std::array<glm::uvec4, 4> morphTargets{};
            std::array<glm::vec4, 4> morphWeights{};
        };

        std::uint64_t mixed(std::uint64_t hash, std::uint64_t value) {
            hash ^= value + 0x9e3779b97f4a7c15ull + (hash << 6) + (hash >> 2);
            hash *= 0xff51afd7ed558ccdull;
            return hash ^ (hash >> 33);
        }

        bool sameMorph(const MorphDraw& a, const MorphDraw& b) {
            return a.count == b.count && a.indices == b.indices && a.weights == b.weights;
        }

        void putMorph(MotionUniform& uniform, const MorphDraw& morph, std::size_t first) {
            for (std::uint32_t i = 0; i < morph.count && i < std::uint32_t(kMaxMorphTargetsPerDraw); i++) {
                uniform.morphTargets[first + i / 4][int(i % 4)] = morph.indices[i];
                uniform.morphWeights[first + i / 4][int(i % 4)] = morph.weights[i];
            }
        }
    } // namespace

    // --- Table ---

    void MotionVectors::Table::clear(std::size_t count) {
        std::size_t size = std::max<std::size_t>(m_entries.size(), 64);
        while (size < count * 2) size *= 2;
        m_entries.assign(size, {});
        m_used = 0;
    }

    std::size_t MotionVectors::Table::slot(std::uint64_t key) const {
        const std::size_t mask = m_entries.size() - 1;
        std::size_t i = static_cast<std::size_t>(key) & mask;
        while (m_entries[i].key != 0 && m_entries[i].key != key) i = (i + 1) & mask;
        return i;
    }

    std::uint32_t MotionVectors::Table::find(std::uint64_t key) const {
        return m_entries.empty() ? kNone : m_entries[slot(key)].value;
    }

    std::uint32_t& MotionVectors::Table::at(std::uint64_t key) {
        if (m_entries.empty()) clear(0);
        if ((m_used + 1) * 2 > m_entries.size()) {
            std::vector<Entry> old(m_entries.size() * 2);
            old.swap(m_entries);
            for (const Entry& entry : old)
                if (entry.key != 0) m_entries[slot(entry.key)] = entry;
        }
        Entry& entry = m_entries[slot(key)];
        if (entry.key == 0) {
            entry.key = key;
            m_used++;
        }
        return entry.value;
    }

    // --- What was drawn ---

    void MotionVectors::Frame::clear() {
        objects.clear();
        joints.clear();
        morphs.clear();
    }

    MotionVectors::MotionVectors(GpuDevice& device) : m_device(device) {
        ShaderResources resources;
        resources.samplers = 1;
        resources.uniformBuffers = 1;
        const GpuShader vertex = device.createShader(shaders::kPostVert, ShaderResources{});
        const GpuShader fragment = device.createShader(shaders::kMotionCameraFrag, resources);
        if (!vertex || !fragment) return;
        GraphicsPipelineDesc desc;
        desc.vertexShader = &vertex;
        desc.fragmentShader = &fragment;
        desc.colorFormat = kFormat;
        desc.gpuVertexInput = false;
        desc.cullMode = SDL_GPU_CULLMODE_NONE;
        m_camera = device.createGraphicsPipeline(desc);
        SDL_GPUSamplerCreateInfo nearest{};
        nearest.address_mode_u = nearest.address_mode_v = nearest.address_mode_w =
            SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        m_nearest = device.createSampler(nearest);
        m_white = Texture2D::white(device);
        m_valid = m_camera && m_nearest && m_white;
        if (!m_valid) MGE_LOG_ERROR("Graphics", "Failed to create the motion vectors");
    }

    void MotionVectors::discard() {
        m_now.clear();
        m_draws.clear(0);
        m_queues = 0;
    }

    void MotionVectors::forget() {
        discard();
        m_before.clear();
        m_forgotten = true;
    }

    std::uint64_t MotionVectors::keyOf(const GpuMesh& mesh, const DrawItem& item, bool queued) {
        std::uint64_t key = mixed(1, reinterpret_cast<std::uintptr_t>(mesh.vertexBuffer()));
        key = mixed(key, (std::uint64_t(mesh.firstIndex) << 32) | std::uint32_t(mesh.vertexOffset));
        if (item.object != 0) {
            key = mixed(mixed(key, 2), item.object);
        } else if (queued) {
            key = mixed(mixed(key, 3), (std::uint64_t(m_queues) << 32) | item.sequence);
        }
        // Else, or if something is drawn twice: how often before
        std::uint32_t& times = m_draws.at(key | 1);
        times++; // kNone + 1 = 0
        return mixed(key, times) | 1;
    }

    void MotionVectors::note(const GpuMesh& mesh, const DrawItem& item, bool queued) {
        Object object;
        object.key = keyOf(mesh, item, queued);
        object.model = item.model;
        object.vertices = mesh.vertexBuffer();
        object.indices = mesh.indexBuffer();
        object.indexCount = mesh.indexCount;
        object.firstIndex = mesh.firstIndex;
        object.vertexOffset = mesh.vertexOffset;
        if (item.pass == MeshPass::Cutout) object.cutout = item.texture ? item.texture : &m_white;
        // Also with none active now: there may have been some before
        if (item.morph.targets && item.morph.targets->valid()) {
            object.morph = static_cast<std::uint32_t>(m_now.morphs.size());
            m_now.morphs.push_back(item.morph);
        }
        m_now.objects.push_back(object);
    }

    void MotionVectors::add(const RenderQueue& queue) {
        for (const DrawItem& item : queue.items()) {
            if (item.mesh && !item.mesh->empty() && item.pass != MeshPass::Transparent)
                note(*item.mesh, item, true);
        }
        m_queues++;
    }

    void MotionVectors::add(const DrawItem& item) {
        if (item.mesh && !item.mesh->empty() && item.pass != MeshPass::Transparent)
            note(*item.mesh, item, false);
    }

    void MotionVectors::addSkinned(const GpuMesh& mesh, const GpuBuffer& skin, const JointPalette& palette,
                                   std::uint32_t firstJoint, std::uint32_t jointCount, const MorphDraw& morph,
                                   const DrawItem& item) {
        if (item.pass == MeshPass::Transparent || firstJoint + jointCount > palette.jointCount()) return;
        DrawItem with = item;
        with.morph = morph;
        note(mesh, with, false);
        Object& object = m_now.objects.back();
        object.skin = skinBufferOf(mesh, skin);
        object.firstJoint = static_cast<std::uint32_t>(m_now.joints.size());
        object.jointCount = jointCount;
        const auto first = palette.matrices().begin() + std::ptrdiff_t(firstJoint);
        m_now.joints.insert(m_now.joints.end(), first, first + std::ptrdiff_t(jointCount));
    }

    void MotionVectors::add(GpuScene& scene) {
        const std::vector<GpuScene::Moved>& all = scene.takeMoved();
        if (m_forgotten) return;
        for (const GpuScene::Moved& moved : all) {
            Object object;
            object.model = moved.now;
            object.before = moved.before;
            object.vertices = moved.mesh->vertexBuffer();
            object.indices = moved.mesh->indexBuffer();
            object.indexCount = moved.mesh->indexCount;
            object.firstIndex = moved.mesh->firstIndex;
            object.vertexOffset = moved.mesh->vertexOffset;
            if (moved.pass == MeshPass::Cutout) object.cutout = moved.texture ? moved.texture : &m_white;
            m_now.objects.push_back(object);
        }
    }

    bool MotionVectors::changed(const Object& now, const Object& before) const {
        if (now.model != before.model) return true;
        if (now.jointCount != before.jointCount) return false; // Not the same: as if it rested
        if (now.jointCount > 0 && !std::equal(m_now.joints.begin() + now.firstJoint,
                                              m_now.joints.begin() + now.firstJoint + now.jointCount,
                                              m_before.joints.begin() + before.firstJoint))
            return true;
        return now.morph != kNone && before.morph != kNone &&
               !sameMorph(m_now.morphs[now.morph], m_before.morphs[before.morph]);
    }

    // --- The image ---

    SDL_GPUGraphicsPipeline* MotionVectors::pipelineFor(bool skinned, bool morphed, bool cutout) {
        GpuGraphicsPipeline& pipeline =
            m_pipelines[(skinned ? 4u : 0u) + (morphed ? 2u : 0u) + (cutout ? 1u : 0u)];
        if (pipeline) return pipeline.get();
        ShaderResources vertexResources;
        vertexResources.uniformBuffers = 1;
        vertexResources.storageBuffers = (skinned ? 1u : 0u) + (morphed ? 1u : 0u);
        ShaderResources fragmentResources;
        fragmentResources.samplers = cutout ? 1 : 0;
        const GpuShader vertex = m_device.createShader(
            skinned ? (morphed ? shaders::kMotionSkinnedMorphVert : shaders::kMotionSkinnedVert)
                    : (morphed ? shaders::kMotionMorphVert : shaders::kMotionVert),
            vertexResources);
        const GpuShader fragment = m_device.createShader(
            cutout ? shaders::kMotionCutoutFrag : shaders::kMotionFrag, fragmentResources);
        if (!vertex || !fragment) return nullptr;
        GraphicsPipelineDesc desc;
        desc.vertexShader = &vertex;
        desc.fragmentShader = &fragment;
        desc.colorFormat = kFormat;
        desc.depthFormat = m_device.depthFormat();
        desc.skinnedVertexInput = skinned;
        // Where it is the surface that the scene shows. A little nearer, as another shader has computed that
        desc.depthWrite = false;
        desc.compareOp = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
        desc.depthBiasConstant = -4.0f;
        desc.depthBiasSlope = -0.5f;
        desc.depthClip = true;
        desc.cullMode = SDL_GPU_CULLMODE_NONE;
        pipeline = m_device.createGraphicsPipeline(desc);
        return pipeline.get();
    }

    bool MotionVectors::render(CommandBuffer& cmd, SDL_GPUTexture* depth, const glm::uvec2& size,
                               const Cameras& cameras) {
        m_moved = 0;
        if (!m_valid || !depth || size.x == 0 || size.y == 0) {
            discard();
            return false;
        }
        if (!m_texture || size != m_size) {
            m_texture = m_device.createRenderTarget(size.x, size.y, kFormat);
            m_size = size;
            if (!m_texture) return false;
        }
        const GpuScope scope(cmd, "motion");

        m_places.clear(m_before.objects.size());
        for (std::size_t i = 0; i < m_before.objects.size(); i++) {
            const Object& object = m_before.objects[i];
            if (object.key != 0) m_places.at(object.key) = static_cast<std::uint32_t>(i);
        }
        m_movedObjects.clear();
        bool joints = false;
        for (std::size_t i = 0; i < m_now.objects.size(); i++) {
            const Object& object = m_now.objects[i];
            const std::uint32_t before = object.key != 0 ? m_places.find(object.key) : kNone;
            if (object.key != 0 && (before == kNone || !changed(object, m_before.objects[before]))) continue;
            m_movedObjects.push_back({static_cast<std::uint32_t>(i), before});
            joints = joints || object.jointCount > 0;
        }
        if (joints) {
            const auto count = static_cast<std::uint32_t>(m_now.joints.size() + m_before.joints.size());
            if (count > m_jointCapacity) {
                std::uint32_t capacity = std::max(m_jointCapacity, 256u);
                while (capacity < count) capacity *= 2;
                m_joints = m_device.createBuffer(SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ,
                                                 capacity * std::uint32_t(sizeof(glm::mat4)));
                m_jointCapacity = m_joints ? capacity : 0;
            }
            m_jointUpload = m_now.joints;
            m_jointUpload.insert(m_jointUpload.end(), m_before.joints.begin(), m_before.joints.end());
            if (m_joints)
                m_device.uploadToBuffer(m_joints, m_jointUpload.data(),
                                        count * std::uint32_t(sizeof(glm::mat4)), true);
        }

        {
            ColorTarget color;
            color.texture = m_texture.get();
            color.clearColor = glm::vec4(0.0f);
            RenderPass pass = cmd.beginRenderPass(color);
            if (!pass) return false;
            SDL_BindGPUGraphicsPipeline(pass.get(), m_camera.get());
            const SDL_GPUTextureSamplerBinding binding{depth, m_nearest.get()};
            SDL_BindGPUFragmentSamplers(pass.get(), 0, &binding, 1);
            const CameraUniform uniform{
                glm::mat4(glm::dmat4(cameras.previous) * glm::inverse(glm::dmat4(cameras.drawn))),
                glm::vec4(cameras.jitter, 0.0f, 0.0f)};
            SDL_PushGPUFragmentUniformData(cmd.get(), 0, &uniform, sizeof(uniform));
            SDL_DrawGPUPrimitives(pass.get(), 3, 1, 0, 0);
        }
        if (!m_movedObjects.empty()) drawMoved(cmd, depth, cameras);

        std::swap(m_now, m_before);
        m_forgotten = false;
        discard();
        return true;
    }

    void MotionVectors::drawMoved(CommandBuffer& cmd, SDL_GPUTexture* depth, const Cameras& cameras) {
        ColorTarget color;
        color.texture = m_texture.get();
        color.clear = false;
        DepthTarget depthTarget;
        depthTarget.texture = depth;
        depthTarget.clear = false;
        depthTarget.store = true;
        RenderPass pass = cmd.beginRenderPass(color, &depthTarget);
        if (!pass) return;
        const SDL_GPUGraphicsPipeline* bound = nullptr;
        for (const Moved& moved : m_movedObjects) {
            const Object& now = m_now.objects[moved.object];
            const Object* before = moved.before != kNone ? &m_before.objects[moved.before] : nullptr;
            const bool skinned = now.jointCount > 0;
            if (skinned && (!m_joints || !before)) continue;
            MotionUniform uniform{};
            uniform.viewProjection = cameras.drawn;
            uniform.model = now.model;
            uniform.previous = cameras.previous * (before ? before->model : now.before);
            uniform.jitter = glm::vec4(cameras.jitter, 0.0f, 0.0f);
            if (skinned)
                uniform.skin = {now.firstJoint, std::uint32_t(m_now.joints.size()) + before->firstJoint,
                                now.jointCount, 0u};
            const MorphDraw* morph = now.morph != kNone ? &m_now.morphs[now.morph] : nullptr;
            const MorphDraw* morphBefore =
                before && before->morph != kNone ? &m_before.morphs[before->morph] : nullptr;
            const bool morphed = morph && (morph->count > 0 || (morphBefore && morphBefore->count > 0));
            if (morphed) {
                if (!morphBefore) morphBefore = morph;
                uniform.morph = {morph->count, morphBefore->count, morph->targets->vertexCount, 0u};
                putMorph(uniform, *morph, 0);
                putMorph(uniform, *morphBefore, 2);
            }

            SDL_GPUGraphicsPipeline* pipeline = pipelineFor(skinned, morphed, now.cutout != nullptr);
            if (!pipeline) continue;
            if (pipeline != bound) SDL_BindGPUGraphicsPipeline(pass.get(), pipeline);
            bound = pipeline;
            SDL_PushGPUVertexUniformData(cmd.get(), 0, &uniform, sizeof(uniform));
            SDL_GPUBuffer* storage[2] = {};
            std::uint32_t count = 0;
            if (skinned) storage[count++] = m_joints.get();
            if (morphed) storage[count++] = morph->targets->deltas.get();
            if (count > 0) SDL_BindGPUVertexStorageBuffers(pass.get(), 0, storage, count);
            if (now.cutout) {
                const Texture2D& texture = *now.cutout ? *now.cutout : m_white;
                const SDL_GPUTextureSamplerBinding binding{texture.gpu().get(), m_nearest.get()};
                SDL_BindGPUFragmentSamplers(pass.get(), 0, &binding, 1);
            }
            const SDL_GPUBufferBinding vertices[2] = {{now.vertices, 0}, {now.skin, 0}};
            const SDL_GPUBufferBinding indices{now.indices, 0};
            SDL_BindGPUVertexBuffers(pass.get(), 0, vertices, skinned ? 2 : 1);
            SDL_BindGPUIndexBuffer(pass.get(), &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
            SDL_DrawGPUIndexedPrimitives(pass.get(), now.indexCount, 1, now.firstIndex, now.vertexOffset, 0);
            m_moved++;
        }
    }

} // namespace mge

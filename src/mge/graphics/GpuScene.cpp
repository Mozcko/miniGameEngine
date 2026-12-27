#include <mge/graphics/GpuScene.h>

#include <mge/core/Log.h>
#include <mge/core/math/Geometry.h>
#include <mge/graphics/Texture2D.h>

#include <shaders/mesh_scene_vert.h>
#include <shaders/scene_commands_comp.h>
#include <shaders/scene_count_comp.h>
#include <shaders/scene_cull_comp.h>
#include <shaders/scene_depth_comp.h>
#include <shaders/scene_list_comp.h>
#include <shaders/scene_pyramid_comp.h>
#include <shaders/shadow_frag.h>

#include <algorithm>
#include <cstring>
#include <functional>
#include <map>
#include <tuple>
#include <utility>

namespace mge {

    namespace {
        constexpr std::uint32_t kBlock = 128; // MGE_SCENE_BLOCK
        constexpr std::uint32_t kBlockBytes = 8 * sizeof(std::uint32_t);
        constexpr std::uint32_t kCommandWords = 5;
        static_assert(sizeof(SDL_GPUIndexedIndirectDrawCommand) == kCommandWords * sizeof(std::uint32_t));
        constexpr std::uint32_t kCell = 4; // Pixels, in the finest level of the pyramid
        constexpr std::size_t kMaxRanges = 256;

        // Matches Params in scene_cull.comp
        struct CullParams {
            glm::mat4 viewProjection;
            std::array<glm::vec4, 6> planes;
            glm::uvec4 count;
            glm::vec4 options;
        };

        std::uint32_t groupsFor(std::uint32_t count, std::uint32_t size) {
            return (count + size - 1) / size;
        }

        void mix(std::size_t& hash, std::size_t value) {
            hash ^= value + std::size_t(0x9e3779b97f4a7c15ull) + (hash << 6) + (hash >> 2);
        }
        void mix(std::size_t& hash, float value) {
            mix(hash, std::hash<float>()(value));
        }
        void mix(std::size_t& hash, const void* value) {
            mix(hash, std::hash<const void*>()(value));
        }

        std::size_t hashOf(const Texture2D* texture, const MeshMaterial& m) {
            std::size_t hash = 0;
            for (const Texture2D* t : {texture, m.metallicRoughnessTexture, m.normalTexture,
                                       m.occlusionTexture, m.emissiveTexture})
                mix(hash, static_cast<const void*>(t));
            for (const float f :
                 {m.detailScale, m.detailStrength, m.flash.r, m.flash.g, m.flash.b, m.flash.a, m.metallic,
                  m.roughness, m.emissive.r, m.emissive.g, m.emissive.b, m.normalScale, m.occlusionStrength})
                mix(hash, f);
            mix(hash, std::size_t(m.shading) * 2 + std::size_t(m.doubleSided));
            mix(hash, std::size_t(m.sampler.key()));
            mix(hash, std::size_t(m.mapSampler.key()));
            return hash;
        }

        bool readable(const Texture2D* texture) {
            return texture && *texture;
        }

        // Allows the largest possible difference between the depths of two shaders
        float depthTolerance(SDL_GPUTextureFormat format) {
            return format == SDL_GPU_TEXTUREFORMAT_D16_UNORM ? 2e-5f : 5e-7f;
        }
    } // namespace

    // --- Shared values ---

    template <typename T> std::uint32_t GpuScene::Shared<T>::acquire(std::size_t hash, const T& value) {
        const auto [begin, end] = m_index.equal_range(hash);
        for (auto it = begin; it != end; ++it) {
            if (!(slots[it->second].value == value)) continue;
            slots[it->second].users++;
            return it->second;
        }
        std::uint32_t slot = static_cast<std::uint32_t>(slots.size());
        if (m_free.empty()) {
            slots.emplace_back();
        } else {
            slot = m_free.back();
            m_free.pop_back();
        }
        slots[slot] = {value, 1, hash};
        m_index.emplace(hash, slot);
        return slot;
    }

    template <typename T> bool GpuScene::Shared<T>::release(std::uint32_t slot) {
        if (--slots[slot].users > 0) return false;
        const auto [begin, end] = m_index.equal_range(slots[slot].hash);
        for (auto it = begin; it != end; ++it) {
            if (it->second != slot) continue;
            m_index.erase(it);
            break;
        }
        m_free.push_back(slot);
        return true;
    }

    template <typename T> void GpuScene::Shared<T>::clear() {
        slots.clear();
        m_free.clear();
        m_index.clear();
    }

    // --- Setup ---

    GpuScene::GpuScene(GpuDevice& device) : m_device(device) {
        if (!device.fullFeatures()) {
            MGE_LOG_WARN("Graphics", "This GPU can't draw a GpuScene: the CPU draws what it is given");
            return;
        }
        const auto compute = [&](const ShaderCode& code, glm::uvec2 threads, std::uint32_t readonly,
                                 std::uint32_t samplers, std::uint32_t uniforms) {
            ComputePipelineDesc desc;
            desc.bytecode = code;
            desc.threadcountX = threads.x;
            desc.threadcountY = threads.y;
            desc.readonlyStorageBuffers = readonly;
            desc.readwriteStorageBuffers = 1;
            desc.samplers = samplers;
            desc.uniformBuffers = uniforms;
            return device.createComputePipeline(desc);
        };
        m_cullPipeline = compute(shaders::kSceneCullComp, {kBlock, 1}, 4, 0, 1);
        m_countPipeline = compute(shaders::kSceneCountComp, {1, 1}, 0, 0, 1);
        m_listPipeline = compute(shaders::kSceneListComp, {kBlock, 1}, 2, 0, 0);
        m_commandPipeline = compute(shaders::kSceneCommandsComp, {64, 1}, 2, 0, 1);
        m_depthPipeline = compute(shaders::kSceneDepthComp, {8, 8}, 0, 1, 1);
        m_pyramidPipeline = compute(shaders::kScenePyramidComp, {8, 8}, 0, 0, 1);

        ShaderResources vertexResources;
        vertexResources.storageBuffers = 2;
        vertexResources.uniformBuffers = 1;
        const GpuShader vertex = device.createShader(shaders::kMeshSceneVert, vertexResources);
        const GpuShader fragment = device.createShader(shaders::kShadowFrag);
        GraphicsPipelineDesc depth;
        depth.vertexShader = &vertex;
        depth.fragmentShader = &fragment;
        depth.colorFormat = SDL_GPU_TEXTUREFORMAT_INVALID;
        depth.depthFormat = device.depthFormat();
        depth.instanceIndexInput = true;
        depth.depthClip = true;
        m_occluders = device.createGraphicsPipeline(depth);
        depth.cullMode = SDL_GPU_CULLMODE_NONE;
        m_doubleSidedOccluders = device.createGraphicsPipeline(depth);

        SDL_GPUSamplerCreateInfo sampler{};
        sampler.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        sampler.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        sampler.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        m_nearest = device.createSampler(sampler);
        m_depthReadable = SDL_GPUTextureSupportsFormat(
            device.get(), device.depthFormat(), SDL_GPU_TEXTURETYPE_2D,
            SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER);
        reserveViews(glm::uvec2(1));
        if (!valid()) MGE_LOG_ERROR("Graphics", "Failed to create a GpuScene");
    }

    bool GpuScene::valid() const {
        return m_cullPipeline && m_countPipeline && m_listPipeline && m_commandPipeline && m_depthPipeline &&
               m_pyramidPipeline && m_occluders && m_doubleSidedOccluders && m_nearest && m_pyramid.buffer;
    }

    // --- Objects ---

    bool GpuScene::same(Id id, const DrawItem& item) const {
        const Slot& slot = m_slots[id];
        if (slot.mesh == kNone || m_meshes.slots[slot.mesh].value.mesh != item.mesh) return false;
        if (m_groups.slots[slot.group].value.pass != item.pass) return false;
        const MaterialEntry& material = m_materials.slots[slot.material].value;
        return material.texture == item.texture && m_objects[id].model == item.model &&
               material.material == item.material;
    }

    void GpuScene::touch(Id id) {
        if (m_isChanged[id]) return;
        m_isChanged[id] = 1;
        m_changed.push_back(id);
    }

    void GpuScene::release(const Slot& slot) {
        if (slot.mesh == kNone) return;
        if (m_groups.release(slot.group)) {
            // The group had one user of each, too
            const Group& group = m_groups.slots[slot.group].value;
            m_meshes.release(group.mesh);
            m_surfaces.release(group.surface);
        }
        m_meshes.release(slot.mesh);
        const std::uint32_t surface = m_materials.slots[slot.material].value.surface;
        if (m_materials.release(slot.material)) m_surfaces.release(surface);
    }

    void GpuScene::assign(Id id, const DrawItem& item) {
        const Slot old = m_slots[id];
        Slot slot;
        MeshEntry mesh;
        mesh.mesh = item.mesh;
        slot.mesh = m_meshes.acquire(std::hash<const void*>()(item.mesh), mesh);

        if (old.mesh != kNone &&
            m_materials.slots[old.material].value == MaterialEntry{item.texture, item.material, 0}) {
            slot.material = old.material;
            m_materials.hold(slot.material);
        } else {
            const std::size_t hash = hashOf(item.texture, item.material);
            slot.material = m_materials.acquire(hash, {item.texture, item.material, 0});
            auto& added = m_materials.slots[slot.material];
            if (added.users == 1) {
                const MeshMaterial& m = item.material;
                Surface surface;
                surface.textures = {item.texture, m.metallicRoughnessTexture, m.normalTexture,
                                    m.occlusionTexture, m.emissiveTexture};
                surface.sampler = m.sampler;
                surface.mapSampler = m.mapSampler;
                surface.doubleSided = m.doubleSided;
                std::size_t surfaceHash = m.doubleSided ? 1 : 0;
                for (const Texture2D* t : surface.textures) mix(surfaceHash, static_cast<const void*>(t));
                for (const TextureSampler& s : {m.sampler, m.mapSampler})
                    mix(surfaceHash, std::size_t(s.key()));
                added.value.surface = m_surfaces.acquire(surfaceHash, surface);
                m_materialsChanged = true;
            }
        }

        Group group;
        group.mesh = slot.mesh;
        group.surface = m_materials.slots[slot.material].value.surface;
        group.pass = item.pass;
        std::size_t hash = std::size_t(item.pass);
        mix(hash, std::size_t(group.mesh));
        mix(hash, std::size_t(group.surface));
        slot.group = m_groups.acquire(hash, group);
        if (m_groups.slots[slot.group].users == 1) {
            m_meshes.hold(group.mesh);
            m_surfaces.hold(group.surface);
        }

        release(old);
        if (slot.group != old.group) m_groupsChanged = true;
        m_slots[id] = slot;
        m_objects[id].model = item.model;
        m_objects[id].material = glm::uvec4(slot.material, 0u, 0u, 0u);
        touch(id);
    }

    GpuScene::Id GpuScene::add(const DrawItem& item) {
        if (!accepts(item)) return kNoObject;
        if (m_fromQueue) clear();
        Id id = static_cast<Id>(m_slots.size());
        if (m_free.empty()) {
            m_slots.emplace_back();
            m_objects.emplace_back();
            m_isChanged.push_back(0);
        } else {
            id = m_free.back();
            m_free.pop_back();
        }
        assign(id, item);
        m_size++;
        return id;
    }

    bool GpuScene::set(Id id, const DrawItem& item) {
        if (id >= m_slots.size() || m_slots[id].mesh == kNone || !accepts(item)) return false;
        if (same(id, item)) return true;
        if (m_meshes.slots[m_slots[id].mesh].value.mesh == item.mesh) {
            if (m_objects[id].model != item.model) noteMove(id);
        } else {
            m_movedFrom.erase(id); // Something else
        }
        assign(id, item);
        return true;
    }

    void GpuScene::setModel(Id id, const glm::mat4& model) {
        if (id >= m_slots.size() || m_slots[id].mesh == kNone || m_objects[id].model == model) return;
        noteMove(id);
        m_objects[id].model = model;
        touch(id);
    }

    void GpuScene::noteMove(Id id) {
        if (m_watchMoves) m_movedFrom.try_emplace(id, m_objects[id].model);
    }

    std::vector<GpuScene::Moved> GpuScene::takeMoved() {
        m_watchMoves = true;
        std::vector<Moved> result;
        for (const auto& [id, before] : m_movedFrom) {
            const Slot& slot = m_slots[id];
            result.push_back({m_meshes.slots[slot.mesh].value.mesh,
                              m_materials.slots[slot.material].value.texture,
                              m_groups.slots[slot.group].value.pass, m_objects[id].model, before});
        }
        m_movedFrom.clear();
        return result;
    }

    void GpuScene::remove(Id id) {
        if (id >= m_slots.size() || m_slots[id].mesh == kNone) return;
        release(m_slots[id]);
        m_slots[id] = {};
        m_movedFrom.erase(id);
        m_free.push_back(id);
        m_size--;
        m_groupsChanged = true;
    }

    void GpuScene::clear() {
        m_objects.clear();
        m_slots.clear();
        m_free.clear();
        m_size = 0;
        m_meshes.clear();
        m_materials.clear();
        m_surfaces.clear();
        m_groups.clear();
        m_changed.clear();
        m_isChanged.clear();
        m_movedFrom.clear();
        m_groupsChanged = m_materialsChanged = true;
        m_fromQueue = false;
        m_queueRevision = 0;
        m_queueSize = 0;
    }

    void GpuScene::setQueue(const RenderQueue& queue) {
        if (!m_fromQueue) clear();
        if (m_queueRevision == queue.revision() && m_queueSize == queue.size() && m_fromQueue) return;
        m_fromQueue = true;
        m_queueRevision = queue.revision();
        m_queueSize = queue.size();
        std::size_t count = 0;
        for (const DrawItem& item : queue.items()) count = std::max(count, std::size_t(item.sequence) + 1);
        // Those that are not in the queue any more
        m_seen.assign(std::max(count, m_slots.size()), 0);
        if (count > m_slots.size()) {
            m_slots.resize(count);
            m_objects.resize(count);
            m_isChanged.resize(count, 0);
        }
        m_size = 0;
        for (const DrawItem& item : queue.items()) {
            if (!accepts(item)) continue;
            m_seen[item.sequence] = 1;
            m_size++;
            if (!same(item.sequence, item)) assign(item.sequence, item);
        }
        for (std::size_t i = 0; i < m_slots.size(); i++) {
            if (m_seen[i] || m_slots[i].mesh == kNone) continue;
            release(m_slots[i]);
            m_slots[i] = {};
            m_groupsChanged = true;
        }
    }

    // --- What the GPU gets ---

    void GpuScene::refresh() {
        for (auto& [entry, users, hash] : m_meshes.slots) {
            if (users == 0) continue;
            const GpuMesh& mesh = *entry.mesh;
            const glm::vec4 bounds(mesh.boundsCenter, mesh.boundsRadius);
            if (entry.vertices == mesh.vertexBuffer() && entry.indices == mesh.indexBuffer() &&
                entry.indexCount == mesh.indexCount && entry.firstIndex == mesh.firstIndex &&
                entry.vertexOffset == mesh.vertexOffset && entry.bounds == bounds)
                continue;
            entry = {&mesh,           mesh.vertexBuffer(), mesh.indexBuffer(),
                     mesh.indexCount, mesh.firstIndex,     mesh.vertexOffset,
                     bounds};
            m_groupsChanged = true;
        }
        if (m_materialTable.size() != m_materials.slots.size()) m_materialsChanged = true;
        m_materialTable.resize(m_materials.slots.size());
        for (std::size_t i = 0; i < m_materialTable.size(); i++) {
            if (m_materials.slots[i].users == 0) continue;
            const MeshMaterial& m = m_materials.slots[i].value.material;
            int flags = 0; // As in mesh_shading.glsl
            if (m.shading == Shading::Pbr) flags |= 1;
            if (readable(m.normalTexture)) flags |= 2;
            if (readable(m.occlusionTexture)) flags |= 4;
            if (!m.receivesDecals) flags |= 8;
            const Material row{glm::vec4(m.detailScale, m.detailStrength, 0.0f, 0.0f), m.flash,
                               glm::vec4(m.metallic, m.roughness, m.normalScale, m.occlusionStrength),
                               glm::vec4(m.emissive, float(flags))};
            Material& last = m_materialTable[i];
            if (last.detail == row.detail && last.flash == row.flash && last.pbr == row.pbr &&
                last.emissive == row.emissive)
                continue;
            last = row;
            m_materialsChanged = true;
        }
    }

    void GpuScene::rebuild() {
        // The groups by what they bind, in the order in which each binding is first seen
        using Key = std::tuple<MeshPass, std::uint32_t, SDL_GPUBuffer*, SDL_GPUBuffer*>;
        std::map<Key, std::size_t> batchOf;
        std::vector<std::vector<std::uint32_t>> members;
        for (const MeshPass pass : {MeshPass::Opaque, MeshPass::Cutout}) {
            for (std::uint32_t i = 0; i < m_groups.slots.size(); i++) {
                const auto& [group, users, hash] = m_groups.slots[i];
                if (users == 0 || group.pass != pass) continue;
                const MeshEntry& mesh = m_meshes.slots[group.mesh].value;
                if (!mesh.vertices || !mesh.indices || mesh.indexCount == 0) continue; // Became empty
                const auto [it, inserted] =
                    batchOf.emplace(Key{pass, group.surface, mesh.vertices, mesh.indices}, members.size());
                if (inserted) members.emplace_back();
                members[it->second].push_back(i);
            }
        }

        std::vector<std::uint32_t> drawOf(m_groups.slots.size(), kNone);
        m_draws.clear();
        m_batches.clear();
        std::uint32_t entries = 0;
        for (const std::vector<std::uint32_t>& groups : members) {
            Batch batch;
            batch.firstCommand = static_cast<std::uint32_t>(m_draws.size());
            batch.commandCount = static_cast<std::uint32_t>(groups.size());
            for (const std::uint32_t index : groups) {
                const Group& group = m_groups.slots[index].value;
                const MeshEntry& mesh = m_meshes.slots[group.mesh].value;
                batch.mesh = mesh.mesh;
                batch.pass = group.pass;
                drawOf[index] = static_cast<std::uint32_t>(m_draws.size());
                m_draws.push_back({mesh.bounds, mesh.indexCount, mesh.firstIndex, mesh.vertexOffset, entries,
                                   m_groups.slots[index].users, group.pass == MeshPass::Opaque ? 1u : 0u,
                                   glm::uvec2(0)});
                entries += m_groups.slots[index].users;
            }
            const Surface& surface = m_surfaces.slots[m_groups.slots[groups.front()].value.surface].value;
            batch.texture = surface.textures[0];
            batch.material.metallicRoughnessTexture = surface.textures[1];
            batch.material.normalTexture = surface.textures[2];
            batch.material.occlusionTexture = surface.textures[3];
            batch.material.emissiveTexture = surface.textures[4];
            batch.material.doubleSided = surface.doubleSided;
            batch.material.sampler = surface.sampler;
            batch.material.mapSampler = surface.mapSampler;
            m_batches.push_back(batch);
        }

        m_entries.resize(entries);
        std::vector<std::uint32_t> next(m_draws.size());
        for (std::size_t i = 0; i < m_draws.size(); i++) next[i] = m_draws[i].firstEntry;
        for (std::uint32_t id = 0; id < m_slots.size(); id++) {
            if (m_slots[id].mesh == kNone) continue;
            const std::uint32_t draw = drawOf[m_slots[id].group];
            if (draw != kNone) m_entries[next[draw]++] = {id, draw};
        }
    }

    bool GpuScene::reserve(Storage& storage, std::size_t count, std::size_t bytes,
                           SDL_GPUBufferUsageFlags usage) {
        if (storage.buffer && count <= storage.capacity) return true;
        std::size_t capacity = std::max<std::size_t>(storage.capacity, 64);
        while (capacity < count) capacity *= 2;
        if (capacity * bytes > 0xffffffffu) {
            MGE_LOG_ERROR("Graphics", "GpuScene: too many objects (", count, ")");
            return false;
        }
        GpuBuffer grown = m_device.createBuffer(usage, static_cast<std::uint32_t>(capacity * bytes));
        if (!grown) return false; // Logged by the device
        storage.buffer = std::move(grown);
        storage.capacity = static_cast<std::uint32_t>(capacity);
        return true;
    }

    bool GpuScene::upload(CommandBuffer& cmd, bool objectsInUse) {
        constexpr SDL_GPUBufferUsageFlags kCompute = SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ;
        constexpr SDL_GPUBufferUsageFlags kVertex = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
        struct Range {
            const GpuBuffer* buffer;
            const void* data;
            std::uint32_t offset;
            std::uint32_t bytes;
            bool cycle;
        };
        std::vector<Range> ranges;
        const std::size_t objects = m_objects.size();
        if (!m_changed.empty()) {
            // The draws recorded in this frame still need the old ones: a new copy of all then
            bool all = objectsInUse || !m_objectBuffer.buffer || objects > m_objectBuffer.capacity ||
                       m_changed.size() * 2 > objects;
            if (!reserve(m_objectBuffer, objects, sizeof(Object), kCompute | kVertex)) return false;
            if (!all) {
                std::sort(m_changed.begin(), m_changed.end());
                std::vector<std::pair<Id, Id>> runs; // First and last
                for (const Id id : m_changed) {
                    if (!runs.empty() && id <= runs.back().second + 8) {
                        runs.back().second = id;
                    } else {
                        runs.emplace_back(id, id);
                    }
                }
                all = runs.size() > kMaxRanges;
                for (const auto& [first, last] : runs) {
                    if (all) break;
                    ranges.push_back({&m_objectBuffer.buffer, &m_objects[first],
                                      static_cast<std::uint32_t>(first * sizeof(Object)),
                                      static_cast<std::uint32_t>((last - first + 1) * sizeof(Object)),
                                      false});
                }
            }
            if (all)
                ranges.push_back({&m_objectBuffer.buffer, m_objects.data(), 0,
                                  static_cast<std::uint32_t>(objects * sizeof(Object)), true});
        }
        if (m_materialsChanged && !m_materialTable.empty()) {
            if (!reserve(m_materialBuffer, m_materialTable.size(), sizeof(Material), kVertex)) return false;
            ranges.push_back({&m_materialBuffer.buffer, m_materialTable.data(), 0,
                              static_cast<std::uint32_t>(m_materialTable.size() * sizeof(Material)), true});
        }
        if (m_groupsChanged) {
            if (!reserve(m_entryBuffer, m_entries.size(), sizeof(glm::uvec2), kCompute) ||
                !reserve(m_drawBuffer, m_draws.size(), sizeof(Draw), kCompute))
                return false;
            ranges.push_back({&m_entryBuffer.buffer, m_entries.data(), 0,
                              static_cast<std::uint32_t>(m_entries.size() * sizeof(glm::uvec2)), true});
            ranges.push_back({&m_drawBuffer.buffer, m_draws.data(), 0,
                              static_cast<std::uint32_t>(m_draws.size() * sizeof(Draw)), true});
        }
        if (ranges.empty()) return true;

        std::size_t bytes = 0;
        for (const Range& range : ranges) bytes += range.bytes;
        if (bytes > 0xffffffffu) return false;
        if (!m_staging || bytes > m_stagingBytes) {
            const auto size =
                static_cast<std::uint32_t>(std::min<std::size_t>(bytes + bytes / 2, 0xffffffffu));
            m_staging = m_device.createTransferBuffer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, size);
            m_stagingBytes = m_staging ? size : 0;
        }
        void* mapped = m_staging ? SDL_MapGPUTransferBuffer(m_device.get(), m_staging.get(), true) : nullptr;
        if (!mapped) return false;
        std::uint32_t at = 0;
        for (const Range& range : ranges) {
            std::memcpy(static_cast<std::uint8_t*>(mapped) + at, range.data, range.bytes);
            at += range.bytes;
        }
        SDL_UnmapGPUTransferBuffer(m_device.get(), m_staging.get());
        CopyPass copy = cmd.beginCopyPass();
        at = 0;
        for (const Range& range : ranges) {
            const SDL_GPUTransferBufferLocation source{m_staging.get(), at};
            const SDL_GPUBufferRegion destination{range.buffer->get(), range.offset, range.bytes};
            SDL_UploadToGPUBuffer(copy.get(), &source, &destination, range.cycle);
            at += range.bytes;
            if (range.buffer == &m_objectBuffer.buffer)
                m_uploads.objects += range.bytes / static_cast<std::uint32_t>(sizeof(Object));
        }
        if (m_groupsChanged) m_uploads.rebuilds++;
        for (const Id id : m_changed) m_isChanged[id] = 0;
        m_changed.clear();
        m_materialsChanged = m_groupsChanged = false;
        return true;
    }

    // --- Each view ---

    bool GpuScene::reserveViews(const glm::uvec2& viewport) {
        constexpr SDL_GPUBufferUsageFlags kReadWrite =
            SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE;
        const auto entries = static_cast<std::uint32_t>(m_entries.size());
        glm::uvec2 size = (viewport + kCell - 1u) / kCell;
        std::size_t cells = std::size_t(size.x) * size.y;
        while (size.x > 1 || size.y > 1) {
            size = (size + 1u) / 2u;
            cells += std::size_t(size.x) * size.y;
        }
        const glm::uvec2 depthSize = glm::max(m_depthSize, viewport);
        if (m_depthReadable && (!m_depth || depthSize != m_depthSize)) {
            m_depth = m_device.createDepthTarget(depthSize.x, depthSize.y, true);
            if (!m_depth) return false;
            m_depthSize = depthSize;
        }
        return reserve(m_blocks, groupsFor(entries, kBlock) + 1, kBlockBytes, kReadWrite) &&
               reserve(m_visible, entries, sizeof(std::uint32_t),
                       SDL_GPU_BUFFERUSAGE_VERTEX | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE) &&
               reserve(m_commands, m_draws.size(), kCommandWords * sizeof(std::uint32_t),
                       SDL_GPU_BUFFERUSAGE_INDIRECT | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE) &&
               reserve(m_pyramid, cells, sizeof(float), kReadWrite);
    }

    void GpuScene::runCull(CommandBuffer& cmd, const glm::mat4& viewProjection, const glm::uvec2& viewport,
                           bool occluders, bool occluded) {
        const auto entries = static_cast<std::uint32_t>(m_entries.size());
        const auto draws = static_cast<std::uint32_t>(m_draws.size());
        const std::uint32_t blocks = groupsFor(entries, kBlock);
        {
            CullParams params;
            params.viewProjection = viewProjection;
            const Frustum frustum = Frustum::fromViewProjection(viewProjection);
            for (std::size_t i = 0; i < params.planes.size(); i++) {
                const Plane& plane = frustum.planes()[i];
                params.planes[i] = glm::vec4(plane.normal, plane.d);
            }
            params.count = glm::uvec4(entries, occluders ? 1u : 0u, occluded ? 1u : 0u, 0u);
            params.options =
                glm::vec4(glm::vec2(viewport), occluderSize, depthTolerance(m_device.depthFormat()));
            ComputePass pass = cmd.beginComputePass(m_blocks.buffer, true);
            pass.bindPipeline(m_cullPipeline);
            pass.bindStorageBuffers(0, {m_objectBuffer.buffer.get(), m_entryBuffer.buffer.get(),
                                        m_drawBuffer.buffer.get(), m_pyramid.buffer.get()});
            pass.pushUniform(0, params);
            pass.dispatch(blocks);
        }
        {
            ComputePass pass = cmd.beginComputePass(m_blocks.buffer);
            pass.bindPipeline(m_countPipeline);
            pass.pushUniform(0, glm::uvec4(blocks, 0u, 0u, 0u));
            pass.dispatch(1);
        }
        {
            ComputePass pass = cmd.beginComputePass(m_visible.buffer, true);
            pass.bindPipeline(m_listPipeline);
            pass.bindStorageBuffers(0, {m_entryBuffer.buffer.get(), m_blocks.buffer.get()});
            pass.dispatch(blocks);
        }
        {
            ComputePass pass = cmd.beginComputePass(m_commands.buffer, true);
            pass.bindPipeline(m_commandPipeline);
            pass.bindStorageBuffers(0, {m_drawBuffer.buffer.get(), m_blocks.buffer.get()});
            pass.pushUniform(0, glm::uvec4(draws, 0u, 0u, 0u));
            pass.dispatch(groupsFor(draws, 64));
        }
    }

    void GpuScene::drawPyramid(CommandBuffer& cmd, const glm::mat4& viewProjection,
                               const glm::uvec2& viewport) {
        SDL_GPUDepthStencilTargetInfo target{};
        target.texture = m_depth.get();
        target.clear_depth = 1.0f;
        target.load_op = SDL_GPU_LOADOP_CLEAR;
        target.store_op = SDL_GPU_STOREOP_STORE;
        target.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
        target.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
        target.cycle = true;
        {
            RenderPass pass(SDL_BeginGPURenderPass(cmd.get(), nullptr, 0, &target));
            if (!pass) return;
            const SDL_GPUViewport area{0.0f, 0.0f, float(viewport.x), float(viewport.y), 0.0f, 1.0f};
            const SDL_Rect scissor{0, 0, int(viewport.x), int(viewport.y)};
            SDL_SetGPUViewport(pass.get(), &area);
            SDL_SetGPUScissor(pass.get(), &scissor);
            SDL_PushGPUVertexUniformData(cmd.get(), 0, &viewProjection, sizeof(viewProjection));
            const GpuGraphicsPipeline* bound = nullptr;
            for (const Batch& batch : m_batches) {
                if (batch.pass != MeshPass::Opaque) continue;
                const GpuGraphicsPipeline& pipeline =
                    batch.material.doubleSided ? m_doubleSidedOccluders : m_occluders;
                if (bound != &pipeline) SDL_BindGPUGraphicsPipeline(pass.get(), pipeline.get());
                bound = &pipeline;
                draw(pass.get(), batch);
            }
        }
        glm::uvec2 size = (viewport + kCell - 1u) / kCell;
        {
            ComputePass pass = cmd.beginComputePass(m_pyramid.buffer, true);
            pass.bindPipeline(m_depthPipeline);
            const SDL_GPUTextureSamplerBinding depth{m_depth.get(), m_nearest.get()};
            pass.bindSamplers(0, &depth, 1);
            pass.pushUniform(0, glm::uvec4(viewport, 0u, 0u));
            pass.dispatch(groupsFor(size.x, 8), groupsFor(size.y, 8));
        }
        std::uint32_t begin = 0;
        while (size.x > 1 || size.y > 1) { // Each reads what the one before wrote: a pass of its own
            ComputePass pass = cmd.beginComputePass(m_pyramid.buffer);
            pass.bindPipeline(m_pyramidPipeline);
            pass.pushUniform(0, glm::uvec4(size, begin, 0u));
            begin += size.x * size.y;
            size = (size + 1u) / 2u;
            pass.dispatch(groupsFor(size.x, 8), groupsFor(size.y, 8));
        }
    }

    bool GpuScene::cull(CommandBuffer& frame, const glm::mat4& viewProjection, const glm::uvec2& viewport) {
        if (!valid() || !frame) return false;
        refresh();
        if (m_groupsChanged) rebuild();
        if (m_entries.empty()) return true;
        const bool occluded = occlusion && m_depthReadable && viewport.x > 0 && viewport.y > 0;
        CommandBuffer cmd = m_device.acquireCommandBuffer();
        if (!cmd || !upload(cmd, frame.serial() == m_lastFrame) ||
            !reserveViews(occluded ? viewport : glm::uvec2(1))) {
            MGE_LOG_ERROR("Graphics", "GpuScene: no memory for ", m_entries.size(), " objects");
            return false;
        }
        m_lastFrame = frame.serial();
        if (occluded) {
            runCull(cmd, viewProjection, viewport, true, false);
            drawPyramid(cmd, viewProjection, viewport);
        }
        runCull(cmd, viewProjection, viewport, false, occluded);
        return frame.submitBefore(cmd, "culling");
    }

    void GpuScene::draw(SDL_GPURenderPass* pass, const Batch& batch) const {
        const SDL_GPUBufferBinding vertices[2] = {{batch.mesh->vertexBuffer(), 0},
                                                  {m_visible.buffer.get(), 0}};
        const SDL_GPUBufferBinding indices{batch.mesh->indexBuffer(), 0};
        SDL_GPUBuffer* const storage[2] = {m_objectBuffer.buffer.get(), m_materialBuffer.buffer.get()};
        SDL_BindGPUVertexBuffers(pass, 0, vertices, 2);
        SDL_BindGPUIndexBuffer(pass, &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        SDL_BindGPUVertexStorageBuffers(pass, 0, storage, 2);
        SDL_DrawGPUIndexedPrimitivesIndirect(
            pass, m_commands.buffer.get(),
            batch.firstCommand * static_cast<std::uint32_t>(sizeof(SDL_GPUIndexedIndirectDrawCommand)),
            batch.commandCount);
    }

    GpuScene::Uploads GpuScene::takeUploads() {
        return std::exchange(m_uploads, {});
    }

    GpuScene::Drawn GpuScene::readDrawn() const {
        Drawn drawn;
        if (m_draws.empty() || !m_commands.buffer) return drawn;
        std::vector<SDL_GPUIndexedIndirectDrawCommand> commands(m_draws.size());
        const std::vector<std::uint8_t> bytes =
            m_device.downloadBuffer(m_commands.buffer, commands.size() * sizeof(commands[0]));
        if (bytes.size() != commands.size() * sizeof(commands[0])) return drawn;
        std::memcpy(commands.data(), bytes.data(), bytes.size());
        for (const SDL_GPUIndexedIndirectDrawCommand& command : commands) {
            drawn.objects += command.num_instances;
            drawn.triangles += std::uint64_t(command.num_instances) * (command.num_indices / 3);
        }
        return drawn;
    }

} // namespace mge

#include <mge/graphics/InstanceBuffer.h>

#include <mge/core/Log.h>

#include <algorithm>
#include <map>
#include <tuple>

namespace mge {

    namespace {
        constexpr std::uint32_t kInitialInstances = 1024;

        GpuBuffer createInstanceBuffer(GpuDevice& device, std::uint32_t count) {
            return device.createBuffer(SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ,
                                       count * static_cast<std::uint32_t>(sizeof(MeshInstance)));
        }
    } // namespace

    Sphere worldBounds(const GpuMesh& mesh, const glm::mat4& model) {
        const float scale = std::max({glm::length(glm::vec3(model[0])), glm::length(glm::vec3(model[1])),
                                      glm::length(glm::vec3(model[2]))});
        return {glm::vec3(model * glm::vec4(mesh.boundsCenter, 1.0f)), mesh.boundsRadius * scale};
    }

    InstanceBuffer::InstanceBuffer(GpuDevice& device) : m_device(device) {
        m_buffer = createInstanceBuffer(device, kInitialInstances);
        if (!m_buffer) {
            MGE_LOG_ERROR("Graphics", "Failed to create the instance buffer");
            return;
        }
        m_capacity = kInitialInstances;
    }

    std::uint32_t InstanceBuffer::add(const MeshInstance& instance) {
        m_instances.push_back(instance);
        return static_cast<std::uint32_t>(m_instances.size() - 1);
    }

    bool InstanceBuffer::addCulled(const Frustum& frustum, const GpuMesh& mesh, const glm::mat4& model,
                                   const glm::vec4& tint) {
        if (mesh.boundsRadius > 0.0f && !frustum.intersects(worldBounds(mesh, model))) return false;
        m_instances.push_back({model, tint, glm::vec4(0.0f)});
        return true;
    }

    bool InstanceBuffer::addCulled(const Frustum& frustum, const OcclusionBuffer& occlusion,
                                   const GpuMesh& mesh, const glm::mat4& model, const glm::vec4& tint) {
        if (mesh.boundsRadius > 0.0f) {
            const Sphere bounds = worldBounds(mesh, model);
            if (!frustum.intersects(bounds) || !occlusion.isVisible(bounds)) return false;
        }
        m_instances.push_back({model, tint, glm::vec4(0.0f)});
        return true;
    }

    bool InstanceBuffer::upload() {
        if (m_instances.empty()) return true;
        const auto count = static_cast<std::uint32_t>(m_instances.size());
        if (count > m_capacity) {
            std::uint32_t capacity = std::max(m_capacity, kInitialInstances);
            while (capacity < count) capacity *= 2;
            GpuBuffer grown = createInstanceBuffer(m_device, capacity);
            if (!grown) {
                MGE_LOG_ERROR("Graphics", "Failed to grow the instance buffer to ", capacity, " instances");
                return false;
            }
            m_buffer = std::move(grown);
            m_capacity = capacity;
        }
        return m_device.uploadToBuffer(m_buffer, m_instances.data(),
                                       count * std::uint32_t(sizeof(MeshInstance)), true);
    }

    std::vector<InstanceBatch> batchQueue(const RenderQueue& queue, std::vector<MeshInstance>& instances,
                                          float cellSize) {
        std::vector<InstanceBatch> batches;
        // Material: index below; cell: the grid cell of the bounds centre (#452), all zero when not split
        using Key = std::tuple<const GpuMesh*, const Texture2D*, int, std::size_t, int, int, int>;
        std::vector<MeshMaterial> materials;
        // Opaque/cutout: group, then emit groups in order of first appearance
        std::map<Key, std::size_t> groupOf;
        std::vector<std::vector<const DrawItem*>> groups;
        std::vector<const DrawItem*> transparent;
        std::vector<const DrawItem*> morphed; // Opaque/cutout with morph targets: single draws
        for (const DrawItem& item : queue.items()) {
            if (!item.mesh || item.mesh->empty()) continue;
            if (item.pass == MeshPass::Transparent) {
                transparent.push_back(&item);
                continue;
            }
            if (item.morph.count > 0) {
                morphed.push_back(&item);
                continue;
            }
            const auto material = std::find(materials.begin(), materials.end(), item.material);
            const std::size_t materialIndex = std::size_t(material - materials.begin());
            if (material == materials.end()) materials.push_back(item.material);
            glm::ivec3 cell(0);
            if (cellSize > 0.0f)
                cell = glm::ivec3(glm::floor(worldBounds(*item.mesh, item.model).center / cellSize));
            const Key key{item.mesh, item.texture, int(item.pass), materialIndex, cell.x, cell.y, cell.z};
            auto [it, inserted] = groupOf.emplace(key, groups.size());
            if (inserted) groups.emplace_back();
            groups[it->second].push_back(&item);
        }
        // Opaque groups before cutout groups (the pass order), each keeping first-appearance order
        for (int pass : {int(MeshPass::Opaque), int(MeshPass::Cutout)}) {
            for (const auto& group : groups) {
                if (int(group.front()->pass) != pass) continue;
                InstanceBatch b;
                b.mesh = group.front()->mesh;
                b.texture = group.front()->texture;
                b.pass = group.front()->pass;
                b.material = group.front()->material;
                b.first = static_cast<std::uint32_t>(instances.size());
                b.count = static_cast<std::uint32_t>(group.size());
                for (const DrawItem* item : group)
                    instances.push_back({item->model, glm::vec4(1.0f), glm::vec4(0.0f)});
                batches.push_back(b);
            }
        }
        std::stable_sort(morphed.begin(), morphed.end(),
                         [](const DrawItem* a, const DrawItem* b) { return a->pass < b->pass; });
        for (const std::vector<const DrawItem*>* singles : {&morphed, &transparent})
            for (const DrawItem* item : *singles) {
                InstanceBatch b;
                b.mesh = item->mesh;
                b.texture = item->texture;
                b.pass = item->pass;
                b.material = item->material;
                b.instanced = false;
                b.count = 1;
                b.model = item->model;
                b.morph = item->morph;
                batches.push_back(b);
            }
        return batches;
    }

} // namespace mge

#pragma once

#include <mge/core/math/Geometry.h>
#include <mge/core/math/OcclusionBuffer.h>
#include <mge/gpu/GpuDevice.h>
#include <mge/graphics/RenderQueue.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

// GPU instancing (#214): many copies of one mesh in one draw. Per frame:
//   instances.clear();
//   first = instances.size(); instances.addCulled(frustum, mesh, model, tint) …  // or add()
//   instances.upload();                                                            // before
//   MeshRenderer::begin renderer.drawInstanced(mesh, instances, first, instances.size() - first, texture);
// RenderQueue users get batching for free: batchQueue() turns the queue into instanced batches.
namespace mge {

    // One instance: 96 bytes (std430 in mesh_instanced.vert)
    struct MeshInstance {
        glm::mat4 model{1.0f};
        glm::vec4 tint{1.0f};   // × vertex colour
        glm::vec4 custom{0.0f}; // Free for custom shaders
    };

    // World-space bounding sphere of a mesh placed with `model` (GpuMesh bounds × the largest axis scale)
    Sphere worldBounds(const GpuMesh& mesh, const glm::mat4& model);

    // CPU list + GPU storage buffer of instances (grows; cycles on upload like JointPalette)
    class InstanceBuffer {
    public:
        explicit InstanceBuffer(GpuDevice& device);
        bool valid() const { return static_cast<bool>(m_buffer); }

        void clear() { m_instances.clear(); }
        std::uint32_t add(const MeshInstance& instance); // Returns its index
        // Adds only when the mesh's bounds at `model` intersect the frustum; returns whether it was added
        bool addCulled(const Frustum& frustum, const GpuMesh& mesh, const glm::mat4& model,
                       const glm::vec4& tint = glm::vec4(1.0f));
        // Also skips instances hidden behind the occluders of `occlusion` (#367)
        bool addCulled(const Frustum& frustum, const OcclusionBuffer& occlusion, const GpuMesh& mesh,
                       const glm::mat4& model, const glm::vec4& tint = glm::vec4(1.0f));
        bool upload(); // Copy pass: call before MeshRenderer::begin

        std::uint32_t size() const { return static_cast<std::uint32_t>(m_instances.size()); }
        const std::vector<MeshInstance>& instances() const { return m_instances; }
        std::vector<MeshInstance>& instances() { return m_instances; }
        const GpuBuffer& buffer() const { return m_buffer; }
        std::uint32_t capacity() const { return m_capacity; }

    private:
        GpuDevice& m_device;
        std::vector<MeshInstance> m_instances;
        GpuBuffer m_buffer;
        std::uint32_t m_capacity = 0;
    };

    // A run of queue items drawn with one call: instanced (count ≥ 1 instances from `first`) or a single
    // transparent item (instanced = false: drawn with draw() to keep back-to-front order)
    struct InstanceBatch {
        const GpuMesh* mesh = nullptr;
        const Texture2D* texture = nullptr;
        MeshPass pass = MeshPass::Opaque;
        MeshMaterial material;
        std::uint32_t first = 0;
        std::uint32_t count = 0;
        bool instanced = true;
        glm::mat4 model{1.0f}; // instanced = false
        MorphDraw morph{};     // instanced = false: a morphed item (#368)
    };

    // Groups a sorted RenderQueue: opaque and cutout items sharing mesh, texture and material become one
    // instanced batch each (in order of first appearance, so front-to-back is kept between groups);
    // morphed items (#368) and transparent items (back-to-front) stay single draws, after the instanced
    // batches. Instances are appended to `instances`.
    // cellSize > 0 also splits groups by the world-space grid cell (of that size) holding each item's bounds
    // centre (#452): an instanced draw takes the local lights that reach the sphere around all its
    // instances, so a batch spanning a whole level picks its 8 lights among every light of the level. With
    // local lights, use about twice their range; 0 (default) groups across any distance.
    std::vector<InstanceBatch> batchQueue(const RenderQueue& queue, std::vector<MeshInstance>& instances,
                                          float cellSize = 0.0f);

} // namespace mge

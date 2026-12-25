#pragma once

#include <mge/gpu/GpuDevice.h>

#include <cstdint>

namespace mge {

    // A mesh that changes every frame: ropes and cloths (#512, buildSoftBodyMesh), trails, water. It keeps
    // its buffers, and makes larger ones only when the mesh outgrows them. Per frame:
    //   sheet.update(meshData);                    // before MeshRenderer::begin
    //   renderer.draw(sheet.mesh(), glm::mat4(1.0f), texture);
    // Release it before the device, like a GpuMesh.
    class DynamicMesh {
    public:
        // Copy pass. An empty mesh draws nothing. False if it failed: the mesh is empty then.
        bool update(GpuDevice& device, const MeshData& data);

        const GpuMesh& mesh() const { return m_mesh; }

    private:
        GpuMesh m_mesh;
        GpuTransferBuffer m_staging;
        std::uint32_t m_vertexCapacity = 0;
        std::uint32_t m_indexCapacity = 0;
    };

} // namespace mge

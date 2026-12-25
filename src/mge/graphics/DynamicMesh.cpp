#include <mge/graphics/DynamicMesh.h>

#include <mge/core/Log.h>
#include <mge/gpu/CommandBuffer.h>

#include <algorithm>
#include <cstring>

namespace mge {

    bool DynamicMesh::update(GpuDevice& device, const MeshData& data) {
        m_mesh.vertexCount = 0;
        m_mesh.indexCount = 0;
        if (data.indices.empty()) {
            return true;
        }
        const std::size_t count = data.vertexCount();
        if (data.normals.size() != count || data.colors.size() != count || data.uvs.size() != count) {
            MGE_LOG_ERROR("Graphics", "DynamicMesh: every vertex needs a normal, a color and a uv");
            return false;
        }
        const auto vertices = static_cast<std::uint32_t>(count);
        const auto indices = static_cast<std::uint32_t>(data.indices.size());
        if (vertices > m_vertexCapacity || indices > m_indexCapacity) {
            const std::uint32_t vertexCapacity = std::max(vertices, 2 * m_vertexCapacity);
            const std::uint32_t indexCapacity = std::max(indices, 2 * m_indexCapacity);
            const auto vertexBytes = vertexCapacity * static_cast<std::uint32_t>(sizeof(GpuVertex));
            const auto indexBytes = indexCapacity * static_cast<std::uint32_t>(sizeof(std::uint32_t));
            m_mesh.vertices = device.createBuffer(SDL_GPU_BUFFERUSAGE_VERTEX, vertexBytes);
            m_mesh.indices = device.createBuffer(SDL_GPU_BUFFERUSAGE_INDEX, indexBytes);
            m_staging =
                device.createTransferBuffer(SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, vertexBytes + indexBytes);
            const bool made = m_mesh.vertices && m_mesh.indices && m_staging;
            m_vertexCapacity = made ? vertexCapacity : 0;
            m_indexCapacity = made ? indexCapacity : 0;
            if (!made) {
                MGE_LOG_ERROR("Graphics", "DynamicMesh: no buffers for ", vertices, " vertices");
                return false;
            }
        }

        // `cycle`: the GPU may still be reading those of the frame before
        void* mapped = SDL_MapGPUTransferBuffer(device.get(), m_staging.get(), true);
        if (!mapped) {
            MGE_LOG_ERROR("Graphics", "DynamicMesh: failed to map the transfer buffer: ", SDL_GetError());
            return false;
        }
        const std::uint32_t vertexBytes = vertices * static_cast<std::uint32_t>(sizeof(GpuVertex));
        const std::uint32_t indexBytes = indices * static_cast<std::uint32_t>(sizeof(std::uint32_t));
        auto* bytes = static_cast<std::uint8_t*>(mapped);
        glm::vec3 low(data.positions[0]), high(data.positions[0]);
        for (std::uint32_t i = 0; i < vertices; ++i) {
            const GpuVertex vertex{data.positions[i], data.normals[i], data.colors[i], data.uvs[i]};
            std::memcpy(bytes + i * sizeof(GpuVertex), &vertex, sizeof(GpuVertex));
            low = glm::min(low, vertex.position);
            high = glm::max(high, vertex.position);
        }
        std::memcpy(bytes + vertexBytes, data.indices.data(), indexBytes);
        SDL_UnmapGPUTransferBuffer(device.get(), m_staging.get());

        CommandBuffer cmd = device.acquireCommandBuffer();
        if (!cmd) {
            return false;
        }
        {
            CopyPass copy = cmd.beginCopyPass();
            const SDL_GPUTransferBufferLocation vertexSource{m_staging.get(), 0};
            const SDL_GPUBufferRegion vertexTarget{m_mesh.vertices.get(), 0, vertexBytes};
            SDL_UploadToGPUBuffer(copy.get(), &vertexSource, &vertexTarget, true);
            const SDL_GPUTransferBufferLocation indexSource{m_staging.get(), vertexBytes};
            const SDL_GPUBufferRegion indexTarget{m_mesh.indices.get(), 0, indexBytes};
            SDL_UploadToGPUBuffer(copy.get(), &indexSource, &indexTarget, true);
        }
        if (!cmd.submit()) {
            return false;
        }
        m_mesh.vertexCount = vertices;
        m_mesh.indexCount = indices;
        m_mesh.boundsCenter = 0.5f * (low + high);
        m_mesh.boundsRadius = 0.5f * glm::length(high - low);
        return true;
    }

} // namespace mge

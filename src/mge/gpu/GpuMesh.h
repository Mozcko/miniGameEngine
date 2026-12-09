#pragma once

#include <mge/gpu/Handles.h>
#include <mge/procgen/MeshData.h>

#include <array>
#include <cstdint>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/type_precision.hpp>

namespace mge {

    // Interleaved vertex uploaded to the GPU: all MeshData attributes (including color, which the
    // OpenGL renderer never sent, KI#13). Shader locations: 0 position, 1 normal, 2 color, 3 uv.
    struct GpuVertex {
        glm::vec3 position;
        glm::vec3 normal;
        glm::vec4 color;
        glm::vec2 uv;
    };
    static_assert(sizeof(GpuVertex) == 48, "GpuVertex must be tightly packed (no padding)");

    // MeshData (separate arrays) → interleaved vertices
    std::vector<GpuVertex> interleave(const MeshData& mesh);

    // GpuVertex layout description for pipeline creation (buffer in slot 0)
    SDL_GPUVertexBufferDescription gpuVertexBufferDescription();
    std::array<SDL_GPUVertexAttribute, 4> gpuVertexAttributes();

    // Mesh on the GPU: vertices + indices (uint32, triangles)
    struct GpuMesh {
        GpuBuffer vertices;
        GpuBuffer indices;
        std::uint32_t vertexCount = 0;
        std::uint32_t indexCount = 0;
        // Bounding sphere in mesh space (uploadMesh fills it; radius 0 = unknown). Used to pick local lights
        glm::vec3 boundsCenter{0.0f};
        float boundsRadius = 0.0f;

        bool empty() const { return indexCount == 0; }
    };

    // Skinning attributes of one vertex (#201), in vertex buffer slot 1 next to GpuVertex: up to four
    // joint indices (into the skin's joints) and their weights
    struct GpuSkinVertex {
        glm::u16vec4 joints{0};
        glm::vec4 weights{0.0f};
    };
    static_assert(sizeof(GpuSkinVertex) == 24, "GpuSkinVertex must be tightly packed (no padding)");

    // GpuMesh plus the per-vertex skinning buffer (GpuDevice::uploadSkinnedMesh)
    struct GpuSkinnedMesh {
        GpuMesh mesh;
        GpuBuffer skin;

        bool empty() const { return mesh.empty() || !skin; }
    };

    // Slot 1 layout for skinned pipelines (GraphicsPipelineDesc::skinnedVertexInput)
    SDL_GPUVertexBufferDescription gpuSkinVertexBufferDescription();
    std::array<SDL_GPUVertexAttribute, 2> gpuSkinVertexAttributes();
}

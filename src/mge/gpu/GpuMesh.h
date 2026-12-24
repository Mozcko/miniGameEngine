#pragma once

#include <mge/gpu/Handles.h>
#include <mge/procgen/MeshData.h>

#include <array>
#include <cstdint>
#include <memory>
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

    // Buffers shared by several meshes (#448, GpuDevice::uploadMeshesPacked): one vertex, one index and,
    // for skinned meshes, one skin buffer (GpuSkinVertex, same vertex order as `vertices`)
    struct GpuMeshBuffers {
        GpuBuffer vertices;
        GpuBuffer indices;
        GpuBuffer skin;
    };

    // Mesh on the GPU: vertices + indices (uint32, triangles). Either it owns its buffers (`vertices`,
    // `indices`), or it is a range of buffers shared with other meshes (`shared`, from firstIndex with
    // vertexOffset added to every index). Draw through vertexBuffer()/indexBuffer(), which cover both.
    struct GpuMesh {
        GpuBuffer vertices;
        GpuBuffer indices;
        std::uint32_t vertexCount = 0;
        std::uint32_t indexCount = 0;
        // Bounding sphere in mesh space (uploadMesh fills it; radius 0 = unknown). Used to pick local lights
        glm::vec3 boundsCenter{0.0f};
        float boundsRadius = 0.0f;
        std::shared_ptr<const GpuMeshBuffers> shared; // Set for packed meshes (#448)
        std::uint32_t firstIndex = 0;                 // First index in indexBuffer()
        std::int32_t vertexOffset = 0;                // Added to each index (the mesh's first vertex)

        bool empty() const { return indexCount == 0; }
        SDL_GPUBuffer* vertexBuffer() const {
            return vertices ? vertices.get() : shared ? shared->vertices.get() : nullptr;
        }
        SDL_GPUBuffer* indexBuffer() const {
            return indices ? indices.get() : shared ? shared->indices.get() : nullptr;
        }
        // The shared skin buffer of a packed skinned mesh (nullptr otherwise)
        SDL_GPUBuffer* skinBuffer() const { return shared ? shared->skin.get() : nullptr; }
    };

    // The skin buffer to draw `mesh` with: `skin` when set, else the mesh's shared one (packed models)
    inline SDL_GPUBuffer* skinBufferOf(const GpuMesh& mesh, const GpuBuffer& skin) {
        return skin ? skin.get() : mesh.skinBuffer();
    }

    // Skinning attributes of one vertex (#201), in vertex buffer slot 1 next to GpuVertex: up to four
    // joint indices (into the skin's joints) and their weights
    struct GpuSkinVertex {
        glm::u16vec4 joints{0};
        glm::vec4 weights{0.0f};
    };
    static_assert(sizeof(GpuSkinVertex) == 24, "GpuSkinVertex must be tightly packed (no padding)");

    // Joints and weights → GpuSkinVertex, weights normalised to sum 1 (all zero → joint 0). Empty when the
    // sizes differ
    std::vector<GpuSkinVertex> skinVertices(const std::vector<glm::u16vec4>& joints,
                                            const std::vector<glm::vec4>& weights);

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

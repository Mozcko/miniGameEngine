#include <mge/gpu/GpuMesh.h>

#include <cstddef>

namespace mge {

    std::vector<GpuSkinVertex> skinVertices(const std::vector<glm::u16vec4>& joints,
                                            const std::vector<glm::vec4>& weights) {
        if (joints.size() != weights.size()) return {};
        std::vector<GpuSkinVertex> skin(joints.size());
        for (std::size_t i = 0; i < skin.size(); ++i) {
            // Weights normalised to sum 1 (exporters may leave them slightly off); all zero → joint 0
            const float sum = weights[i].x + weights[i].y + weights[i].z + weights[i].w;
            skin[i].joints = joints[i];
            skin[i].weights = sum > 0.0f ? weights[i] / sum : glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
        }
        return skin;
    }

    std::vector<GpuVertex> interleave(const MeshData& mesh) {
        std::vector<GpuVertex> vertices(mesh.vertexCount());
        for (std::size_t i = 0; i < vertices.size(); i++)
            vertices[i] = {mesh.positions[i], mesh.normals[i], mesh.colors[i], mesh.uvs[i]};
        return vertices;
    }

    SDL_GPUVertexBufferDescription gpuVertexBufferDescription() {
        SDL_GPUVertexBufferDescription desc{};
        desc.slot = 0;
        desc.pitch = sizeof(GpuVertex);
        desc.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
        return desc;
    }

    SDL_GPUVertexBufferDescription gpuSkinVertexBufferDescription() {
        SDL_GPUVertexBufferDescription desc{};
        desc.slot = 1;
        desc.pitch = sizeof(GpuSkinVertex);
        desc.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
        return desc;
    }

    std::array<SDL_GPUVertexAttribute, 2> gpuSkinVertexAttributes() {
        std::array<SDL_GPUVertexAttribute, 2> attributes{};
        attributes[0] = {4, 1, SDL_GPU_VERTEXELEMENTFORMAT_USHORT4,
                         static_cast<Uint32>(offsetof(GpuSkinVertex, joints))};
        attributes[1] = {5, 1, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4,
                         static_cast<Uint32>(offsetof(GpuSkinVertex, weights))};
        return attributes;
    }

    std::array<SDL_GPUVertexAttribute, 4> gpuVertexAttributes() {
        std::array<SDL_GPUVertexAttribute, 4> attributes{};
        attributes[0] = {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3,
                         static_cast<Uint32>(offsetof(GpuVertex, position))};
        attributes[1] = {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3,
                         static_cast<Uint32>(offsetof(GpuVertex, normal))};
        attributes[2] = {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4,
                         static_cast<Uint32>(offsetof(GpuVertex, color))};
        attributes[3] = {3, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2,
                         static_cast<Uint32>(offsetof(GpuVertex, uv))};
        return attributes;
    }
}

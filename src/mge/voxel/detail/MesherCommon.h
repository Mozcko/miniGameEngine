#pragma once

#include <mge/procgen/MeshData.h>
#include <mge/voxel/Block.h>
#include <mge/voxel/ChunkMesher.h>

#include <array>
#include <cstdint>

namespace mge::detail {

    struct FaceDef {
        glm::ivec3 offset; // Direction to the neighbour
        glm::vec3 normal;
        glm::vec3 corners[4]; // Unit cube, counter-clockwise when viewed from outside
        int axis;             // Normal axis (0 x, 1 y, 2 z)
    };

    // Same order as BlockFace. Corners: (uMin,vMin), (uMax,vMin), (uMax,vMax), (uMin,vMax)
    inline constexpr FaceDef kFaces[kBlockFaceCount] = {
        {{0, 0, 1}, {0, 0, 1}, {{0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}}, 2},   // Front +Z
        {{0, 0, -1}, {0, 0, -1}, {{1, 0, 0}, {0, 0, 0}, {0, 1, 0}, {1, 1, 0}}, 2}, // Back -Z
        {{-1, 0, 0}, {-1, 0, 0}, {{0, 0, 0}, {0, 0, 1}, {0, 1, 1}, {0, 1, 0}}, 0}, // Left -X
        {{1, 0, 0}, {1, 0, 0}, {{1, 0, 1}, {1, 0, 0}, {1, 1, 0}, {1, 1, 1}}, 0},   // Right +X
        {{0, 1, 0}, {0, 1, 0}, {{0, 1, 1}, {1, 1, 1}, {1, 1, 0}, {0, 1, 0}}, 1},   // Top +Y
        {{0, -1, 0}, {0, -1, 0}, {{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1}}, 1}, // Bottom -Y
    };

    using AoValues = std::array<int, 4>; // 0 (enclosed corner) .. 3 (open), per corner

    inline bool isFaceVisible(BlockId self, BlockId neighbor, const BlockRegistry& registry) {
        const BlockDesc& n = registry.get(neighbor);
        if (n.opaque && n.shape == BlockShape::Cube) return false;
        return registry.get(self).opaque || self != neighbor;
    }

    template <typename OccludesFn>
    inline AoValues computeAo(const glm::ivec3& pos, const FaceDef& face, bool enableAo,
                              OccludesFn&& occludes) {
        AoValues ao = {3, 3, 3, 3};
        if (!enableAo) return ao;
        const glm::ivec3 front = pos + face.offset;
        const int u = (face.axis + 1) % 3;
        const int v = (face.axis + 2) % 3;
        for (int i = 0; i < 4; i++) {
            glm::ivec3 du(0), dv(0);
            du[u] = face.corners[i][u] > 0.5f ? 1 : -1;
            dv[v] = face.corners[i][v] > 0.5f ? 1 : -1;
            const int side1 = occludes(front + du) ? 1 : 0;
            const int side2 = occludes(front + dv) ? 1 : 0;
            const int corner = occludes(front + du + dv) ? 1 : 0;
            ao[i] = (side1 && side2) ? 0 : 3 - (side1 + side2 + corner);
        }
        return ao;
    }

    inline glm::vec4 baseColor(const BlockDesc& desc, const ChunkMeshOptions& options) {
        return desc.textured() && !options.tintTextured ? glm::vec4(1.0f) : desc.color;
    }

    // Colour of a corner with the ambient occlusion `ao`
    inline glm::vec4 shadedColor(const glm::vec4& base, int ao, const ChunkMeshOptions& options) {
        const float shade = 1.0f - options.aoStrength * static_cast<float>(3 - ao) / 3.0f;
        return glm::vec4(glm::vec3(base) * shade, base.a);
    }

    // UVs of the corners of a quad with an atlas tile, (0, 0) without one
    inline void quadUvs(int tile, const ChunkMeshOptions& options, glm::vec2 (&uvs)[4]) {
        UvRect uv{glm::vec2(0.0f), glm::vec2(0.0f)};
        if (tile >= 0) uv = options.atlas.tileUv(tile);
        uvs[0] = uv.min;
        uvs[1] = {uv.max.x, uv.min.y};
        uvs[2] = uv.max;
        uvs[3] = {uv.min.x, uv.max.y};
    }

    inline void emitQuad(MeshData& mesh, const BlockDesc& desc, const FaceDef& face, int faceIndex,
                         const glm::vec3& worldPos, const glm::vec3& worldSize, const AoValues& ao,
                         const ChunkMeshOptions& options, std::vector<glm::vec3>* centroids = nullptr) {
        glm::vec2 uvs[4];
        quadUvs(desc.tiles[faceIndex], options, uvs);

        std::uint32_t idx[4];
        glm::vec3 centroid(0.0f);
        for (int i = 0; i < 4; i++) {
            const glm::vec4 color = shadedColor(baseColor(desc, options), ao[i], options);
            const glm::vec3 vertexPos = worldPos + face.corners[i] * worldSize;
            centroid += vertexPos;
            idx[i] = mesh.addVertex(vertexPos, face.normal, color, uvs[i]);
        }
        if (ao[0] + ao[2] < ao[1] + ao[3])
            mesh.addQuad(idx[1], idx[2], idx[3], idx[0]);
        else
            mesh.addQuad(idx[0], idx[1], idx[2], idx[3]);
        if (centroids) centroids->push_back(centroid * 0.25f);
    }

    inline void emitSkirtQuad(MeshData& mesh, const BlockDesc& desc, const FaceDef& face, int faceIndex,
                              const glm::vec3& worldPos, const glm::vec3& worldSize, float skirtDepth,
                              const ChunkMeshOptions& options) {
        glm::vec2 uvs[4];
        quadUvs(desc.tiles[faceIndex], options, uvs);

        std::uint32_t idx[4];
        for (int i = 0; i < 4; i++) {
            glm::vec3 c = worldPos + face.corners[i] * worldSize;
            if (face.corners[i].y > 0.5f) {
                c.y = worldPos.y;
            } else {
                c.y = worldPos.y - skirtDepth;
            }
            idx[i] = mesh.addVertex(c, face.normal, baseColor(desc, options), uvs[i]);
        }
        mesh.addQuad(idx[0], idx[1], idx[2], idx[3]);
    }

} // namespace mge::detail

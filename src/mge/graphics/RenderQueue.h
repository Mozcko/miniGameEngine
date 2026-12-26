#pragma once

#include <mge/gpu/GpuMesh.h>
#include <mge/graphics/MorphTargets.h>

#include <cstddef>
#include <cstdint>
#include <vector>

#include <glm/glm.hpp>

namespace mge {

    class Frustum;
    class JobSystem;
    class OcclusionBuffer;
    class Texture2D;

    // How a mesh is drawn (the enum order is the draw order)
    enum class MeshPass {
        Opaque,      // Depth test and write, no blending
        Cutout,      // Like Opaque, but discards pixels with alpha < 0.5 (leaves, plants)
        Transparent, // Alpha blending, depth test WITHOUT write (after opaque)
    };
    inline constexpr std::size_t kMeshPassCount = 3;

    // How MeshRenderer lights a draw (#363, ADR 0013)
    enum class Shading : std::uint8_t {
        Lambert, // Diffuse sun + hemisphere ambient: the procedural look (default)
        Pbr,     // glTF metallic-roughness: Cook-Torrance GGX for the sun and local lights
    };

    // Per-draw material. The base colour is the draw's texture × vertex colour.
    // Procedural detail (#34): world-space brightness noise, for solid-color meshes (untextured blocks)
    // which with greedy meshing produce large flat faces.
    // PBR (#363): metallic/roughness only matter with Shading::Pbr; the normal map, occlusion, emissive and
    // doubleSided work with both. Textures follow glTF (metallicRoughness: G = roughness, B = metallic;
    // occlusion: R) and multiply their factors; nullptr = the factor alone. They must outlive the frame.
    // How a mesh texture is sampled (#407). The default (nearest, clamp to edge, base level only) is the
    // engine's pixel-exact look for procedural and voxel textures.
    enum class TextureFilter : std::uint8_t {
        Nearest,
        Linear
    };
    enum class TextureWrap : std::uint8_t {
        ClampToEdge,
        Repeat,
        MirroredRepeat
    };
    struct TextureSampler {
        TextureFilter magFilter = TextureFilter::Nearest;
        TextureFilter minFilter = TextureFilter::Nearest;
        bool mipmaps = false; // Sample the mip chain (Texture2D with TextureOptions::mipmaps or KTX2 levels)
        TextureFilter mipFilter = TextureFilter::Linear; // Between mip levels (trilinear with Linear)
        float maxAnisotropy = 1.0f;                      // > 1 = anisotropic filtering (up to 16)
        TextureWrap wrapU = TextureWrap::ClampToEdge;
        TextureWrap wrapV = TextureWrap::ClampToEdge;

        // Filtered, tiled and mipmapped: photos, tiled architecture, close-up inspection
        static TextureSampler linearRepeat(float anisotropy = 1.0f) {
            TextureSampler s;
            s.magFilter = s.minFilter = TextureFilter::Linear;
            s.mipmaps = true;
            s.maxAnisotropy = anisotropy;
            s.wrapU = s.wrapV = TextureWrap::Repeat;
            return s;
        }
        // Packed description (sampler cache key)
        std::uint32_t key() const;
        bool operator==(const TextureSampler& o) const { return key() == o.key(); }
        bool operator!=(const TextureSampler& o) const { return key() != o.key(); }
    };

    struct MeshMaterial {
        float detailScale = 4.0f;    // Noise cells per world unit
        float detailStrength = 0.0f; // 0 = no detail; 0.1–0.3 = subtle
        // Flash: the lit colour is mixed toward flash.rgb by flash.a (0 = off, 1 = solid colour). For hit
        // flashes and highlights; it ignores lighting and fog
        glm::vec4 flash{0.0f};

        Shading shading = Shading::Lambert;
        float metallic = 0.0f;  // 0 = dielectric, 1 = metal
        float roughness = 1.0f; // 0 = mirror, 1 = fully rough
        glm::vec3 emissive{0.0f};
        float normalScale = 1.0f;       // Strength of the normal map's XY
        float occlusionStrength = 1.0f; // 0 = ignore the occlusion map
        bool doubleSided = false;       // No back-face culling; back faces are lit with the flipped normal
        bool receivesDecals = true;     // False: DecalSet leaves it as it is (#524), e.g. a character
        const Texture2D* metallicRoughnessTexture = nullptr;
        const Texture2D* normalTexture = nullptr; // Tangent space (OpenGL convention, +Y up), like glTF
        const Texture2D* occlusionTexture = nullptr;
        const Texture2D* emissiveTexture = nullptr;
        TextureSampler sampler;                                     // Base colour texture (#407)
        TextureSampler mapSampler = TextureSampler::linearRepeat(); // PBR maps

        // A PBR material with constant parameters (e.g. for procedural meshes)
        static MeshMaterial pbr(float metallic, float roughness,
                                const glm::vec3& emissive = glm::vec3(0.0f)) {
            MeshMaterial m;
            m.shading = Shading::Pbr;
            m.metallic = metallic;
            m.roughness = roughness;
            m.emissive = emissive;
            return m;
        }
        bool operator==(const MeshMaterial& o) const {
            return detailScale == o.detailScale && detailStrength == o.detailStrength && flash == o.flash &&
                   shading == o.shading && metallic == o.metallic && roughness == o.roughness &&
                   emissive == o.emissive && normalScale == o.normalScale &&
                   occlusionStrength == o.occlusionStrength && doubleSided == o.doubleSided &&
                   receivesDecals == o.receivesDecals &&
                   metallicRoughnessTexture == o.metallicRoughnessTexture &&
                   normalTexture == o.normalTexture && occlusionTexture == o.occlusionTexture &&
                   emissiveTexture == o.emissiveTexture && sampler == o.sampler && mapSampler == o.mapSampler;
        }
        bool operator!=(const MeshMaterial& o) const { return !(*this == o); }
    };

    // A mesh to draw in the frame
    struct DrawItem {
        const GpuMesh* mesh = nullptr;
        glm::mat4 model{1.0f};
        const Texture2D* texture = nullptr; // nullptr = white
        MeshPass pass = MeshPass::Opaque;
        glm::vec3 center{0.0f}; // World-space center (for sorting)
        MeshMaterial material{};
        MorphDraw morph{}; // Morph targets (#368): count > 0 → MeshRenderer::drawMorphed (never instanced)
        std::uint32_t sequence = 0; // Set by RenderQueue::add: how many it got before this one
        // Who this is, to find it in the last frame for its motion (MotionVectors, #523): any number that
        // stays with it, such as its entity. 0: whatever was in the same place
        std::uint64_t object = 0;
    };

    // Per-frame draw queue. sort() orders it for correct and fast rendering:
    //   1. by pass (opaque, cutout, transparent);
    //   2. opaque and cutout front-to-back (depth test rejects occluded fragments before shading);
    //   3. transparent back-to-front (alpha blending requires this order).
    // Sorting is per item center (e.g. a chunk); triangles within a mesh are not sorted.
    class RenderQueue {
    public:
        void add(const DrawItem& item);
        void clear() {
            m_items.clear();
            m_nextSequence = 0;
            m_revision = 0;
        }
        // depth = distance along the view direction: dot(center - cameraPosition, cameraForward)
        void sort(const glm::vec3& cameraPosition, const glm::vec3& cameraForward);
        // Removes items whose mesh bounds (GpuMesh::boundsCenter/Radius at the item's model matrix) are
        // outside `frustum` or hidden in `occlusion` (#367; either may be nullptr). Returns how many were
        // removed. `jobs` shares out the tests, with the same result (#497).
        std::size_t cull(const Frustum* frustum, const OcclusionBuffer* occlusion = nullptr,
                         JobSystem* jobs = nullptr);

        const std::vector<DrawItem>& items() const { return m_items; }
        std::size_t size() const { return m_items.size(); }
        // Two queues with the same revision and size have the same items, but for their order (GpuScene,
        // #521)
        std::uint64_t revision() const;

    private:
        std::vector<DrawItem> m_items;
        std::uint32_t m_nextSequence = 0;
        mutable std::uint64_t m_revision = 0; // 0: changed since the last one was given
    };
}

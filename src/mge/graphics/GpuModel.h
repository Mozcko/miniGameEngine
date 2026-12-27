#pragma once

#include <mge/core/anim/AnimationClip.h>
#include <mge/core/anim/Skeleton.h>
#include <mge/core/anim/SpringBones.h>
#include <mge/core/ecs/Entity.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/ecs/World.h>
#include <mge/core/math/Geometry.h>
#include <mge/gltf/GltfModel.h>
#include <mge/gpu/GpuDevice.h>
#include <mge/gpu/GpuMesh.h>
#include <mge/graphics/JointPalette.h>
#include <mge/graphics/MorphTargets.h>
#include <mge/graphics/RenderQueue.h>
#include <mge/graphics/Texture2D.h>
#include <mge/graphics/TextureCache.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace mge {

    class JobSystem;
    class MeshRenderer;
    class ShadowPass;

    // One uploaded draw primitive inside a GpuModelMesh. A model's primitives share buffers (#448): `mesh` is
    // a range of them (GpuMesh::shared), except for primitives with morph targets, which own theirs.
    struct GpuModelPrimitive {
        GpuMesh mesh;
        int textureIndex = -1; // Index into GpuModel::textures (-1 = untextured)
        MeshPass pass = MeshPass::Opaque;
        bool doubleSided = false;
        // The glTF material as PBR shading (#363): factors, maps (owned by GpuModel::textures) and
        // doubleSided
        MeshMaterial material;
        Aabb localBounds;
        // Skinning attributes (JOINTS_0/WEIGHTS_0) of an unpacked primitive (#201); packed skinned primitives
        // use mesh.skinBuffer(). Draw calls take either (skinBufferOf)
        GpuBuffer skin;
        GpuMorphTargets morph; // Morph target deltas when the primitive has targets (#368)

        bool skinned() const { return skinBufferOf(mesh, skin) != nullptr; }
    };

    // Uploaded mesh (one or more primitives) inside a GpuModel.
    struct GpuModelMesh {
        std::string name;
        std::vector<GpuModelPrimitive> primitives;
        std::vector<float> morphWeights;      // Default morph weights (#368; one per target)
        std::vector<std::string> targetNames; // Morph target names (glTF extras.targetNames)
        bool skinned =
            false; // A primitive has JOINTS_0/WEIGHTS_0 (set by modelStructure too, without GPU data)
        std::size_t morphTargetCount() const; // The largest of the primitives
    };

    // Scene-graph node preserved for ECS instantiation.
    struct GpuModelNode {
        std::string name;
        Transform transform;
        int meshIndex = -1;
        int skinIndex = -1;          // Into GpuModel::skins (#201)
        glm::mat4 modelMatrix{1.0f}; // The node's transform in model space (default scene)
        std::vector<int> children;
        std::vector<int> lodNodes;            // MSFT_lod: nodes with the coarser levels (#367)
        std::vector<float> lodScreenCoverage; // MSFT_screencoverage, one per level (may be empty)
    };

    // A glTF skin ready to animate (#201): its skeleton (joint order = the vertices' joint indices) and the
    // model's animations as clips for it
    struct GpuModelSkin {
        Skeleton skeleton;
        std::vector<AnimationClip> clips;
        int findClip(std::string_view name) const; // -1 if unknown
    };

    // GPU-resident representation of a loaded GltfModel (meshes + decoded Texture2D images + node hierarchy).
    // Move-only because it owns GpuMesh handles; textures are shared with other models loaded through the
    // same TextureCache (an entry is null when the image could not be loaded). Release (or call clear())
    // before GpuDevice destruction (e.g. in Application::onShutdown()).
    struct GpuModel {
        std::vector<std::shared_ptr<const Texture2D>> textures;
        std::vector<GpuModelMesh> meshes;
        std::vector<GpuModelNode> nodes;
        std::vector<int> rootNodes;
        std::vector<GpuModelSkin> skins;
        // Morph-weight animation of each glTF animation (#368), same indices as GpuModelSkin::clips; channels
        // keyed by node index (MorphWeights::node)
        std::vector<MorphClip> morphClips;

        bool empty() const { return meshes.empty() && nodes.empty(); }
        bool valid() const { return !empty(); }
        void clear();
    };

    // Uploads a CPU GltfModel to the GPU: decodes embedded/external images to Texture2D via stb_image,
    // bakes material baseColorFactor into vertex colors, uploads each primitive to GpuMesh, and maps
    // GltfAlphaMode to MeshPass (Opaque / Cutout / Transparent).
    // External image URIs are resolved relative to baseDir, or to model.sourceDir (set by loadGltfFile) when
    // baseDir is empty, so a .gltf with its textures next to it (e.g. KayKit packs) works without arguments.
    // Images go through `cache` when given, so models that share texture files share one GPU texture; without
    // it, a model only shares textures among its own images.
    // Materials become PBR MeshMaterials (#363): metallic/roughness, normal, occlusion and emissive maps,
    // doubleSided. Draws combine them with the component's material (modelMaterial()).
    GpuModel uploadModel(GpuDevice& device, const GltfModel& model, const std::filesystem::path& baseDir = {},
                         TextureCache* cache = nullptr);

    // The model without GPU data (#377): nodes, root nodes, skins and clips, morph clips, and meshes with
    // names, morph defaults and `skinned` but no primitives. Headless apps instantiate and animate it like an
    // uploaded model; draws of it draw nothing.
    GpuModel modelStructure(const GltfModel& model);

    // The material a model primitive is drawn with: the primitive's glTF material (#363), with the procedural
    // detail and flash of `entity` (the component's MeshMaterial); useModelMaterial = false → `entity` alone
    // (the pre-PBR look). Primitives without a glTF material keep Lambert shading
    MeshMaterial modelMaterial(const GpuModelPrimitive& primitive, const MeshMaterial& entity,
                               bool useModelMaterial = true);

    // ECS drawable component referencing one mesh inside a GpuModel.
    // The GpuModel must outlive entities that reference it and be released before GpuDevice shuts down.
    struct ModelMeshComponent {
        const GpuModel* model = nullptr;
        int meshIndex = -1;
        MeshMaterial material;
        bool useModelMaterial = true; // false: draw with `material` alone (Lambert, single-sided by default)
        // Coarser levels (#367): with a LodGroup on the entity, level k > 0 draws lodMeshes[k - 1] (meshes of
        // `model`); level -1 draws nothing. instantiateModel fills it from MSFT_lod.
        std::vector<int> lodMeshes{};
    };

    // Entities created by instantiateModel(): `entities` is indexed 1-to-1 with `model.nodes`.
    struct ModelInstance {
        std::vector<Entity> entities;
        std::vector<Entity> rootEntities;
    };

    // Skinned mesh node of an instantiated model (#201). updateSkinnedModels fills pose and skin; the joints
    // live in model space, so the mesh is drawn at the entity's world matrix × inverse(node model matrix).
    struct SkinnedModelComponent {
        const GpuModel* model = nullptr;
        int meshIndex = -1;
        int skinIndex = -1;
        glm::mat4 inverseNodeMatrix{1.0f};
        Pose pose;
        std::vector<glm::mat4> skin;  // Skin matrices of the current pose
        SpringState springs;          // Of its SpringBones (#550)
        std::uint32_t firstJoint = 0; // In the JointPalette (prepareSkinnedModels)
        MeshMaterial material;
        bool useModelMaterial = true; // As ModelMeshComponent::useModelMaterial
    };

    // Plays one clip of the entity's skin when there is no Animator (#201)
    struct AnimationPlayer {
        int clip = 0;
        float time = 0.0f;
        float speed = 1.0f;
        bool loop = true;
    };

    // Creates one entity per node in `model` with Transform, Parent (for child nodes), and
    // ModelMeshComponent (for nodes with a mesh) or SkinnedModelComponent (nodes with a mesh and a skin).
    // Run TransformSystem::update() before rendering.
    ModelInstance instantiateModel(Registry& registry, const GpuModel& model);
    ModelInstance instantiateModel(World& world, const GpuModel& model);

    // Enqueues all entities that have <WorldTransform, ModelMeshComponent> into `queue`.
    void enqueueModelEntities(Registry& registry, RenderQueue& queue);
    void enqueueModelEntities(World& world, RenderQueue& queue);

    // Skinned models, per frame (#201):
    //   updateSkinnedModels(registry, dt);            // poses from an Animator (evaluateAnimator: every
    //   layer,
    //                                                 // crossfades, blend spaces, joint masks;
    //                                                 AnimatorState::clip
    //                                                 // = clip index) or AnimationPlayer
    //   prepareSkinnedModels(registry, palette);      // fills and uploads the palette: before renderer.begin
    //   ... renderer.begin(...); renderer.submit(queue);
    //   drawSkinnedModels(registry, renderer, palette);
    // `jobs` shares out the characters, with the same result (#497). Those with IkConstraints::feet stay on
    // the calling thread, because the probe is a function of the game.
    void updateSkinnedModels(Registry& registry, float dt, JobSystem* jobs = nullptr);
    bool prepareSkinnedModels(Registry& registry, JointPalette& palette);
    void drawSkinnedModels(Registry& registry, MeshRenderer& renderer, const JointPalette& palette);
    // The same models as shadow casters (#211), inside ShadowMap::render's callback; static model meshes cast
    // with pass.submit(queue) from enqueueModelEntities. Transparent primitives don't cast.
    void drawSkinnedModels(Registry& registry, ShadowPass& pass, const JointPalette& palette);

    // Of a character whose skinned and morphed nodes are below `root` (or are it), for its FaceRig, its
    // GestureLibrary (#544) and its Attention (#545): the names of its morph targets, its clips and its
    // skeleton. Null: nothing below has a skin
    std::vector<std::string> morphTargetsBelow(Registry& registry, Entity root);
    const std::vector<AnimationClip>* clipsBelow(Registry& registry, Entity root);
    const Skeleton* skeletonBelow(Registry& registry, Entity root);
    // Where a joint of it is in the world, as it was last drawn: for what it holds, or what comes out of it.
    // Nothing: it has no such joint, or no pose yet
    std::optional<Transform> jointPlace(Registry& registry, Entity root, std::string_view joint);

} // namespace mge

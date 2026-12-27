#include <mge/graphics/GpuModel.h>

#include <mge/core/Jobs.h>
#include <mge/core/Log.h>
#include <mge/core/ScratchVector.h>
#include <mge/core/anim/AnimatorPose.h>
#include <mge/core/anim/Attention.h>
#include <mge/core/anim/SpringBones.h>
#include <mge/core/anim/Ik.h>
#include <mge/core/anim/RootMotion.h>
#include <mge/core/math/Lod.h>
#include <mge/core/anim/Morph.h>
#include <mge/core/anim/Overlay.h>
#include <string>
#include <mge/gltf/GltfAnimation.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/graphics/ShadowMap.h>

#include <algorithm>
#include <cstddef>
#include <deque>
#include <optional>

namespace mge {

    namespace {

        MeshPass toMeshPass(GltfAlphaMode mode) {
            switch (mode) {
            case GltfAlphaMode::Mask: return MeshPass::Cutout;
            case GltfAlphaMode::Blend: return MeshPass::Transparent;
            case GltfAlphaMode::Opaque: break;
            }
            return MeshPass::Opaque;
        }

        // A model primitive whose vertex data is still on the CPU (uploadModel)
        struct PendingPrimitive {
            std::size_t mesh = 0, primitive = 0;
            const MeshData* data = nullptr;
            const GltfPrimitive* source = nullptr;
            bool skinned = false;
        };

        // Uploads one primitive into buffers of its own (morph targets, or when packing failed)
        void uploadAlone(GpuDevice& device, GpuModelPrimitive& primitive, const PendingPrimitive& p) {
            primitive.mesh = device.uploadMesh(*p.data);
            if (primitive.mesh.empty()) return;
            if (p.skinned) primitive.skin = device.uploadSkinAttributes(p.source->joints, p.source->weights);
            if (!p.source->targets.empty())
                primitive.morph =
                    uploadMorphTargets(device, p.source->targets, p.source->mesh.positions.size());
        }

        // #448: the primitives share one vertex and one index buffer (plus one skin buffer for the skinned
        // ones) instead of a pair each. Morph-target primitives keep their own buffers: morph.glsl indexes
        // the deltas with gl_VertexIndex, which a packed draw would offset. Primitives that fail to upload
        // are dropped.
        void uploadPrimitives(GpuDevice& device, GpuModel& model,
                              const std::vector<PendingPrimitive>& pending) {
            const auto primitiveOf = [&](const PendingPrimitive& p) -> GpuModelPrimitive& {
                return model.meshes[p.mesh].primitives[p.primitive];
            };
            for (const bool skinned : {false, true}) {
                std::vector<const PendingPrimitive*> group;
                std::vector<GpuDevice::MeshSource> sources;
                for (const PendingPrimitive& p : pending) {
                    if (p.skinned != skinned || !p.source->targets.empty()) continue;
                    group.push_back(&p);
                    sources.push_back({p.data, skinned ? &p.source->joints : nullptr,
                                       skinned ? &p.source->weights : nullptr});
                }
                if (group.empty()) continue;
                std::vector<GpuMesh> meshes = device.uploadMeshesPacked(sources);
                for (std::size_t i = 0; i < group.size(); ++i) {
                    GpuModelPrimitive& primitive = primitiveOf(*group[i]);
                    if (!meshes[i].empty() && (!skinned || meshes[i].skinBuffer()))
                        primitive.mesh = std::move(meshes[i]);
                    else
                        uploadAlone(device, primitive, *group[i]); // Too large or failed: one by one
                }
            }
            for (const PendingPrimitive& p : pending)
                if (!p.source->targets.empty()) uploadAlone(device, primitiveOf(p), p);
            for (GpuModelMesh& mesh : model.meshes)
                mesh.primitives.erase(
                    std::remove_if(mesh.primitives.begin(), mesh.primitives.end(),
                                   [](const GpuModelPrimitive& p) { return p.mesh.empty(); }),
                    mesh.primitives.end());
        }

        // glTF sampler → TextureSampler (#407). No sampler = the engine default (nearest, clamp), so models
        // without one look as before; a sampler's "default" filters mean linear + mipmaps.
        TextureSampler toTextureSampler(const GltfModel& model, int textureIndex,
                                        const TextureSampler& fallback) {
            if (textureIndex < 0 || std::size_t(textureIndex) >= model.textures.size()) return fallback;
            const int index = model.textures[std::size_t(textureIndex)].samplerIndex;
            if (index < 0 || std::size_t(index) >= model.samplers.size()) return fallback;
            const GltfSampler& s = model.samplers[std::size_t(index)];
            const auto wrap = [](GltfWrapMode w) {
                switch (w) {
                case GltfWrapMode::ClampToEdge: return TextureWrap::ClampToEdge;
                case GltfWrapMode::MirroredRepeat: return TextureWrap::MirroredRepeat;
                case GltfWrapMode::Repeat: break;
                }
                return TextureWrap::Repeat;
            };
            TextureSampler out;
            out.magFilter =
                s.magFilter == GltfFilterMode::Nearest ? TextureFilter::Nearest : TextureFilter::Linear;
            switch (s.minFilter) {
            case GltfFilterMode::Nearest: out.minFilter = TextureFilter::Nearest; break;
            case GltfFilterMode::Linear: out.minFilter = TextureFilter::Linear; break;
            case GltfFilterMode::NearestMipmapNearest:
                out.minFilter = TextureFilter::Nearest;
                out.mipmaps = true;
                out.mipFilter = TextureFilter::Nearest;
                break;
            case GltfFilterMode::LinearMipmapNearest:
                out.minFilter = TextureFilter::Linear;
                out.mipmaps = true;
                out.mipFilter = TextureFilter::Nearest;
                break;
            case GltfFilterMode::NearestMipmapLinear:
                out.minFilter = TextureFilter::Nearest;
                out.mipmaps = true;
                break;
            case GltfFilterMode::LinearMipmapLinear:
            case GltfFilterMode::Default:
                out.minFilter = TextureFilter::Linear;
                out.mipmaps = true;
                break;
            }
            out.wrapU = wrap(s.wrapS);
            out.wrapV = wrap(s.wrapT);
            return out;
        }

    } // namespace

    void GpuModel::clear() {
        meshes.clear();
        textures.clear();
        nodes.clear();
        rootNodes.clear();
        skins.clear();
    }

    namespace {
        // Nodes, root nodes, skins with their clips and morph clips: everything but GPU data (uploadModel,
        // modelStructure)
        void copyStructure(const GltfModel& model, GpuModel& out) {
            // 3. Copy node hierarchy and root node list
            out.nodes.reserve(model.nodes.size());
            std::vector<bool> hasParent(model.nodes.size(), false);
            const std::vector<glm::mat4> modelMatrices = model.computeWorldTransforms();
            for (std::size_t n = 0; n < model.nodes.size(); ++n) {
                const GltfNode& srcNode = model.nodes[n];
                GpuModelNode dstNode;
                dstNode.name = srcNode.name;
                dstNode.transform = srcNode.transform;
                dstNode.meshIndex = srcNode.meshIndex;
                dstNode.skinIndex = srcNode.skinIndex;
                if (n < modelMatrices.size()) dstNode.modelMatrix = modelMatrices[n];
                dstNode.children = srcNode.children;
                dstNode.lodNodes = srcNode.lodNodes;
                dstNode.lodScreenCoverage = srcNode.lodScreenCoverage;
                for (const int childIdx : srcNode.children) {
                    if (childIdx >= 0 && static_cast<std::size_t>(childIdx) < hasParent.size()) {
                        hasParent[static_cast<std::size_t>(childIdx)] = true;
                    }
                }
                out.nodes.push_back(std::move(dstNode));
            }

            // 4. Skins and their animation clips (#201)
            out.morphClips = buildMorphClips(model);
            out.skins.resize(model.skins.size());
            for (std::size_t s = 0; s < model.skins.size(); ++s) {
                if (std::optional<Skeleton> skeleton = buildSkeleton(model, static_cast<int>(s))) {
                    out.skins[s].skeleton = std::move(*skeleton);
                    out.skins[s].clips = buildAnimationClips(model, static_cast<int>(s));
                }
            }

            if (model.defaultScene >= 0 &&
                static_cast<std::size_t>(model.defaultScene) < model.scenes.size()) {
                out.rootNodes = model.scenes[static_cast<std::size_t>(model.defaultScene)].rootNodes;
            } else if (!model.scenes.empty()) {
                out.rootNodes = model.scenes[0].rootNodes;
            } else {
                for (std::size_t i = 0; i < out.nodes.size(); ++i) {
                    if (!hasParent[i]) out.rootNodes.push_back(static_cast<int>(i));
                }
            }
        }
    } // namespace

    GpuModel modelStructure(const GltfModel& model) {
        GpuModel out;
        if (model.empty()) return out;
        out.meshes.reserve(model.meshes.size());
        for (const GltfMesh& srcMesh : model.meshes) {
            GpuModelMesh mesh;
            mesh.name = srcMesh.name;
            mesh.morphWeights = srcMesh.weights;
            mesh.targetNames = srcMesh.targetNames;
            for (const GltfPrimitive& prim : srcMesh.primitives) {
                const std::size_t vertices = prim.mesh.positions.size();
                mesh.skinned = mesh.skinned || (vertices > 0 && prim.joints.size() == vertices &&
                                                prim.weights.size() == vertices);
            }
            out.meshes.push_back(std::move(mesh));
        }
        copyStructure(model, out);
        return out;
    }

    GpuModel uploadModel(GpuDevice& device, const GltfModel& model, const std::filesystem::path& baseDir,
                         TextureCache* cache) {
        GpuModel out;
        if (model.empty()) return out;

        // 1. Decode embedded or external images into GPU textures, once per image (shared through the cache)
        TextureCache local;
        TextureCache& textures = cache ? *cache : local;
        out.textures.reserve(model.images.size());
        // Images sampled with mipmaps by any texture get a generated mip chain (#407)
        std::vector<bool> wantsMips(model.images.size(), false);
        for (std::size_t t = 0; t < model.textures.size(); ++t) {
            const int image = model.textures[t].imageIndex;
            if (image >= 0 && std::size_t(image) < wantsMips.size() &&
                toTextureSampler(model, int(t), TextureSampler{}).mipmaps)
                wantsMips[std::size_t(image)] = true;
        }
        for (std::size_t i = 0; i < model.images.size(); ++i) {
            const GltfImage& img = model.images[i];
            std::shared_ptr<const Texture2D> tex;
            if (!img.encodedBytes.empty()) {
                tex = textures.memory(device, img.encodedBytes.data(), img.encodedBytes.size(), wantsMips[i]);
            } else if (!img.uri.empty()) {
                const std::filesystem::path uriPath(img.uri);
                const std::filesystem::path& dir = baseDir.empty() ? model.sourceDir : baseDir;
                const std::filesystem::path resolved =
                    (!dir.empty() && uriPath.is_relative()) ? (dir / uriPath) : uriPath;
                tex = textures.file(device, resolved, wantsMips[i]);
            }
            out.textures.push_back(std::move(tex));
        }

        // 2. Mesh primitives with material baseColorFactor baked into vertex colors; uploaded below
        std::vector<PendingPrimitive> pending;
        std::deque<MeshData> tinted; // Stable addresses
        out.meshes.reserve(model.meshes.size());
        for (const GltfMesh& srcMesh : model.meshes) {
            GpuModelMesh dstMesh;
            dstMesh.name = srcMesh.name;
            dstMesh.primitives.reserve(srcMesh.primitives.size());

            for (const GltfPrimitive& srcPrim : srcMesh.primitives) {
                if (srcPrim.mesh.empty()) continue;

                GpuModelPrimitive dstPrim;
                glm::vec4 factor(1.0f);
                if (srcPrim.materialIndex >= 0 &&
                    static_cast<std::size_t>(srcPrim.materialIndex) < model.materials.size()) {
                    const GltfMaterial& mat =
                        model.materials[static_cast<std::size_t>(srcPrim.materialIndex)];
                    factor = mat.baseColorFactor;
                    dstPrim.pass = toMeshPass(mat.alphaMode);
                    dstPrim.doubleSided = mat.doubleSided;

                    if (mat.baseColorTexture >= 0 &&
                        static_cast<std::size_t>(mat.baseColorTexture) < model.textures.size()) {
                        const int imgIdx =
                            model.textures[static_cast<std::size_t>(mat.baseColorTexture)].imageIndex;
                        if (imgIdx >= 0 && static_cast<std::size_t>(imgIdx) < out.textures.size() &&
                            out.textures[static_cast<std::size_t>(imgIdx)]) {
                            dstPrim.textureIndex = imgIdx;
                        }
                    }

                    // PBR (#363): glTF texture index → the decoded image's Texture2D (nullptr if missing)
                    const auto textureOf = [&](int textureIndex) -> const Texture2D* {
                        if (textureIndex < 0 || std::size_t(textureIndex) >= model.textures.size())
                            return nullptr;
                        const int image = model.textures[std::size_t(textureIndex)].imageIndex;
                        if (image < 0 || std::size_t(image) >= out.textures.size()) return nullptr;
                        return out.textures[std::size_t(image)].get();
                    };
                    MeshMaterial& material = dstPrim.material;
                    material.shading = Shading::Pbr;
                    material.metallic = mat.metallicFactor;
                    material.roughness = mat.roughnessFactor;
                    material.metallicRoughnessTexture = textureOf(mat.metallicRoughnessTexture);
                    material.normalTexture = textureOf(mat.normalTexture);
                    material.normalScale = mat.normalScale;
                    material.occlusionTexture = textureOf(mat.occlusionTexture);
                    material.occlusionStrength = mat.occlusionStrength;
                    material.emissive = mat.emissiveFactor;
                    material.emissiveTexture = textureOf(mat.emissiveTexture);
                    material.doubleSided = mat.doubleSided;
                    material.sampler = toTextureSampler(model, mat.baseColorTexture, TextureSampler{});
                    for (int map : {mat.metallicRoughnessTexture, mat.normalTexture, mat.occlusionTexture,
                                    mat.emissiveTexture})
                        if (map >= 0) {
                            material.mapSampler = toTextureSampler(model, map, material.mapSampler);
                            break;
                        }
                }

                dstPrim.localBounds = srcPrim.mesh.bounds();
                const MeshData* data = &srcPrim.mesh;
                if (factor != glm::vec4(1.0f)) {
                    MeshData& copy = tinted.emplace_back(srcPrim.mesh);
                    for (glm::vec4& c : copy.colors) c *= factor;
                    data = &copy;
                }
                // Skinning attributes (#201): only when they cover every vertex
                const std::size_t vertices = srcPrim.mesh.positions.size();
                const bool skinned = srcPrim.joints.size() == vertices && srcPrim.weights.size() == vertices;
                pending.push_back({out.meshes.size(), dstMesh.primitives.size(), data, &srcPrim, skinned});
                dstMesh.skinned = dstMesh.skinned || skinned;
                dstMesh.primitives.push_back(std::move(dstPrim));
            }
            dstMesh.morphWeights = srcMesh.weights;
            dstMesh.targetNames = srcMesh.targetNames;
            out.meshes.push_back(std::move(dstMesh));
        }
        uploadPrimitives(device, out, pending);

        for (GpuModelMesh& mesh : out.meshes)
            mesh.skinned = std::any_of(mesh.primitives.begin(), mesh.primitives.end(),
                                       [](const GpuModelPrimitive& p) { return p.skinned(); });
        copyStructure(model, out);
        return out;
    }

    namespace {
        // LodGroup + lodMeshes for a node with MSFT_lod levels (#367)
        void addModelLodGroup(Registry& registry, Entity e, const GpuModel& model, const GpuModelNode& node,
                              ModelMeshComponent& comp) {
            for (const int lod : node.lodNodes) {
                const int mesh = lod >= 0 && static_cast<std::size_t>(lod) < model.nodes.size()
                                     ? model.nodes[static_cast<std::size_t>(lod)].meshIndex
                                     : -1;
                comp.lodMeshes.push_back(mesh);
            }
            LodGroup group;
            const std::size_t levels = node.lodNodes.size() + 1;
            if (node.lodScreenCoverage.size() >= levels) {
                group.screenSizes.assign(node.lodScreenCoverage.begin(),
                                         node.lodScreenCoverage.begin() + std::ptrdiff_t(levels));
                // MSFT_screencoverage: the value of the last level is where the object disappears
                group.cullScreenSize = node.lodScreenCoverage[levels - 1];
            } else {
                float size = 0.4f;
                for (std::size_t k = 0; k < levels; ++k, size *= 0.5f) group.screenSizes.push_back(size);
            }
            Aabb bounds;
            for (const GpuModelPrimitive& prim :
                 model.meshes[static_cast<std::size_t>(node.meshIndex)].primitives)
                bounds.merge(prim.localBounds);
            if (!bounds.isEmpty()) {
                group.center = bounds.center();
                group.radius = glm::length(bounds.extents());
            }
            registry.add<LodGroup>(e, std::move(group));
        }
    } // namespace

    ModelInstance instantiateModel(Registry& registry, const GpuModel& model) {
        ModelInstance instance;
        if (model.nodes.empty()) return instance;

        instance.entities.resize(model.nodes.size());
        // Nodes that only hold a coarser level of another node (MSFT_lod) get no mesh of their own
        std::vector<bool> lodLevelNode(model.nodes.size(), false);
        for (const GpuModelNode& node : model.nodes)
            for (const int lod : node.lodNodes)
                if (lod >= 0 && static_cast<std::size_t>(lod) < lodLevelNode.size())
                    lodLevelNode[static_cast<std::size_t>(lod)] = true;
        for (std::size_t i = 0; i < model.nodes.size(); ++i) {
            const GpuModelNode& node = model.nodes[i];
            const Entity e = registry.create();
            registry.add<Transform>(e, node.transform);
            if (!lodLevelNode[i] && node.meshIndex >= 0 &&
                static_cast<std::size_t>(node.meshIndex) < model.meshes.size()) {
                const GpuModelMesh& mesh = model.meshes[static_cast<std::size_t>(node.meshIndex)];
                const bool skinned =
                    node.skinIndex >= 0 && static_cast<std::size_t>(node.skinIndex) < model.skins.size() &&
                    model.skins[static_cast<std::size_t>(node.skinIndex)].skeleton.jointCount() > 0 &&
                    (mesh.skinned || std::any_of(mesh.primitives.begin(), mesh.primitives.end(),
                                                 [](const GpuModelPrimitive& p) { return p.skinned(); }));
                if (skinned) {
                    SkinnedModelComponent comp;
                    comp.model = &model;
                    comp.meshIndex = node.meshIndex;
                    comp.skinIndex = node.skinIndex;
                    comp.inverseNodeMatrix = glm::inverse(node.modelMatrix);
                    const Skeleton& skeleton = model.skins[static_cast<std::size_t>(node.skinIndex)].skeleton;
                    comp.pose = skeleton.restPose();
                    computeSkinMatrices(skeleton, comp.pose, comp.skin);
                    registry.add<SkinnedModelComponent>(e, std::move(comp));
                } else {
                    ModelMeshComponent comp{&model, node.meshIndex, {}};
                    if (!node.lodNodes.empty()) addModelLodGroup(registry, e, model, node, comp);
                    registry.add<ModelMeshComponent>(e, std::move(comp));
                }
                // Morph targets (#368): weights start at the mesh's defaults
                if (const std::size_t targets = mesh.morphTargetCount(); targets > 0) {
                    MorphWeights morph;
                    morph.node = static_cast<int>(i);
                    morph.weights.assign(targets, 0.0f);
                    for (std::size_t t = 0; t < targets && t < mesh.morphWeights.size(); ++t)
                        morph.weights[t] = mesh.morphWeights[t];
                    for (std::size_t t = 0; t < targets; ++t)
                        morph.names.push_back(t < mesh.targetNames.size() && !mesh.targetNames[t].empty()
                                                  ? mesh.targetNames[t]
                                                  : "target" + std::to_string(t));
                    registry.add<MorphWeights>(e, std::move(morph));
                }
            }
            instance.entities[i] = e;
        }

        for (std::size_t i = 0; i < model.nodes.size(); ++i) {
            const Entity parentEntity = instance.entities[i];
            for (const int childIdx : model.nodes[i].children) {
                if (childIdx < 0 || static_cast<std::size_t>(childIdx) >= instance.entities.size()) {
                    continue;
                }
                const Entity childEntity = instance.entities[static_cast<std::size_t>(childIdx)];
                if (!registry.has<Parent>(childEntity)) {
                    registry.add<Parent>(childEntity, Parent{parentEntity});
                }
            }
        }

        for (const int rootIdx : model.rootNodes) {
            if (rootIdx >= 0 && static_cast<std::size_t>(rootIdx) < instance.entities.size()) {
                instance.rootEntities.push_back(instance.entities[static_cast<std::size_t>(rootIdx)]);
            }
        }

        return instance;
    }

    ModelInstance instantiateModel(World& world, const GpuModel& model) {
        return instantiateModel(world.registry(), model);
    }

    MeshMaterial modelMaterial(const GpuModelPrimitive& primitive, const MeshMaterial& entity,
                               bool useModelMaterial) {
        if (!useModelMaterial) return entity;
        MeshMaterial material = primitive.material;
        material.detailScale = entity.detailScale;
        material.detailStrength = entity.detailStrength;
        material.flash = entity.flash;
        return material;
    }

    void enqueueModelEntities(Registry& registry, RenderQueue& queue) {
        registry.each<WorldTransform, ModelMeshComponent>(
            [&](Entity e, const WorldTransform& worldTf, const ModelMeshComponent& comp) {
                int meshIndex = comp.meshIndex;
                if (const LodGroup* lod = registry.tryGet<LodGroup>(e)) { // #367
                    if (lod->current < 0) return;
                    if (lod->current > 0 && !comp.lodMeshes.empty())
                        meshIndex = comp.lodMeshes[std::min(static_cast<std::size_t>(lod->current),
                                                            comp.lodMeshes.size()) -
                                                   1];
                }
                if (!comp.model || meshIndex < 0 ||
                    static_cast<std::size_t>(meshIndex) >= comp.model->meshes.size()) {
                    return;
                }
                const GpuModelMesh& gpuMesh = comp.model->meshes[static_cast<std::size_t>(meshIndex)];
                // Morph weights apply to the full-detail mesh only (LOD levels have their own vertices)
                const MorphWeights* morph =
                    meshIndex == comp.meshIndex ? registry.tryGet<MorphWeights>(e) : nullptr;
                for (const GpuModelPrimitive& prim : gpuMesh.primitives) {
                    if (prim.mesh.empty()) continue;
                    const Texture2D* tex = nullptr;
                    if (prim.textureIndex >= 0 &&
                        static_cast<std::size_t>(prim.textureIndex) < comp.model->textures.size()) {
                        tex = comp.model->textures[static_cast<std::size_t>(prim.textureIndex)].get();
                    }
                    const glm::vec3 center =
                        glm::vec3(worldTf.matrix * glm::vec4(prim.localBounds.center(), 1.0f));
                    DrawItem item{&prim.mesh, worldTf.matrix,
                                  tex,        prim.pass,
                                  center,     modelMaterial(prim, comp.material, comp.useModelMaterial)};
                    item.object = (std::uint64_t(e.index) + 1) << 32 | e.generation;
                    if (morph && prim.morph.valid())
                        item.morph = MorphDraw::select(prim.morph, morph->weights);
                    queue.add(item);
                }
            });
    }

    void enqueueModelEntities(World& world, RenderQueue& queue) {
        enqueueModelEntities(world.registry(), queue);
    }

    std::size_t GpuModelMesh::morphTargetCount() const {
        if (primitives.empty()) return std::max(morphWeights.size(), targetNames.size()); // No GPU data
        std::size_t count = 0;
        for (const GpuModelPrimitive& prim : primitives)
            count = std::max<std::size_t>(count, prim.morph.targetCount);
        return count;
    }

    int GpuModelSkin::findClip(std::string_view name) const {
        for (std::size_t i = 0; i < clips.size(); ++i)
            if (clips[i].name == name) return static_cast<int>(i);
        return -1;
    }

    namespace {
        const AnimationClip* clipAt(const GpuModelSkin& skin, int index) {
            if (index < 0 || static_cast<std::size_t>(index) >= skin.clips.size()) return nullptr;
            return &skin.clips[static_cast<std::size_t>(index)];
        }

        // Its pose and skin matrices. Only touches this entity, so several can go at the same time
        void updateSkinnedModel(Registry& registry, Entity e, SkinnedModelComponent& comp, float dt) {
            const GpuModelSkin& skin = comp.model->skins[static_cast<std::size_t>(comp.skinIndex)];
            if (const Animator* animator = registry.tryGet<Animator>(e);
                animator && animator->valid() && animator->layerCount() > 0) {
                // Every layer: clips or blend spaces with crossfades, upper layers through their joint masks
                evaluateAnimator(*animator, skin.skeleton, skin.clips, comp.pose);
            } else {
                skin.skeleton.restPose(comp.pose);
                if (AnimationPlayer* player = registry.tryGet<AnimationPlayer>(e)) {
                    player->time += dt * player->speed;
                    if (const AnimationClip* clip = clipAt(skin, player->clip))
                        samplePose(*clip, player->time, player->loop, comp.pose);
                }
            }
            if (const AnimationOverlay* overlay = findOverlay(registry, e)) // Cutscenes, gestures (#541)
                applyOverlay(*overlay, skin.skeleton, skin.clips, comp.pose);
            // Root motion moves the entity (#371): keep the root joint's horizontal position at rest so the
            // model doesn't move twice (vertical bob stays)
            if (const RootMotion* rootMotion = registry.tryGet<RootMotion>(e);
                rootMotion && rootMotion->mode != RootMotionMode::Off && rootMotion->joint >= 0 &&
                static_cast<std::size_t>(rootMotion->joint) < comp.pose.local.size()) {
                const glm::vec3 rest = skin.skeleton.joint(rootMotion->joint).rest.position;
                glm::vec3& position = comp.pose.local[static_cast<std::size_t>(rootMotion->joint)].position;
                position.x = rest.x;
                position.z = rest.z;
            }
            // Procedural IK after sampling, before skinning (#372)
            if (const IkConstraints* ik = registry.tryGet<IkConstraints>(e); ik && ik->enabled) {
                const WorldTransform* world = registry.tryGet<WorldTransform>(e);
                const glm::mat4 placement =
                    (world ? world->matrix : glm::mat4(1.0f)) * comp.inverseNodeMatrix;
                applyIkConstraints(skin.skeleton, comp.pose, *ik, placement);
            }
            if (const Attention* attention = findAttention(registry, e)) { // Where it looks (#545)
                const WorldTransform* world = registry.tryGet<WorldTransform>(e);
                applyAttention(*attention, skin.skeleton, comp.pose,
                               (world ? world->matrix : glm::mat4(1.0f)) * comp.inverseNodeMatrix);
            }
            if (const SpringBones* springs = findSprings(registry, e)) { // Hair, tails, clothes (#550)
                const WorldTransform* world = registry.tryGet<WorldTransform>(e);
                applySprings(*springs, skin.skeleton, comp.pose,
                             (world ? world->matrix : glm::mat4(1.0f)) * comp.inverseNodeMatrix, dt,
                             comp.springs);
            }
            computeSkinMatrices(skin.skeleton, comp.pose, comp.skin);
        }

        // Morph weights (#368): the clip of the entity's Animator (base layer) or AnimationPlayer
        void animateMorphWeights(Registry& registry, Entity e, MorphWeights& morph, float dt) {
            const SkinnedModelComponent* skinned = registry.tryGet<SkinnedModelComponent>(e);
            const ModelMeshComponent* mesh = registry.tryGet<ModelMeshComponent>(e);
            const GpuModel* model = skinned ? skinned->model : (mesh ? mesh->model : nullptr);
            if (!model || model->morphClips.empty()) return;
            if (const Animator* animator = registry.tryGet<Animator>(e);
                animator && animator->valid() && animator->layerCount() > 0) {
                evaluateMorphAnimator(*animator, model->morphClips, morph.node, morph.weights);
            } else if (AnimationPlayer* player = registry.tryGet<AnimationPlayer>(e)) {
                if (!skinned) player->time += dt * player->speed; // Skinned entities advanced above
                if (player->clip >= 0 && static_cast<std::size_t>(player->clip) < model->morphClips.size())
                    sampleMorphClip(model->morphClips[static_cast<std::size_t>(player->clip)], morph.node,
                                    player->time, player->loop, morph.weights);
            }
        }

        void updateMorphWeights(Registry& registry, Entity e, MorphWeights& morph, float dt) {
            restoreMorphs(morph);
            animateMorphWeights(registry, e, morph, dt);
            if (const AnimationOverlay* overlay = findOverlay(registry, e)) applyOverlay(*overlay, morph);
        }
    } // namespace

    void updateSkinnedModels(Registry& registry, float dt, JobSystem* jobs) {
        struct Character {
            Entity entity;
            SkinnedModelComponent* comp;
        };
        ScratchVector<Character> characters, withProbes;
        registry.each<SkinnedModelComponent>([&](Entity e, SkinnedModelComponent& comp) {
            if (!comp.model || comp.skinIndex < 0 ||
                static_cast<std::size_t>(comp.skinIndex) >= comp.model->skins.size())
                return;
            const IkConstraints* ik = registry.tryGet<IkConstraints>(e);
            (ik && !ik->feet.empty() ? withProbes : characters)->push_back({e, &comp});
        });
        parallelFor(jobs, characters->size(), 4, [&](std::size_t first, std::size_t last) {
            for (std::size_t i = first; i < last; ++i)
                updateSkinnedModel(registry, (*characters)[i].entity, *(*characters)[i].comp, dt);
        });
        for (const Character& character : *withProbes)
            updateSkinnedModel(registry, character.entity, *character.comp, dt);

        struct Morphing {
            Entity entity;
            MorphWeights* weights;
        };
        ScratchVector<Morphing> morphs;
        registry.each<MorphWeights>([&](Entity e, MorphWeights& morph) { morphs->push_back({e, &morph}); });
        parallelFor(jobs, morphs->size(), 32, [&](std::size_t first, std::size_t last) {
            for (std::size_t i = first; i < last; ++i)
                updateMorphWeights(registry, (*morphs)[i].entity, *(*morphs)[i].weights, dt);
        });
    }

    bool prepareSkinnedModels(Registry& registry, JointPalette& palette) {
        palette.clear();
        registry.each<SkinnedModelComponent>(
            [&](Entity, SkinnedModelComponent& comp) { comp.firstJoint = palette.add(comp.skin); });
        return palette.upload();
    }

    void drawSkinnedModels(Registry& registry, MeshRenderer& renderer, const JointPalette& palette) {
        registry.each<WorldTransform, SkinnedModelComponent>([&](Entity e, const WorldTransform& world,
                                                                 const SkinnedModelComponent& comp) {
            if (!comp.model || comp.meshIndex < 0 ||
                static_cast<std::size_t>(comp.meshIndex) >= comp.model->meshes.size() || comp.skin.empty())
                return;
            const glm::mat4 placement = world.matrix * comp.inverseNodeMatrix;
            const MorphWeights* morph = registry.tryGet<MorphWeights>(e);
            for (const GpuModelPrimitive& prim :
                 comp.model->meshes[static_cast<std::size_t>(comp.meshIndex)].primitives) {
                const MorphDraw morphDraw =
                    morph && prim.morph.valid() ? MorphDraw::select(prim.morph, morph->weights) : MorphDraw{};
                const Texture2D* tex = nullptr;
                if (prim.textureIndex >= 0 &&
                    static_cast<std::size_t>(prim.textureIndex) < comp.model->textures.size())
                    tex = comp.model->textures[static_cast<std::size_t>(prim.textureIndex)].get();
                const MeshMaterial material = modelMaterial(prim, comp.material, comp.useModelMaterial);
                if (prim.skinned()) {
                    renderer.drawSkinnedMorphed(prim.mesh, prim.skin, palette, comp.firstJoint,
                                                static_cast<std::uint32_t>(comp.skin.size()), morphDraw,
                                                placement, tex, prim.pass, material);
                } else {
                    renderer.drawMorphed(prim.mesh, morphDraw, world.matrix, tex, prim.pass, material);
                }
            }
        });
    }

    void drawSkinnedModels(Registry& registry, ShadowPass& pass, const JointPalette& palette) {
        registry.each<WorldTransform, SkinnedModelComponent>([&](Entity, const WorldTransform& world,
                                                                 const SkinnedModelComponent& comp) {
            if (!comp.model || comp.meshIndex < 0 ||
                static_cast<std::size_t>(comp.meshIndex) >= comp.model->meshes.size() || comp.skin.empty())
                return;
            const glm::mat4 placement = world.matrix * comp.inverseNodeMatrix;
            for (const GpuModelPrimitive& prim :
                 comp.model->meshes[static_cast<std::size_t>(comp.meshIndex)].primitives) {
                if (prim.pass == MeshPass::Transparent) continue;
                if (prim.skinned()) {
                    pass.drawSkinned(prim.mesh, prim.skin, palette, comp.firstJoint,
                                     static_cast<std::uint32_t>(comp.skin.size()), placement);
                } else {
                    const bool cutout = prim.pass == MeshPass::Cutout;
                    const Texture2D* tex = nullptr;
                    if (cutout && prim.textureIndex >= 0 &&
                        static_cast<std::size_t>(prim.textureIndex) < comp.model->textures.size())
                        tex = comp.model->textures[static_cast<std::size_t>(prim.textureIndex)].get();
                    pass.draw(prim.mesh, world.matrix, tex, cutout);
                }
            }
        });
    }

    namespace {
        bool isBelow(Registry& registry, Entity entity, Entity root) {
            for (int steps = 0; steps < 256 && registry.valid(entity); ++steps) { // Cycles
                if (entity == root) return true;
                const Parent* parent = registry.tryGet<Parent>(entity);
                if (!parent) break;
                entity = parent->entity;
            }
            return false;
        }
    } // namespace

    std::vector<std::string> morphTargetsBelow(Registry& registry, Entity root) {
        std::vector<std::string> names;
        registry.each<MorphWeights>([&](Entity entity, MorphWeights& morph) {
            if (!isBelow(registry, entity, root)) return;
            for (const std::string& name : morph.names)
                if (std::find(names.begin(), names.end(), name) == names.end()) names.push_back(name);
        });
        return names;
    }

    const Skeleton* skeletonBelow(Registry& registry, Entity root) {
        const Skeleton* skeleton = nullptr;
        registry.each<SkinnedModelComponent>([&](Entity entity, SkinnedModelComponent& skinned) {
            if (skeleton || !skinned.model || !isBelow(registry, entity, root)) return;
            const auto skin = static_cast<std::size_t>(skinned.skinIndex);
            if (skinned.skinIndex >= 0 && skin < skinned.model->skins.size())
                skeleton = &skinned.model->skins[skin].skeleton;
        });
        return skeleton;
    }

    namespace {
        Transform transformOf(const glm::mat4& matrix) {
            Transform transform;
            transform.position = glm::vec3(matrix[3]);
            glm::mat3 turn(matrix);
            for (int axis = 0; axis < 3; ++axis) {
                transform.scale[axis] = glm::length(turn[axis]);
                if (transform.scale[axis] > 1e-8f) turn[axis] /= transform.scale[axis];
            }
            if (glm::determinant(turn) < 0.0f) { // Mirrored
                transform.scale.x = -transform.scale.x;
                turn[0] = -turn[0];
            }
            transform.rotation = glm::normalize(glm::quat_cast(turn));
            return transform;
        }
    } // namespace

    std::optional<Transform> jointPlace(Registry& registry, Entity root, std::string_view joint) {
        std::optional<Transform> place;
        registry.each<SkinnedModelComponent>([&](Entity entity, SkinnedModelComponent& skinned) {
            if (place || !skinned.model || !isBelow(registry, entity, root)) return;
            const auto skin = static_cast<std::size_t>(skinned.skinIndex);
            if (skinned.skinIndex < 0 || skin >= skinned.model->skins.size()) return;
            const Skeleton& skeleton = skinned.model->skins[skin].skeleton;
            int at = skeleton.find(joint);
            if (at < 0 || skinned.pose.local.size() != static_cast<std::size_t>(skeleton.jointCount()))
                return;
            glm::mat4 matrix(1.0f);
            for (; at >= 0; at = skeleton.joint(at).parent)
                matrix = skinned.pose.local[static_cast<std::size_t>(at)].localMatrix() * matrix;
            const WorldTransform* world = registry.tryGet<WorldTransform>(entity);
            place = transformOf((world ? world->matrix : glm::mat4(1.0f)) * skinned.inverseNodeMatrix *
                                skeleton.rootTransform * matrix);
        });
        return place;
    }

    const std::vector<AnimationClip>* clipsBelow(Registry& registry, Entity root) {
        const std::vector<AnimationClip>* clips = nullptr;
        registry.each<SkinnedModelComponent>([&](Entity entity, SkinnedModelComponent& skinned) {
            if (clips || !skinned.model || !isBelow(registry, entity, root)) return;
            const auto skin = static_cast<std::size_t>(skinned.skinIndex);
            if (skinned.skinIndex >= 0 && skin < skinned.model->skins.size())
                clips = &skinned.model->skins[skin].clips;
        });
        return clips;
    }

} // namespace mge

#pragma once

#include <mge/core/Json.h>
#include <mge/core/LocalLights.h>
#include <mge/core/View.h>
#include <mge/gpu/CommandBuffer.h>
#include <mge/gpu/GpuDevice.h>
#include <mge/gpu/GpuMesh.h>
#include <mge/gpu/GpuTimer.h>
#include <mge/graphics/SceneCopy.h>
#include <mge/graphics/Water.h>
#include <mge/graphics/DecalSet.h>
#include <mge/graphics/GpuScene.h>
#include <mge/graphics/InstanceBuffer.h>
#include <mge/graphics/JointPalette.h>
#include <mge/graphics/MorphTargets.h>
#include <mge/graphics/LightClusters.h>
#include <mge/graphics/Lighting.h>
#include <mge/graphics/RenderQueue.h>
#include <mge/graphics/ShadowMap.h>
#include <mge/graphics/Texture2D.h>
#include <mge/graphics/VolumetricFog.h>

#include <array>
#include <cstdint>
#include <optional>

#include <glm/glm.hpp>

namespace mge {

    // Stats from the last frame, per pass (index = MeshPass)
    struct RenderStats {
        std::array<std::uint32_t, kMeshPassCount> drawCalls{};
        std::array<std::uint64_t, kMeshPassCount> triangles{};
        std::uint32_t localLights = 0;       // In view, of those set (#520); summed over the cameras
        std::uint32_t localLightUploads = 0; // Times they were sorted into clusters: once for each camera
        std::uint32_t decals = 0;            // In view (#524), summed over the cameras
        std::uint64_t instances = 0;         // Instances drawn by drawInstanced (#214)
        // Of the GpuScenes (#521), summed over the cameras. Each batch counts as a draw call, but only the
        // GPU knows how many of the objects and triangles it drew
        std::uint64_t gpuObjects = 0;
        std::uint32_t totalDrawCalls() const { return drawCalls[0] + drawCalls[1] + drawCalls[2]; }
        std::uint64_t totalTriangles() const { return triangles[0] + triangles[1] + triangles[2]; }
    };
    // {"drawCalls", "triangles", "instances", "localLights", "localLightUploads", "decals", "passes": {name:
    // {drawCalls, triangles}}}, for inspection files: app.addInspectSection("render", [&] { return
    // renderStatsJson(renderer.stats());
    // }) (#360)
    json::Value renderStatsJson(const RenderStats& stats);

    // A depth buffer with the camera that it belongs to
    struct SceneDepth {
        SDL_GPUTexture* texture = nullptr; // nullptr: none yet
        PixelRect rect;                    // The part that the camera fills
        glm::mat4 viewProjection{1.0f};
        glm::vec3 cameraPosition{0.0f};
        explicit operator bool() const { return texture != nullptr; }
    };

    class MotionVectors;
    class RenderTexture;
    class Terrain;
    class ReflectionProbes;

    // Reflections of what is in view (#526) on PBR materials and terrain, over those of the probes and the
    // environment. They are traced through the image of the last frame, so the scene has to be drawn into
    // a texture (PostProcess::beginScene), and not right into the window. Water has its own
    // (WaterMaterial::screenReflections), which don't need this.
    struct ScreenReflectionSettings {
        bool enabled = false;
        float maxDistance = 30.0f;  // How far away a surface sees something, in metres
        float maxRoughness = 0.45f; // Rougher surfaces don't have them
        float thickness = 0.4f;     // How far behind something a ray still hits it, in metres
        float intensity = 1.0f;     // 1: they replace the other reflections
        int steps = 40;             // Along each ray, up to 256: fewer are faster and miss thin things
    };

    // Draws meshes (GpuMesh) with texture × vertex color, camera, and depth. Back-face culling
    // with counter-clockwise front faces (like MeshData), unless MeshMaterial::doubleSided. The material
    // picks Lambert or PBR shading (#363) and its optional normal/occlusion/emissive/metallic-roughness maps.
    // Per-frame usage:
    //   renderer.begin(cmd, target, w, h, skyColor); renderer.setCamera(viewProj);
    //   renderer.draw(mesh, model, &texture[, MeshPass::Transparent]) ...; renderer.end();
    // With draw(), the caller controls order (opaque, cutout, transparent); with submit(queue),
    // RenderQueue sorts them.
    class MeshRenderer {
    public:
        MeshRenderer(GpuDevice& device, SDL_GPUTextureFormat colorFormat);

        bool valid() const;
        SDL_GPUTextureFormat colorFormat() const { return m_colorFormat; }

        // Begins the render pass on target (clears color and depth). The depth buffer is
        // (re)created if the size changes. false = failed (do not draw)
        bool begin(CommandBuffer& cmd, SDL_GPUTexture* target, std::uint32_t width, std::uint32_t height,
                   const glm::vec4& clearColor);
        // Draws into a texture (#528), which has a depth buffer of its own and takes this renderer's colour
        // format. After end(), RenderTexture::finish. Several passes per frame are fine.
        bool begin(CommandBuffer& cmd, RenderTexture& target, const glm::vec4& clearColor);
        // From here to end(), into this part of the target only (split screen, #528). Set the camera after it
        void setViewport(const PixelRect& rect);
        // Like begin, but keeps the target's colour and clears only depth: draws on top of a finished image
        // (close-up prop inspection, InspectRenderer, #414)
        bool beginOverlay(CommandBuffer& cmd, SDL_GPUTexture* target, std::uint32_t width,
                          std::uint32_t height);
        // Projection with Z in [0, 1] (ECS Camera: cameraMatrices, or glm::perspectiveRH_ZO)
        // cameraPosition: used for fog (distance to camera)
        void setCamera(const glm::mat4& viewProjection, const glm::vec3& cameraPosition = glm::vec3(0.0f)) {
            m_viewProjection = viewProjection;
            m_cameraPosition = cameraPosition;
            m_lightingDirty = true;
            m_lightGridDirty = true;
            m_shadowsDirty = true; // The view depth uses the camera forward
            m_fogDirty = true;
            keepDepthCamera();
            beginView();
        }
        // Lighting and fog (#33). Defaults to Lighting::unlit(): texture × vertex color as-is
        void setLighting(const Lighting& lighting) {
            m_lighting = lighting;
            m_lightingDirty = true;
        }
        const Lighting& lighting() const { return m_lighting; }
        // The depth buffer of the last begin() (sampleable where the format allows): for
        // PostProcess::setDepth (SSAO, #366). Valid after end(), until the next begin() with another size
        SDL_GPUTexture* depthTexture() const { return m_passDepth; }
        // What the last frame of a window left in its depth buffer, and the (first) camera that saw it:
        // before the next begin(), for what collides with the scene in shaders (GpuParticleRenderer, #522)
        const SceneDepth& sceneDepth() const { return m_sceneDepth; }
        // Point/spot lights for this frame (#212; e.g. gatherLocalLights(world.registry(), lights)), as many
        // as you like: each pixel adds up those of its part of the view (#520: LightClusters, up to 126
        // there). Kept until changed; empty = none.
        void setLocalLights(const std::vector<LocalLight>& lights) {
            m_localLights = lights;
            m_lightGridDirty = true;
        }
        const std::vector<LocalLight>& localLights() const { return m_localLights; }
        // Projected onto everything drawn from now on whose material receives them (#524): update() it each
        // frame before begin(). Not owned; nullptr = none
        void setDecals(const DecalSet* decals) {
            m_decals = decals;
            m_lightGridDirty = true;
        }
        // Pictures of the surroundings (#526) for what reflects: update() them each frame before begin(). The
        // 16 probes nearest to the camera, of those in view, are used. Not owned; nullptr = none
        void setReflectionProbes(const ReflectionProbes* probes) {
            m_probes = probes;
            m_lightingDirty = true;
        }
        const ReflectionProbes* reflectionProbes() const { return m_probes; }
        // Of what is in view, off by default
        void setScreenReflections(const ScreenReflectionSettings& settings) {
            m_screenReflections = settings;
            m_lightingDirty = true;
        }
        const ScreenReflectionSettings& screenReflections() const { return m_screenReflections; }
        // Fog with shafts of light (#527), off by default; `time` in seconds moves its noise. Made for each
        // camera at the first draw after setCamera, with the lighting, local lights and shadows of then
        void setVolumetricFog(const VolumetricFogSettings& settings, double time = 0.0) {
            m_fogSettings = settings;
            m_fogTime = time;
            m_fogDirty = true;
        }
        const VolumetricFogSettings& volumetricFog() const { return m_fogSettings; }
        // For what others draw in this pass (SkyRenderer, SdfRenderer, particles; mge/fog.glsl): the fog of
        // this camera. Makes it if nothing was drawn yet, which reopens the pass: ask for currentPass() after
        const VolumetricFog& prepareVolumetricFog();
        // Sun shadows (#211): the shadow map rendered this frame (its last render()'s cascades), or nullptr.
        // The pointer is kept: set it before each frame's draws (and nullptr to turn shadows off)
        void setShadows(const ShadowMap* shadows) {
            m_shadows = shadows;
            m_shadowsDirty = true;
            m_lightGridDirty = true; // Which local light has the spot shadow (#212)
        }
        // texture == nullptr → white (vertex color only)
        void draw(const GpuMesh& mesh, const glm::mat4& model, const Texture2D* texture = nullptr,
                  MeshPass pass = MeshPass::Opaque, const MeshMaterial& material = {});
        // Skinned mesh (#201): its vertices are moved by palette joints [firstJoint, firstJoint + jointCount)
        // (JointPalette::add, uploaded before begin()), then by model. Same lighting, passes and stats as
        // draw()
        void drawSkinned(const GpuSkinnedMesh& mesh, const JointPalette& palette, std::uint32_t firstJoint,
                         std::uint32_t jointCount, const glm::mat4& model, const Texture2D* texture = nullptr,
                         MeshPass pass = MeshPass::Opaque, const MeshMaterial& material = {});
        // Same, with the mesh and its skinning buffer (GpuDevice::uploadSkinAttributes) held separately
        void drawSkinned(const GpuMesh& mesh, const GpuBuffer& skin, const JointPalette& palette,
                         std::uint32_t firstJoint, std::uint32_t jointCount, const glm::mat4& model,
                         const Texture2D* texture = nullptr, MeshPass pass = MeshPass::Opaque,
                         const MeshMaterial& material = {});
        // Morph targets (#368): the mesh with morph.count weighted target deltas (MorphDraw::select); a draw
        // with no active target is a plain draw()
        void drawMorphed(const GpuMesh& mesh, const MorphDraw& morph, const glm::mat4& model,
                         const Texture2D* texture = nullptr, MeshPass pass = MeshPass::Opaque,
                         const MeshMaterial& material = {});
        // Skinned + morphed: deltas in bind space, then skinning (as glTF)
        void drawSkinnedMorphed(const GpuMesh& mesh, const GpuBuffer& skin, const JointPalette& palette,
                                std::uint32_t firstJoint, std::uint32_t jointCount, const MorphDraw& morph,
                                const glm::mat4& model, const Texture2D* texture = nullptr,
                                MeshPass pass = MeshPass::Opaque, const MeshMaterial& material = {});
        // Draws an already sorted queue (RenderQueue::sort)
        void submit(const RenderQueue& queue);
        // From now on submit(queue) lets the GPU cull and draw the opaque and cutout meshes of the queue, all
        // of them before the others (#521). Not owned; nullptr = off
        void setGpuScene(GpuScene* scene) { m_gpuScene = scene; }
        GpuScene* gpuScene() const { return m_gpuScene; }
        // Draws the objects of a scene that this camera sees. False if the GPU can't (logged)
        bool submit(GpuScene& scene);
        // Notes what is drawn from now on, for motion vectors (#523): PostProcess::motion(), each frame. Not
        // owned; nullptr = off
        void setMotion(MotionVectors* motion) { m_motion = motion; }
        // Instancing (#214): `count` copies of mesh from instances[first…] (InstanceBuffer uploaded before
        // begin)
        void drawInstanced(const GpuMesh& mesh, const InstanceBuffer& instances, std::uint32_t first,
                           std::uint32_t count, const Texture2D* texture = nullptr,
                           MeshPass pass = MeshPass::Opaque, const MeshMaterial& material = {});
        // Skinned instancing (#214, crowds): `count` copies of a skinned mesh in one draw. Instance i takes
        // its model and tint from instances[first + i] and its pose from palette joints [firstJoint + i *
        // jointCount, …): JointPalette::add one pose per instance, in instance order, and pass the first
        // add()'s index
        void drawSkinnedInstanced(const GpuSkinnedMesh& mesh, const JointPalette& palette,
                                  std::uint32_t firstJoint, std::uint32_t jointCount,
                                  const InstanceBuffer& instances, std::uint32_t first, std::uint32_t count,
                                  const Texture2D* texture = nullptr, MeshPass pass = MeshPass::Opaque,
                                  const MeshMaterial& material = {});
        void drawSkinnedInstanced(const GpuMesh& mesh, const GpuBuffer& skin, const JointPalette& palette,
                                  std::uint32_t firstJoint, std::uint32_t jointCount,
                                  const InstanceBuffer& instances, std::uint32_t first, std::uint32_t count,
                                  const Texture2D* texture = nullptr, MeshPass pass = MeshPass::Opaque,
                                  const MeshMaterial& material = {});
        // Draws batchQueue() output: instanced batches from `instances`, single transparent items with draw()
        void submit(const std::vector<InstanceBatch>& batches, const InstanceBuffer& instances);
        // The part of a terrain in view (#525), after its update() before begin(). Its levels of detail are
        // chosen around the position given to setCamera; motion vectors take it as resting. False if it isn't
        // ready, or if the GPU can't (logged)
        bool draw(const Terrain& terrain);
        // Water (#526): the mesh lies along x and z, and the waves of the material move it at that time (in
        // seconds). After everything opaque and before what is transparent: the scene so far is copied, once
        // for each camera, and seen through the water and in it. That takes a target that shaders can read
        // (PostProcess::beginScene, a RenderTexture); right on the window the water is only blended over
        // what is there. Motion vectors take it as resting. False if the GPU can't (logged)
        bool drawWater(const GpuMesh& mesh, const glm::mat4& model, const WaterMaterial& water, double time);
        // Line list (pairs of GpuVertex, position + color) with depth testing and no depth write.
        // Used by DebugDraw::flush
        void drawLines(const GpuBuffer& vertices, std::uint32_t vertexCount);
        void end();

        // Active render pass and command buffer for complementary passes (SkyRenderer)
        const glm::mat4& viewProjection() const { return m_viewProjection; }
        SDL_GPURenderPass* currentPass() const { return m_pass.get(); }
        CommandBuffer* currentCommandBuffer() const { return m_cmd; }
        void resetBoundPipeline() {
            m_boundPipeline = nullptr;
            m_lightingDirty = true;
            m_localLightsDirty = true;
            m_shadowsDirty = true;
            m_materialDirty = true;
        }

        // From the current / last frame
        const RenderStats& stats() const { return m_stats; }
        std::uint32_t drawCalls() const { return m_stats.totalDrawCalls(); }
        std::uint64_t triangles() const { return m_stats.totalTriangles(); }

    private:
        // Vertex shader families; each has a pipeline per pass, back-face culled and double-sided (#363)
        enum class MeshKind {
            Static,
            Skinned,
            Instanced,
            SkinnedInstanced,
            Morphed,        // #368; pipelines created on first use
            SkinnedMorphed, // #368
            Scene           // GpuScene (#521); on first use too
        };
        static constexpr std::size_t kMeshKindCount = 7;
        static constexpr std::size_t kEagerMeshKinds = 4; // Pipelines created up front

        GpuDevice& m_device;
        SDL_GPUTextureFormat m_colorFormat;
        std::array<GpuShader, kMeshKindCount> m_vertexShaders;
        GpuShader m_fragment;
        GpuShader m_cutoutFragment;
        GpuShader m_sceneFragment; // With the material table of a GpuScene
        GpuShader m_sceneCutoutFragment;
        // [kind][pass][doubleSided]; double-sided pipelines are created on first use
        std::array<GpuGraphicsPipeline, kMeshKindCount * kMeshPassCount * 2> m_pipelines;
        GpuGraphicsPipeline m_lines;
        GpuGraphicsPipeline m_terrain; // On first use
        GpuGraphicsPipeline m_water;
        GpuGraphicsPipeline m_blendedWater; // Without an image of the scene
        GpuSampler m_sampler;
        GpuSampler m_materialSampler;                             // Linear + repeat for the PBR maps (#363)
        std::unordered_map<std::uint32_t, GpuSampler> m_samplers; // TextureSampler::key() → sampler (#407)
        SDL_GPUSampler* samplerFor(const TextureSampler& sampler);
        Texture2D m_white;
        MeshMaterial m_pushedMaterial;
        bool m_materialDirty = true;
        GpuTexture m_depth;
        std::uint32_t m_depthWidth = 0;
        std::uint32_t m_depthHeight = 0;
        SDL_GPUTexture* m_passDepth = nullptr; // m_depth, or the one of a RenderTexture
        SceneDepth m_sceneDepth;
        PixelRect m_viewport;
        void keepDepthCamera();
        glm::uvec2 m_viewportSize{0};
        GpuScene* m_gpuScene = nullptr;
        MotionVectors* m_motion = nullptr;

        CommandBuffer* m_cmd = nullptr;
        bool m_keepColor = false;        // beginOverlay
        std::optional<GpuScope> m_scope; // Around the pass
        RenderPass m_pass;
        const SDL_GPUGraphicsPipeline* m_boundPipeline = nullptr;
        glm::mat4 m_viewProjection = glm::mat4(1.0f);
        glm::vec3 m_cameraPosition = glm::vec3(0.0f);
        Lighting m_lighting = Lighting::unlit();
        bool m_lightingDirty = true;
        std::vector<LocalLight> m_localLights;
        LightClusters m_clusters;
        const DecalSet* m_decals = nullptr;
        DecalSet m_noDecals; // Its textures are bound when there is none
        LightClusters m_decalClusters;
        bool m_lightGridDirty = true;   // The camera, the lights, their shadows or the decals changed
        bool m_localLightsDirty = true; // Only the uniform has to be pushed again
        const ShadowMap* m_shadows = nullptr;
        bool m_shadowsDirty = true;
        GpuTexture m_noShadows; // 1×1 depth array bound when there is no shadow map
        // m_lighting.environment once it is usable, else nullptr
        const EnvironmentMap* environment() const;
        const ReflectionProbes* m_probes = nullptr;
        GpuTexture m_noProbes;
        // Images of the scene (#526): with everything up to the water, and the whole last frame
        ScreenReflectionSettings m_screenReflections;
        SceneCopy m_sceneCopy;
        SceneCopy m_lastFrame;
        struct CopiedView { // The part of a copy that a camera saw
            PixelRect rect;
            glm::mat4 viewProjection{1.0f};
        };
        std::vector<CopiedView> m_lastViews; // In m_lastFrame
        std::vector<CopiedView> m_passViews; // Of this pass so far
        SDL_GPUTexture* m_target = nullptr;
        glm::uvec2 m_targetSize{0};
        bool m_wholeFrame = false;       // The pass is one for m_lastFrame
        bool m_copied = false;           // m_sceneCopy is of this camera
        bool m_waterReflections = false; // While water is drawn
        bool m_waterDrawn = false;
        void beginView();
        bool copyScene();
        // Between the two, work outside of the pass; then it goes on with what was there
        void pausePass();
        bool resumePass();
        VolumetricFogSettings m_fogSettings;
        double m_fogTime = 0.0;
        VolumetricFog m_fog;
        bool m_fogDirty = true; // Not made for this camera yet
        // What the shaders see now: the copy, the part of it, or nullptr
        const SceneCopy* shownScene(CopiedView& view) const;
        GpuTexture m_noEnvironment; // 1×1 black cubemap bound when there is no EnvironmentMap (#364)
        GpuSampler m_shadowSampler;
        RenderStats m_stats;

        bool beginPass(CommandBuffer& cmd, SDL_GPUTexture* target, SDL_GPUTexture* depthTexture,
                       const glm::vec4& clearColor);
        GpuGraphicsPipeline createPipeline(MeshKind kind, MeshPass pass, bool doubleSided);
        SDL_GPUGraphicsPipeline* pipelineFor(MeshKind kind, MeshPass pass, bool doubleSided);
        // Binds the pipeline, pushes the lighting and material if needed and binds the textures
        void prepareDraw(SDL_GPUGraphicsPipeline* pipeline, const Texture2D* texture,
                         const MeshMaterial& material);
        // What all of them have in common: the pipeline and the lighting
        void prepareLighting(SDL_GPUGraphicsPipeline* pipeline);
        // albedo, metallic-roughness, normal, occlusion, emissive, or what terrain.frag has there; then the
        // rest
        void bindTextures(const std::array<SDL_GPUTextureSamplerBinding, 5>& material);
        void countDraw(MeshPass pass, std::uint32_t indexCount);
        bool shadowed() const;
        void buildClusters();
        LightClusters::Uniform localLighting() const;
    };
}

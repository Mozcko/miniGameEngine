#pragma once

#include <mge/core/ecs/Camera.h>
#include <mge/gpu/CommandBuffer.h>
#include <mge/gpu/GpuDevice.h>
#include <mge/gpu/Shader.h>
#include <mge/graphics/MotionVectors.h>

#include <SDL3/SDL_gpu.h>
#include <glm/glm.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

// Post-processing chain (#215): the scene renders into an HDR target (RGBA16F, optionally at a lower render
// scale), then fullscreen passes run into the swapchain: bloom, exposure + tonemap, colour grading LUT,
// vignette, palette quantization with dithering, FXAA, and the game's own passes. UI is drawn afterwards.
// Per frame:
//
//     SDL_GPUTexture* scene = post.beginScene(frame->width, frame->height);
//     renderer.begin(*frame->cmd, scene, post.sceneWidth(), post.sceneHeight(), clear); … renderer.end();
//     post.apply(*frame->cmd, frame->swapchain);  // then ui.flush(...)
//
// With SSAO or depth of field, also post.setDepth(…) before apply(). With TAA or motion blur:
//     const CameraMatrices camera = post.setCamera(cameraMatrices(…));   // After beginScene()
//     renderer.setMotion(post.motion());                                 // Before the draws
//
// Everything drawn into the scene target uses PostProcess::kSceneFormat as its colour format (MeshRenderer,
// SkyRenderer, DebugDraw, …).
namespace mge {

    enum class Tonemap {
        None,
        Aces,
        AgX
    };

    enum class Antialiasing {
        None,
        Fxaa, // Luma edges + a short search, one pass
        Smaa, // SMAA 1x (#369): edges, blending weights from an area texture, neighbourhood blending
        // Temporal (#523): averages the last frames, each drawn a fraction of a pixel aside. The best one for
        // thin things and for what glitters. Needs setCamera() and setDepth() each frame, and the renderer's
        // setMotion(motion()); in a frame without them it is FXAA
        Taa
    };

    // SMAA area texture (#369), generated in code: the orthogonal patterns of SMAA 1x (Jimenez et al. 2012)
    // as an 80 × 80 RG8 image, rows top-down. Texel (16·e1 + √left, 16·e2 + √right) holds the coverage areas
    // for a pixel `left` pixels from the left end of an edge `left + right + 1` pixels long whose ends have
    // the crossing edges e1, e2 (0 none, 1 on the far side, 3 on the near side, 4 both).
    constexpr int kSmaaAreaSize = 80;
    std::vector<std::uint8_t> buildSmaaAreaTexture();
    // The two areas (into the pixel that owns the edge, into its neighbour) for one pattern entry
    glm::vec2 smaaOrthoArea(int e1, int e2, float left, float right);

    // Colour grading (CPU reference + generated LUT). Defaults = identity.
    struct ColorGrade {
        float contrast = 1.0f;    // Around mid-grey 0.5
        float saturation = 1.0f;  // 0 = greyscale
        float temperature = 0.0f; // −1 (cool/blue) … 1 (warm/orange)
        float tint = 0.0f;        // −1 (green) … 1 (magenta)
        glm::vec3 lift{0.0f};     // Added to shadows
        glm::vec3 gamma{1.0f};    // Midtone power (> 1 brightens)
        glm::vec3 gain{1.0f};     // Multiplies highlights
    };
    glm::vec3 applyColorGrade(const ColorGrade& grade, const glm::vec3& color);
    // size³ LUT as a (size·size) × size RGBA8 strip, row 0 at the top: pixel (r + b·size, g)
    std::vector<std::uint8_t> buildGradingLut(const ColorGrade& grade, int size = 16);

    struct PostSettings {
        // < 1: the scene renders at this fraction of the output and is upscaled with nearest filtering
        // (pixelated low-res look)
        float renderScale = 1.0f;
        bool bloom = false;
        float bloomThreshold = 0.8f; // Brightness where bloom starts (soft knee below it)
        float bloomKnee = 0.3f;
        float bloomIntensity = 0.6f;
        float bloomRadius = 1.0f; // Upsample filter radius in texels
        int bloomLevels = 5;      // Mip levels (each half the size of the previous one), 1–8
        Tonemap tonemap = Tonemap::None;
        float exposure = 1.0f;
        bool colorGrading = false;
        ColorGrade grade;
        float vignette = 0.0f; // 0 = off … 1 = black corners
        float vignetteRadius = 1.0f;
        float vignetteSoftness = 0.6f;
        int quantizeLevels = 0; // Levels per channel (e.g. 32 = 15-bit colour); 0 = off
        bool dither = true;     // Ordered 4×4 Bayer dithering before quantizing (in scene pixels)
        Antialiasing antialiasing = Antialiasing::None;
        float smaaThreshold = 0.1f; // SMAA luma edge threshold (0.05 catches more, 0.15 fewer)
        // TAA: the share of the new frame. Less is smoother, and what moves is blurred more
        float taaBlend = 0.1f;
        // Motion blur (#523): how much of a frame the shutter is open. 0 = off, 0.5 = like in a film. Needs
        // the same as TAA
        float motionBlur = 0.0f;
        float motionBlurLongest = 0.05f; // Of the image's height
        int motionBlurSamples = 12;      // 4–32
        bool fxaa = false;               // Legacy: same as antialiasing = Fxaa (when antialiasing is None)
        // Screen-space ambient occlusion (#366): needs setDepth() each frame. Half resolution + depth-aware
        // blur; darkens the scene in linear light (all light, not only ambient: post-processing can't
        // separate them)
        bool ssao = false;
        float ssaoRadius = 0.5f;     // Sampling hemisphere radius (view/world units)
        float ssaoIntensity = 1.5f;  // Occlusion scale (1: a fully enclosed point goes black)
        float ssaoBias = 0.02f;      // Depth bias (view units) against self-occlusion
        int ssaoSamples = 12;        // 4–32
        float ssaoSharpness = 20.0f; // Blur: falloff with the relative depth difference
        // Depth of field (#408): needs setDepth() each frame (perspective). Runs on the HDR scene before
        // tonemapping. Sharp within focalDistance ± focalRegion, then the blur grows over focalFalloff to
        // maxBlurRadius scene pixels (near and far). Off: no extra pass or target
        bool dof = false;
        float focalDistance = 5.0f;
        float focalRegion = 0.5f;
        float focalFalloff = 3.0f;
        float maxBlurRadius = 8.0f; // 1–32

        // "Modern": SSAO (when given depth) + bloom + ACES + slight grade + FXAA + soft vignette
        static PostSettings modern();
        // "PS1": quarter-ish render scale (nearest upscale), 15-bit colour with dithering
        static PostSettings ps1();
    };

    // Where a game pass runs (#408)
    enum class PostStage {
        Ldr, // After tonemapping, antialiasing: display-encoded, output size (the default)
        Hdr  // Before tonemapping: linear HDR scene, scene size (after depth of field)
    };
    struct PostPassOptions {
        PostStage stage = PostStage::Ldr;
        bool depth = false; // Bind the scene depth as uDepth (MGE_POST_DEPTH); needs setDepth()
    };

    class PostProcess {
    public:
        static constexpr SDL_GPUTextureFormat kSceneFormat = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT;

        // outputFormat: the format apply() writes (the swapchain's)
        PostProcess(GpuDevice& device, SDL_GPUTextureFormat outputFormat);
        bool valid() const { return m_valid; }

        void setSettings(const PostSettings& settings);
        const PostSettings& settings() const { return m_settings; }

        // Game passes, run in the order added: LDR ones after the built-in passes, HDR ones on the scene
        // before the composite. `fragment` includes "mge/post.glsl". Returns the pass index, or −1 if the
        // pipeline failed.
        int addPass(const ShaderCode& fragment, const PostPassOptions& options = {});
        void setPassEnabled(int pass, bool enabled);
        void setPassParams(int pass, const std::array<glm::vec4, 4>& params);
        int passCount() const { return static_cast<int>(m_custom.size()); }

        // Scene depth for SSAO (#366), depth of field and depth passes (#408): the depth buffer the scene was
        // drawn with (MeshRenderer::depthTexture(), sampleable, sceneWidth × sceneHeight) and the camera's
        // projection (not view-projection). Per frame; nullptr turns off what needs it. SSAO and depth of
        // field are only for perspective ones
        void setDepth(SDL_GPUTexture* depth, const glm::mat4& projection);
        // The camera of the scene, for TAA and motion blur (#523): call it after beginScene() and before
        // drawing, once per frame, and draw everything with the camera that it returns. With TAA that is
        // moved by a fraction of a pixel; otherwise it is the same one.
        CameraMatrices setCamera(const CameraMatrices& camera);
        // For MeshRenderer::setMotion, each frame; nullptr when nothing needs motion vectors
        MotionVectors* motion();
        // The next frame has nothing to do with the last one: a cut, a teleport. A camera that turns by more
        // than 30 degrees in one frame does it by itself
        void resetHistory() {
            m_historyFrames = 0;
            m_moved = false;
            if (m_motion) m_motion->forget();
        }
        // Whether TAA moves the camera. Off under MGE_DETERMINISTIC=1, where a frame should not depend on
        // its number: a still image is then the same as without TAA
        void setJitter(bool jitter) { m_jittering = jitter; }
        // Ambient visibility from the last apply() with SSAO (R8, half the scene size); for tests and
        // debugging
        const GpuTexture& ambientOcclusion() const { return m_ao[1]; }
        glm::uvec2 ambientOcclusionSize() const { return m_aoSize; }

        // Scene target for this frame's output size ((re)created on size or render-scale changes)
        SDL_GPUTexture* beginScene(std::uint32_t outputWidth, std::uint32_t outputHeight);
        std::uint32_t sceneWidth() const { return m_sceneWidth; }
        std::uint32_t sceneHeight() const { return m_sceneHeight; }
        SDL_GPUTexture* sceneTexture() const { return m_scene.get(); }

        // After the scene's render pass has ended: runs the chain into `output` (overwritten)
        void apply(CommandBuffer& cmd, SDL_GPUTexture* output, float time = 0.0f);
        // Fullscreen passes recorded by the last apply()
        std::uint32_t lastPassCount() const { return m_lastPasses; }

    private:
        struct CustomPass {
            GpuGraphicsPipeline pipeline;
            std::array<glm::vec4, 4> params{};
            bool enabled = true;
            PostPassOptions options;
        };
        Antialiasing antialiasing() const;
        bool needsMotion() const;
        SDL_GPUTexture* hdrTarget(); // The one that the HDR stage doesn't read now
        // TAA: the scene averaged with the frames before. nullptr if it isn't possible
        SDL_GPUTexture* resolveHistory(CommandBuffer& cmd, bool occlusion);
        SDL_GPUTexture* blurMotion(CommandBuffer& cmd, SDL_GPUTexture* scene);
        void createTargets(std::uint32_t outputWidth, std::uint32_t outputHeight);
        void rebuildLut();
        void fullscreen(CommandBuffer& cmd, SDL_GPUTexture* target, bool clear,
                        const GpuGraphicsPipeline& pipeline, const SDL_GPUTextureSamplerBinding* samplers,
                        std::uint32_t samplerCount, const void* uniforms, std::uint32_t uniformSize);

        GpuDevice& m_device;
        SDL_GPUTextureFormat m_outputFormat;
        PostSettings m_settings;
        bool m_valid = false;

        GpuShader m_vertex;
        GpuGraphicsPipeline m_bloomDown;
        GpuGraphicsPipeline m_bloomUp;
        GpuGraphicsPipeline m_composite;
        GpuGraphicsPipeline m_fxaa;
        GpuGraphicsPipeline m_smaaEdges;
        GpuGraphicsPipeline m_smaaWeights;
        GpuGraphicsPipeline m_smaaBlend;
        GpuTexture m_smaaArea;
        std::array<GpuTexture, 2> m_smaaTargets; // Edges (RG8), blending weights (RGBA8), output size
        GpuGraphicsPipeline m_ssao;
        GpuGraphicsPipeline m_ssaoBlur;
        GpuGraphicsPipeline m_dof;
        std::array<GpuTexture, 2> m_hdr; // Scene-size HDR ping-pong for DoF and HDR passes, made on first use
        std::size_t m_hdrNext = 0;

        // #523
        GpuGraphicsPipeline m_taa;
        GpuGraphicsPipeline m_motionTiles;
        GpuGraphicsPipeline m_motionSpread;
        GpuGraphicsPipeline m_motionBlur;
        std::unique_ptr<MotionVectors> m_motion;
        std::array<GpuTexture, 2> m_history; // The last average, and the one before
        std::array<GpuTexture, 2> m_tiles;   // Longest motions
        glm::uvec2 m_tileCount{0};
        bool m_jittering = true;
        bool m_cameraSet = false; // In this frame
        CameraMatrices m_camera;  // Without jitter
        glm::mat4 m_drawn{1.0f};  // View-projection with it
        glm::vec2 m_jitter{0.0f};
        std::uint32_t m_jitterIndex = 0;
        glm::mat4 m_previousViewProjection{1.0f};
        glm::vec3 m_previousForward{0.0f};
        std::uint32_t m_historyFrames = 0; // In the average
        bool m_moved = false;              // m_previousViewProjection is of the last frame

        std::vector<CustomPass> m_custom;
        GpuSampler m_linear;
        GpuSampler m_nearest;

        GpuTexture m_scene;
        std::vector<GpuTexture> m_bloom; // Level i: scene / 2^(i+1)
        std::vector<glm::uvec2> m_bloomSizes;
        std::array<GpuTexture, 2> m_ping; // Output-size LDR targets (ping-pong)
        GpuTexture m_black;               // 1×1, for bloom off
        std::array<GpuTexture, 2> m_ao;   // SSAO raw, blurred (half scene size)
        glm::uvec2 m_aoSize{0u};
        SDL_GPUTexture* m_depth = nullptr;
        glm::mat4 m_projection{1.0f};
        GpuTexture m_lut;
        int m_lutSize = 0;
        bool m_lutDirty = true;
        std::uint32_t m_outputWidth = 0;
        std::uint32_t m_outputHeight = 0;
        std::uint32_t m_sceneWidth = 0;
        std::uint32_t m_sceneHeight = 0;
        float m_targetsScale = 0.0f;
        int m_targetsBloomLevels = 0;
        std::uint32_t m_lastPasses = 0;
    };

} // namespace mge

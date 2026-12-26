#pragma once

#include <mge/gpu/CommandBuffer.h>
#include <mge/gpu/GpuDevice.h>
#include <mge/graphics/MorphTargets.h>
#include <mge/graphics/RenderQueue.h>
#include <mge/graphics/Texture2D.h>

#include <glm/glm.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace mge {

    class GpuScene;
    class JointPalette;

    // Where each pixel of a frame was in the last one (#523), for temporal antialiasing and motion blur.
    // PostProcess::motion() is one, and MeshRenderer::setMotion fills it: it notes the opaque and cutout
    // meshes, finds each of them in the last frame, and those that moved, or whose joints or morph weights
    // did, are drawn into an image of motions. For everything else the camera's own movement is enough,
    // which follows from the depth: that includes instanced meshes (InstanceBuffer), which count as resting.
    //
    // Which mesh is which: the one with the same DrawItem::object, else the one in the same place of the
    // queue, else (draw()) the one that is drawn as often before in the frame. If a mesh is taken for
    // another one for a frame, its edges are rough for a moment.
    class MotionVectors {
    public:
        static constexpr SDL_GPUTextureFormat kFormat = SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT;

        explicit MotionVectors(GpuDevice& device);
        bool valid() const { return m_valid; }

        // --- By MeshRenderer. Meshes and textures have to be there until render() ---

        void add(const RenderQueue& queue);
        void add(GpuScene& scene); // What it was told with setModel
        void add(const DrawItem& item);
        void addSkinned(const GpuMesh& mesh, const GpuBuffer& skin, const JointPalette& palette,
                        std::uint32_t firstJoint, std::uint32_t jointCount, const MorphDraw& morph,
                        const DrawItem& item);
        void discard(); // What was noted since the last render()
        void forget();  // Also the last frame: everything is new in the next one, and so rests

        // --- After the scene's pass: by PostProcess ---

        struct Cameras {
            glm::mat4 drawn{1.0f}; // The view-projection of the scene, with the jitter
            glm::vec2 jitter{0.0f};
            glm::mat4 previous{1.0f}; // Of the last frame, without jitter
        };
        // depth: that the scene left, of that size. False: nothing was drawn
        bool render(CommandBuffer& cmd, SDL_GPUTexture* depth, const glm::uvec2& size,
                    const Cameras& cameras);
        // RG16F: now − before, as fractions of the image (y down)
        const GpuTexture& texture() const { return m_texture; }
        std::uint32_t moved() const { return m_moved; } // Meshes that the last render() drew

    private:
        static constexpr std::uint32_t kNone = 0xffffffffu;
        struct Object {
            std::uint64_t key = 0; // 0: `before` is known
            glm::mat4 model{1.0f};
            glm::mat4 before{1.0f};
            SDL_GPUBuffer* vertices = nullptr;
            SDL_GPUBuffer* indices = nullptr;
            SDL_GPUBuffer* skin = nullptr;
            std::uint32_t indexCount = 0;
            std::uint32_t firstIndex = 0;
            std::int32_t vertexOffset = 0;
            std::uint32_t firstJoint = 0;
            std::uint32_t jointCount = 0;
            std::uint32_t morph = kNone;       // In Frame::morphs
            const Texture2D* cutout = nullptr; // The texture with the holes
        };
        struct Frame {
            std::vector<Object> objects;
            std::vector<glm::mat4> joints;
            std::vector<MorphDraw> morphs;
            void clear();
        };
        // Key → number, without allocations once it has grown
        class Table {
        public:
            void clear(std::size_t count);
            std::uint32_t& at(std::uint64_t key); // New ones: kNone
            std::uint32_t find(std::uint64_t key) const;

        private:
            struct Entry {
                std::uint64_t key = 0; // 0: free
                std::uint32_t value = kNone;
            };
            std::vector<Entry> m_entries;
            std::size_t m_used = 0;
            std::size_t slot(std::uint64_t key) const;
        };
        std::uint64_t keyOf(const GpuMesh& mesh, const DrawItem& item, bool queued);
        void note(const GpuMesh& mesh, const DrawItem& item, bool queued);
        bool changed(const Object& now, const Object& before) const;
        SDL_GPUGraphicsPipeline* pipelineFor(bool skinned, bool morphed, bool cutout);
        void drawMoved(CommandBuffer& cmd, SDL_GPUTexture* depth, const Cameras& cameras);

        GpuDevice& m_device;
        bool m_valid = false;
        GpuGraphicsPipeline m_camera;
        std::array<GpuGraphicsPipeline, 8> m_pipelines; // Made when needed
        GpuSampler m_nearest;
        Texture2D m_white;
        GpuTexture m_texture;
        glm::uvec2 m_size{0};
        Frame m_now, m_before;
        Table m_draws;  // How often a mesh was drawn in this frame
        Table m_places; // Where an object is in m_before
        std::uint32_t m_queues = 0;
        bool m_forgotten = false; // Until the next render()
        GpuBuffer m_joints;       // The joints of m_now, and then those of m_before
        std::uint32_t m_jointCapacity = 0;
        std::vector<glm::mat4> m_jointUpload;
        struct Moved {
            std::uint32_t object = 0;
            std::uint32_t before = kNone;
        };
        std::vector<Moved> m_movedObjects;
        std::uint32_t m_moved = 0;
    };

} // namespace mge

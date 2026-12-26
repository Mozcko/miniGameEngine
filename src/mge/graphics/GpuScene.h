#pragma once

#include <mge/gpu/CommandBuffer.h>
#include <mge/gpu/GpuDevice.h>
#include <mge/graphics/RenderQueue.h>

#include <glm/glm.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace mge {

    // Meshes that stay on the GPU, which decides what each camera draws (#521): compute shaders leave out
    // what is outside of the view or behind other objects, and write the draw commands. The CPU sends only
    // what changed, and records one draw for all objects that share their buffers and textures. The image is
    // that of the CPU path. For thousands of objects; a few hundred are as fast without it.
    //
    // For a game with a RenderQueue: its submit() goes through the scene then, also for shadows.
    //     m_scene = std::make_unique<GpuScene>(device);
    //     m_renderer->setGpuScene(m_scene.get());
    //     m_shadowMap->setGpuScene(m_scene.get());
    //     … queue.clear(); queue.add(…); m_renderer->submit(queue);   // cull() is not needed
    // An item that is added in the same place each frame, and didn't change, is not sent again.
    //
    // Or without a queue, so that nothing is done for an object that rests:
    //     GpuScene::Id rock = m_scene->add({&mesh, model, &texture});
    //     m_scene->setModel(rock, moved);                             // Only if it moved
    //     … m_renderer->submit(*m_scene);                             // And shadowPass.submit(*m_scene)
    //
    // Opaque and cutout meshes without morph targets, as many as memory allows. The others of a queue are
    // drawn as before. Meshes and textures must live as long as something uses them here; they may change.
    // Release the scene before the device.
    class GpuScene {
    public:
        using Id = std::uint32_t;
        static constexpr Id kNoObject = 0xffffffffu;

        explicit GpuScene(GpuDevice& device);
        bool valid() const;

        // Leaves out what is behind large objects of this frame, in the views of a MeshRenderer. Their depth
        // is drawn first, so nothing is missing or late. Turn it off for scenes where little is hidden.
        bool occlusion = true;
        // Objects that high hide others, if opaque: 0.1 = a tenth of the view's height. Less: more is hidden,
        // but more has to be drawn before.
        float occluderSize = 0.1f;

        // Whether add() takes it
        static bool accepts(const DrawItem& item) {
            return item.mesh && !item.mesh->empty() && item.pass != MeshPass::Transparent &&
                   item.morph.count == 0;
        }

        // The ids of removed objects are given again
        Id add(const DrawItem& item); // kNoObject if not accepted
        bool set(Id id, const DrawItem& item);
        void setModel(Id id, const glm::mat4& model);
        void remove(Id id);
        void clear();
        std::size_t size() const { return m_size; }

        // Has the objects of the queue from now on, and no others. Does nothing if it is still the same.
        void setQueue(const RenderQueue& queue);

        // --- For renderers: MeshRenderer::submit and ShadowPass::submit use these ---

        // Draws with one call: the same buffers, textures and pipeline
        struct Batch {
            const GpuMesh* mesh = nullptr; // One of them, for the buffers
            const Texture2D* texture = nullptr;
            MeshPass pass = MeshPass::Opaque;
            MeshMaterial material; // One of them, for the textures; the numbers are in the table
            std::uint32_t firstCommand = 0;
            std::uint32_t commandCount = 0;
        };
        // Uploads what changed, and culls for one camera. This is submitted before `frame`, where a pass can
        // be open; record the draws before the next cull(). viewport: in pixels, zero = without occlusion.
        // False if it isn't possible (logged): nothing can be drawn.
        bool cull(CommandBuffer& frame, const glm::mat4& viewProjection,
                  const glm::uvec2& viewport = glm::uvec2(0));
        const std::vector<Batch>& batches() const { return m_batches; }
        // Records a batch: the caller has bound a pipeline with mesh_scene.vert, its view-projection and the
        // textures
        void draw(SDL_GPURenderPass* pass, const Batch& batch) const;

        // --- For tools and tests ---

        // Objects whose model matrix changed since the last call; the first call only starts to watch them.
        // For MotionVectors
        struct Moved {
            const GpuMesh* mesh = nullptr;
            const Texture2D* texture = nullptr;
            MeshPass pass = MeshPass::Opaque;
            glm::mat4 now{1.0f};
            glm::mat4 before{1.0f};
        };
        std::vector<Moved> takeMoved();

        struct Uploads {
            std::uint32_t objects = 0;  // Sent to the GPU
            std::uint32_t rebuilds = 0; // Times that the list of draws was made again
        };
        // Of all cull() since the last call
        Uploads takeUploads();
        struct Drawn {
            std::uint32_t objects = 0;
            std::uint64_t triangles = 0;
        };
        // What the last cull() left. Waits for the GPU
        Drawn readDrawn() const;

    private:
        // As in gpu_scene.glsl
        struct Object {
            glm::mat4 model;
            glm::uvec4 material;
        };
        struct Material {
            glm::vec4 detail;
            glm::vec4 flash;
            glm::vec4 pbr;
            glm::vec4 emissive;
        };
        struct Draw {
            glm::vec4 bounds;
            std::uint32_t indexCount;
            std::uint32_t firstIndex;
            std::int32_t vertexOffset;
            std::uint32_t firstEntry;
            std::uint32_t entryCount;
            std::uint32_t occluder;
            glm::uvec2 unused;
        };
        static constexpr std::uint32_t kNone = 0xffffffffu;

        // Values that objects share, each in a slot while somebody uses it
        template <typename T> class Shared {
        public:
            struct Slot {
                T value{};
                std::uint32_t users = 0;
                std::size_t hash = 0;
            };
            // The slot of an equal value, or of a new one; with one more user
            std::uint32_t acquire(std::size_t hash, const T& value);
            void hold(std::uint32_t slot) { slots[slot].users++; }
            bool release(std::uint32_t slot); // True if it was the last user
            void clear();
            std::vector<Slot> slots;

        private:
            std::vector<std::uint32_t> m_free;
            std::unordered_multimap<std::size_t, std::uint32_t> m_index;
        };
        struct MeshEntry {
            const GpuMesh* mesh = nullptr;
            SDL_GPUBuffer* vertices = nullptr;
            SDL_GPUBuffer* indices = nullptr;
            std::uint32_t indexCount = 0;
            std::uint32_t firstIndex = 0;
            std::int32_t vertexOffset = 0;
            glm::vec4 bounds{0.0f};
            bool operator==(const MeshEntry& o) const { return mesh == o.mesh; }
        };
        struct MaterialEntry {
            const Texture2D* texture = nullptr;
            MeshMaterial material;
            std::uint32_t surface = 0;
            bool operator==(const MaterialEntry& o) const {
                return texture == o.texture && material == o.material;
            }
        };
        // What has to be bound for a material: the ones that agree here can share a draw
        struct Surface {
            std::array<const Texture2D*, 5> textures{};
            TextureSampler sampler;
            TextureSampler mapSampler;
            bool doubleSided = false;
            bool operator==(const Surface& o) const {
                return textures == o.textures && sampler == o.sampler && mapSampler == o.mapSampler &&
                       doubleSided == o.doubleSided;
            }
        };
        struct Group { // Becomes a draw command
            std::uint32_t mesh = 0;
            std::uint32_t surface = 0;
            MeshPass pass = MeshPass::Opaque;
            bool operator==(const Group& o) const {
                return mesh == o.mesh && surface == o.surface && pass == o.pass;
            }
        };
        struct Slot {                   // An object
            std::uint32_t mesh = kNone; // kNone: free
            std::uint32_t material = kNone;
            std::uint32_t group = kNone;
        };

        bool same(Id id, const DrawItem& item) const;
        void assign(Id id, const DrawItem& item);
        void release(const Slot& slot);
        void touch(Id id);
        void refresh(); // Meshes and textures that changed in place
        void rebuild();
        bool upload(CommandBuffer& cmd, bool objectsInUse);
        bool reserveViews(const glm::uvec2& viewport);
        void runCull(CommandBuffer& cmd, const glm::mat4& viewProjection, const glm::uvec2& viewport,
                     bool occluders, bool occluded);
        void drawPyramid(CommandBuffer& cmd, const glm::mat4& viewProjection, const glm::uvec2& viewport);

        GpuDevice& m_device;
        std::vector<Object> m_objects; // As on the GPU
        std::vector<Slot> m_slots;     // Same index
        std::vector<Id> m_free;
        std::vector<std::uint8_t> m_seen; // setQueue
        std::size_t m_size = 0;
        Shared<MeshEntry> m_meshes;
        Shared<MaterialEntry> m_materials;
        Shared<Surface> m_surfaces;
        Shared<Group> m_groups;
        bool m_fromQueue = false;
        std::uint64_t m_queueRevision = 0;
        std::size_t m_queueSize = 0;

        // What the GPU doesn't have yet
        std::vector<Id> m_changed;
        std::vector<std::uint8_t> m_isChanged;
        // For takeMoved
        void noteMove(Id id);
        bool m_watchMoves = false;
        std::unordered_map<Id, glm::mat4> m_movedFrom;
        bool m_groupsChanged = true;
        bool m_materialsChanged = true;
        std::vector<Material> m_materialTable;
        std::vector<glm::uvec2> m_entries;
        std::vector<Draw> m_draws;
        std::vector<Batch> m_batches;
        std::uint64_t m_lastFrame = 0; // CommandBuffer::serial() of the last cull()
        Uploads m_uploads;

        GpuTransferBuffer m_staging;
        std::uint32_t m_stagingBytes = 0;
        // Buffers with room for so many elements
        struct Storage {
            GpuBuffer buffer;
            std::uint32_t capacity = 0;
        };
        bool reserve(Storage& storage, std::size_t count, std::size_t bytes, SDL_GPUBufferUsageFlags usage);
        Storage m_objectBuffer, m_materialBuffer, m_entryBuffer, m_drawBuffer;
        // Written by the GPU for each view
        Storage m_blocks, m_visible, m_commands, m_pyramid;
        GpuTexture m_depth; // Of the occluders
        glm::uvec2 m_depthSize{0};
        bool m_depthReadable = false;
        GpuSampler m_nearest;
        GpuComputePipeline m_cullPipeline, m_countPipeline, m_listPipeline, m_commandPipeline,
            m_depthPipeline, m_pyramidPipeline;
        GpuGraphicsPipeline m_occluders, m_doubleSidedOccluders;
    };

} // namespace mge

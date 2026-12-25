#pragma once

#include <mge/core/Jobs.h>
#include <mge/voxel/ChunkLod.h>
#include <mge/voxel/ChunkMesher.h>
#include <mge/voxel/VoxelWorld.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace mge {

    struct StreamingSettings {
        int loadRadius = 5;   // Columns (Chebyshev distance in X/Z) loaded around the center
        int meshRadius = 4;   // Meshed columns (< loadRadius so neighbours already have data)
        int unloadMargin = 2; // Hysteresis: unloaded only beyond loadRadius + unloadMargin
        int minChunkY = 0;    // Vertical chunk range (inclusive)
        int maxChunkY = 0;
        // Chunks being generated or meshed, or done and waiting for an update. 0 = 2 * maxResultsPerUpdate:
        // what the next update can take, and as much again to keep the threads busy meanwhile.
        int maxJobsInFlight = 0;
        int maxResultsPerUpdate = 16; // Generations and meshes applied/returned per update
        // 0 = no limit. If more chunks are loaded, the farthest outside the mesh radius are unloaded
        std::size_t maxLoadedChunks = 0;
        ChunkMeshOptions meshOptions;

        // LOD ring radii (horizontal Chebyshev distance where each LOD ends).
        // For example {6, 12, 24} -> LOD 0 up to radius 6, LOD 1 up to radius 12, LOD 2 up to radius 24.
        // 0 (or lodRadius[0] == 0) disables LOD (previous behaviour: all LOD 0 up to meshRadius).
        // Note: LOD 0 hysteresis may keep a chunk at LOD 0 one ring farther than
        // lodRadius[0] (up to lodRadius[0] + 1) to avoid remeshing oscillations at the boundary.
        std::array<int, 3> lodRadius = {0, 0, 0};

        bool lodEnabled() const { return lodRadius[0] > 0; }

        int maxMeshRadius() const {
            if (!lodEnabled()) return meshRadius;
            if (lodRadius[2] > 0) return lodRadius[2];
            if (lodRadius[1] > 0) return lodRadius[1];
            return lodRadius[0];
        }
    };

    struct StreamingStats {
        std::size_t loaded = 0;          // Chunks with data
        std::size_t pendingGenerate = 0; // Being generated (see maxJobsInFlight)
        std::size_t pendingMesh = 0;     // Being meshed
        std::size_t pooled = 0;          // Chunks in VoxelWorld's pool
        // Requests that came to nothing, done or not (chunk edited, unloaded or too far, or LOD changed)
        std::size_t discarded = 0;
        std::size_t cpuBytes() const { return loaded * sizeof(ChunkData); }
    };

    // Mesh returned by the streamer for a chunk
    struct StreamMesh {
        ChunkCoord coord;
        ChunkMesh mesh;
        int lod = 0;
    };

    // What the game needs to do after an update
    struct StreamUpdate {
        std::vector<StreamMesh> meshes;   // Upload to GPU with its LOD level (replaces previous)
        std::vector<ChunkCoord> unloaded; // Free their GPU meshes
    };

    // Loads, meshes, and unloads chunks around a moving point (#57). With a JobSystem, generates and
    // meshes on worker threads (#56): the main thread only inserts results and captures snapshots, with a
    // per-update budget, so crossing into a new chunk does not stall the frame. Without a JobSystem, runs
    // the same logic on the main thread (tests, headless programs), with the same per-update budget.
    //   - Nearest first, and each thread picks the most urgent chunk when it is about to start (#503): moving
    //     away drops what is still waiting. Jobs of other systems wait for one chunk at most.
    //   - Memory stays bounded by the unload radius (and maxLoadedChunks).
    //   - Stale results (chunk unloaded, edited after requesting the mesh, or outdated LOD) are discarded.
    // VoxelWorld (and its registry) must outlive the streamer; Application waits for jobs before onShutdown.
    class ChunkStreamer {
    public:
        ChunkStreamer(VoxelWorld& world, StreamingSettings settings, JobSystem* jobs = nullptr);
        ~ChunkStreamer();
        ChunkStreamer(const ChunkStreamer&) = delete;
        ChunkStreamer& operator=(const ChunkStreamer&) = delete;

        // center: camera/player chunk (only X and Z matter: full vertical columns are loaded). Rethrows what
        // the generator throws; the next call goes on, and asks for that chunk again.
        StreamUpdate update(const ChunkCoord& center);

        StreamingStats stats() const;
        const StreamingSettings& settings() const { return m_settings; }
        void setSettings(StreamingSettings settings);

        // Clears the LOD map and marks all loaded chunks dirty to force remeshing
        void remeshAll();

        // Current LOD level assigned to the chunk (-1 if not meshed)
        int chunkLod(const ChunkCoord& coord) const;

        // Target LOD level for a coordinate given the center and its current LOD (with 1-chunk hysteresis)
        int targetLod(const ChunkCoord& coord, const ChunkCoord& center, int currentLod = -1) const;

        // Is everything corresponding to center already loaded and meshed? (tests, loading screens)
        bool idle() const { return inFlight() == 0 && m_lastUpdateIdle; }

        // Hook called on the main thread before inserting and meshing a newly generated chunk
        void onChunkInserted(std::function<void(const ChunkCoord&, ChunkData&)> callback) {
            m_onChunkInserted = std::move(callback);
        }

    private:
        struct Candidate {
            ChunkCoord coord;
            std::uint32_t urgency = 0; // The lowest goes first
            bool operator<(const Candidate& o) const {
                return urgency != o.urgency ? urgency < o.urgency : coord < o.coord;
            }
        };
        struct Task; // A chunk to generate or to mesh, and then its result
        struct Work; // What the main thread and the jobs share

        static int columnDistance(const ChunkCoord& a, const ChunkCoord& b);
        void applySettings(StreamingSettings settings);
        std::uint32_t urgencyOf(const ChunkCoord& coord) const;
        bool neighboursReady(const ChunkCoord& coord) const;
        std::size_t inFlight() const { return m_generating.size() + m_meshing.size(); }
        bool full() const; // As many in flight as allowed

        bool isStale(const Task& task, int loadRadius) const;
        void dropStale(std::vector<std::unique_ptr<Task>>& tasks, int loadRadius);
        void discard(std::unique_ptr<Task> task);
        void updateUrgency(std::vector<std::unique_ptr<Task>>& tasks) const;
        void takeResults(bool lookAgain);
        void collectResults(int& budget);
        void insertChunk(const ChunkCoord& coord, ChunkData& data);
        void unloadFar(bool lookAgain);
        void unload(const ChunkCoord& coord);
        void findMissing();
        void findLodChanges();
        void requestMeshes(int& budget);
        void requestGeneration(int& budget);

        std::unique_ptr<Task> newTask(const ChunkCoord& coord, int lod);
        void recycle(std::unique_ptr<Task> task);
        void submitTasks();

        VoxelWorld& m_world;
        StreamingSettings m_settings;
        JobSystem* m_jobs;
        std::shared_ptr<Work> m_work;                   // Null without a JobSystem
        std::vector<std::unique_ptr<Task>> m_requested; // By this update, to submit together
        std::vector<std::unique_ptr<Task>> m_finished;  // By the jobs, to collect: the most urgent last
        std::vector<std::unique_ptr<Task>> m_free;      // For their memory
        std::unordered_set<ChunkCoord, ChunkCoordHash> m_generating; // In flight
        std::unordered_set<ChunkCoord, ChunkCoordHash> m_meshing;
        std::unordered_map<ChunkCoord, int, ChunkCoordHash> m_chunkLod;
        std::function<void(const ChunkCoord&, ChunkData&)> m_onChunkInserted;

        // Which chunks to load and unload is only looked up when the center moves, or when something else
        // changes the world or the settings
        ChunkCoord m_center;
        std::uint64_t m_worldRevision = 0; // Last one seen, plus the changes made here
        bool m_lookAgain = true;
        std::vector<Candidate> m_missing; // To generate: the most urgent last

        StreamUpdate m_out; // Of this update, or of one that threw: nothing is lost

        std::size_t m_discarded = 0;
        bool m_lastUpdateIdle = false;
    };

} // namespace mge

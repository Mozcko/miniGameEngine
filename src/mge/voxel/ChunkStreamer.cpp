#include <mge/voxel/ChunkStreamer.h>

#include <mge/core/ScratchVector.h>

#include <algorithm>
#include <condition_variable>
#include <cstdlib>
#include <exception>
#include <iterator>
#include <mutex>
#include <utility>

namespace mge {

    // Goes from the main thread to a job and back, and is then used again for another chunk with the same
    // memory
    struct ChunkStreamer::Task : Candidate {
        bool generates() const { return lod < 0; }

        int lod = -1;                      // To mesh it with; -1 = to generate it
        ChunkSnapshot snapshot;            // For meshing it
        std::unique_ptr<ChunkData> blocks; // The result of generating it
        ChunkMesh mesh;                    // The result of meshing it
        std::exception_ptr error;
    };

    struct ChunkStreamer::Work {
        Work(const VoxelWorld& world, JobSystem& jobSystem)
            : generator(world.generator()), registry(world.registry()), jobs(jobSystem) {}

        // The top of a heap of tasks is the most urgent one
        static bool later(const std::unique_ptr<Task>& a, const std::unique_ptr<Task>& b) { return *b < *a; }

        // A job that does the most urgent task there is when its turn comes, and then goes back to the end
        // of the JobSystem's queue, behind the jobs of other systems. There are as many as threads while
        // tasks are waiting.
        static void submitWorker(const std::shared_ptr<Work>& work) {
            work->jobs.run([work] {
                if (work->doNext()) submitWorker(work);
            });
        }

        // False when nothing else is waiting
        bool doNext() {
            std::unique_lock<std::mutex> lock(mutex);
            if (!waiting.empty()) {
                std::pop_heap(waiting.begin(), waiting.end(), later);
                std::unique_ptr<Task> task = std::move(waiting.back());
                waiting.pop_back();
                const ChunkMeshOptions options = meshOptions;
                running++;
                lock.unlock();
                run(*task, options);
                lock.lock();
                finished.push_back(std::move(task));
                if (--running == 0) nothingRuns.notify_all();
            }
            if (!waiting.empty()) return true;
            workers--; // In the same lock, so that the main thread knows whether the next task needs a job
            return false;
        }

        void run(Task& task, const ChunkMeshOptions& options) const {
            try {
                if (task.generates()) {
                    if (task.blocks) {
                        task.blocks->fill(kAir);
                    } else {
                        task.blocks = std::make_unique<ChunkData>();
                    }
                    if (generator) generator->generate(task.coord, *task.blocks);
                } else {
                    task.mesh = buildLodChunkMesh(task.snapshot, registry, task.lod, options);
                }
            } catch (...) {
                task.error = std::current_exception();
            }
        }

        const TerrainGenerator* const generator;
        const BlockRegistry& registry;
        JobSystem& jobs;

        std::mutex mutex; // For the rest
        std::condition_variable nothingRuns;
        std::vector<std::unique_ptr<Task>> waiting; // A heap
        std::vector<std::unique_ptr<Task>> finished;
        ChunkMeshOptions meshOptions;
        unsigned workers = 0; // Jobs that haven't ended, whether they have started or not
        unsigned running = 0; // Tasks
    };

    ChunkStreamer::ChunkStreamer(VoxelWorld& world, StreamingSettings settings, JobSystem* jobs)
        : m_world(world), m_jobs(jobs) {
        if (jobs) m_work = std::make_shared<Work>(world, *jobs);
        applySettings(std::move(settings));
    }

    ChunkStreamer::~ChunkStreamer() {
        if (!m_work) return;
        // The generator and the registry have to outlive the running tasks. Jobs that start later find
        // nothing to do.
        std::unique_lock<std::mutex> lock(m_work->mutex);
        m_work->waiting.clear();
        m_work->nothingRuns.wait(lock, [this] { return m_work->running == 0; });
    }

    void ChunkStreamer::setSettings(StreamingSettings settings) {
        applySettings(std::move(settings));
        remeshAll();
    }

    void ChunkStreamer::applySettings(StreamingSettings settings) {
        m_settings = std::move(settings);
        if (m_settings.lodEnabled()) {
            m_settings.loadRadius = std::max(m_settings.loadRadius, m_settings.maxMeshRadius() + 1);
        } else {
            m_settings.meshRadius = std::min(m_settings.meshRadius, m_settings.loadRadius - 1);
        }
        m_lookAgain = true;
        if (m_work) {
            std::lock_guard<std::mutex> lock(m_work->mutex);
            m_work->meshOptions = m_settings.meshOptions;
        }
    }

    void ChunkStreamer::remeshAll() {
        m_chunkLod.clear();
        for (const ChunkCoord& c : m_world.loadedChunks()) {
            m_world.markDirty(c);
        }
        m_lookAgain = true; // The meshes requested so far are no longer needed
    }

    int ChunkStreamer::columnDistance(const ChunkCoord& a, const ChunkCoord& b) {
        return std::max(std::abs(a.x - b.x), std::abs(a.z - b.z));
    }

    int ChunkStreamer::chunkLod(const ChunkCoord& coord) const {
        auto it = m_chunkLod.find(coord);
        return it != m_chunkLod.end() ? it->second : -1;
    }

    int ChunkStreamer::targetLod(const ChunkCoord& coord, const ChunkCoord& center, int currentLod) const {
        if (!m_settings.lodEnabled()) {
            const int d = columnDistance(coord, center);
            return d <= m_settings.meshRadius ? 0 : -1;
        }

        const int d = columnDistance(coord, center);
        const int r0 = m_settings.lodRadius[0];
        const int r1 = m_settings.lodRadius[1];
        const int r2 = m_settings.lodRadius[2];
        const int maxR = m_settings.maxMeshRadius();

        if (d > maxR) return -1;

        // 1-chunk hysteresis to avoid flickering at ring boundaries
        if (currentLod == 0) {
            if (d <= r0 + 1) return 0;
            if (r1 > 0 && d <= r1 + 1) return 1;
            if (r2 > 0 && d <= r2) return 2;
            return -1;
        }
        if (currentLod == 1) {
            if (d <= r0) return 0;
            if (r1 > 0 && d <= r1 + 1) return 1;
            if (r2 > 0 && d <= r2) return 2;
            return -1;
        }
        if (currentLod == 2) {
            if (d <= r0) return 0;
            if (r1 > 0 && d <= r1) return 1;
            if (r2 > 0 && d <= r2) return 2;
            return -1;
        }

        // No previous LOD (currentLod < 0)
        if (d <= r0) return 0;
        if (r1 > 0 && d <= r1) return 1;
        if (r2 > 0 && d <= r2) return 2;
        return -1;
    }

    bool ChunkStreamer::neighboursReady(const ChunkCoord& c) const {
        // The 4 horizontal neighbours must have data; above and below as well, unless outside the vertical
        // range
        const ChunkCoord horizontal[4] = {
            {c.x - 1, c.y, c.z}, {c.x + 1, c.y, c.z}, {c.x, c.y, c.z - 1}, {c.x, c.y, c.z + 1}};
        for (const ChunkCoord& n : horizontal) {
            if (!m_world.isLoaded(n)) return false;
        }
        if (c.y > m_settings.minChunkY && !m_world.isLoaded({c.x, c.y - 1, c.z})) return false;
        if (c.y < m_settings.maxChunkY && !m_world.isLoaded({c.x, c.y + 1, c.z})) return false;
        return true;
    }

    // Rings from the center outwards, and each one from the middle of its sides to the corners. The mesh of a
    // chunk comes before the chunks of the next ring.
    std::uint32_t ChunkStreamer::urgencyOf(const ChunkCoord& coord) const {
        const int dx = std::abs(coord.x - m_center.x), dz = std::abs(coord.z - m_center.z);
        const auto ring = static_cast<std::uint32_t>(std::min(std::max(dx, dz), 0x7fff));
        const auto offCenter = static_cast<std::uint32_t>(std::min(std::min(dx, dz), 0x7fff));
        return (ring << 16) | offCenter;
    }

    bool ChunkStreamer::full() const {
        const int limit = m_settings.maxJobsInFlight > 0 ? m_settings.maxJobsInFlight
                                                         : 2 * std::max(1, m_settings.maxResultsPerUpdate);
        return inFlight() >= static_cast<std::size_t>(limit);
    }

    StreamUpdate ChunkStreamer::update(const ChunkCoord& center) {
        const int maxResults = std::max(1, m_settings.maxResultsPerUpdate);
        int budget = maxResults;

        const bool lookAgain = m_lookAgain || center.x != m_center.x || center.z != m_center.z ||
                               m_world.revision() != m_worldRevision;
        m_lookAgain = true; // If the generator throws, the next update has to
        m_center = center;
        m_worldRevision = m_world.revision();

        if (m_jobs) {
            takeResults(lookAgain);
            collectResults(budget);
        }
        unloadFar(lookAgain);
        if (lookAgain) {
            findMissing();
            findLodChanges();
        }
        requestMeshes(budget);
        requestGeneration(budget);
        if (m_jobs) {
            submitTasks();
        } else {
            requestMeshes(budget); // Of the chunks just generated
        }

        m_lookAgain = false;
        // Idle: nothing in flight and nothing new to do this update (budget untouched after requesting)
        m_lastUpdateIdle = budget == maxResults && m_out.meshes.empty() && inFlight() == 0;
        return std::exchange(m_out, {});
    }

    bool ChunkStreamer::isStale(const Task& task, int loadRadius) const {
        const bool loaded = m_world.isLoaded(task.coord);
        if (task.generates()) return loaded || columnDistance(task.coord, m_center) > loadRadius;
        // Unloaded, edited since the request, or in another LOD ring
        return !loaded || m_world.isDirty(task.coord) ||
               targetLod(task.coord, m_center, chunkLod(task.coord)) != task.lod;
    }

    void ChunkStreamer::dropStale(std::vector<std::unique_ptr<Task>>& tasks, int loadRadius) {
        const auto stale = std::partition(tasks.begin(), tasks.end(), [&](const std::unique_ptr<Task>& task) {
            return !isStale(*task, loadRadius);
        });
        for (auto task = stale; task != tasks.end(); ++task) discard(std::move(*task));
        tasks.erase(stale, tasks.end());
    }

    void ChunkStreamer::discard(std::unique_ptr<Task> task) {
        if (task->generates()) {
            m_generating.erase(task->coord);
        } else {
            m_meshing.erase(task->coord);
            m_world.markDirty(task->coord);
        }
        m_discarded++;
        recycle(std::move(task));
    }

    void ChunkStreamer::updateUrgency(std::vector<std::unique_ptr<Task>>& tasks) const {
        for (const std::unique_ptr<Task>& task : tasks) {
            task->urgency = urgencyOf(task->coord);
        }
    }

    void ChunkStreamer::takeResults(bool lookAgain) {
        const std::size_t left = m_finished.size(); // By the last update
        {
            std::lock_guard<std::mutex> lock(m_work->mutex);
            std::vector<std::unique_ptr<Task>>&waiting = m_work->waiting, &finished = m_work->finished;
            std::move(finished.begin(), finished.end(), std::back_inserter(m_finished));
            finished.clear();
            if (lookAgain) { // Before a job starts something that is no longer needed
                dropStale(waiting, m_settings.loadRadius);
                updateUrgency(waiting);
                std::make_heap(waiting.begin(), waiting.end(), Work::later);
            }
        }
        if (m_finished.size() == left && !lookAgain) return;

        // An exception of the generator goes to whoever called update(), who can go on calling it
        const auto failed =
            std::find_if(m_finished.begin(), m_finished.end(),
                         [](const std::unique_ptr<Task>& task) { return task->error != nullptr; });
        if (failed != m_finished.end()) {
            const std::exception_ptr error = std::exchange((*failed)->error, nullptr);
            discard(std::move(*failed));
            m_finished.erase(failed);
            std::rethrow_exception(error);
        }

        // A chunk that is already here is only too far when it would be unloaded
        if (lookAgain) dropStale(m_finished, m_settings.loadRadius + m_settings.unloadMargin);
        // Always in the same order, whichever one the threads finished them in
        updateUrgency(m_finished);
        std::sort(m_finished.begin(), m_finished.end(), Work::later);
    }

    void ChunkStreamer::collectResults(int& budget) {
        while (budget > 0 && !m_finished.empty()) {
            std::unique_ptr<Task> task = std::move(m_finished.back());
            m_finished.pop_back();
            if (isStale(*task, m_settings.loadRadius + m_settings.unloadMargin)) {
                discard(std::move(task));
                continue;
            }
            if (task->generates()) {
                m_generating.erase(task->coord);
                insertChunk(task->coord, *task->blocks);
            } else {
                m_meshing.erase(task->coord);
                m_chunkLod[task->coord] = task->lod;
                m_out.meshes.push_back({task->coord, std::move(task->mesh), task->lod});
            }
            recycle(std::move(task));
            budget--;
        }
    }

    void ChunkStreamer::insertChunk(const ChunkCoord& coord, ChunkData& data) {
        if (m_onChunkInserted) m_onChunkInserted(coord, data);
        m_world.insertChunk(coord, data);
        m_worldRevision++;
    }

    void ChunkStreamer::unload(const ChunkCoord& coord) {
        m_world.unloadChunk(coord);
        m_worldRevision++;
        m_chunkLod.erase(coord);
        m_out.unloaded.push_back(coord);
    }

    void ChunkStreamer::unloadFar(bool lookAgain) {
        if (lookAgain) {
            const int unloadRadius = m_settings.loadRadius + m_settings.unloadMargin;
            for (const ChunkCoord& c : m_world.loadedChunks()) {
                if (columnDistance(c, m_center) > unloadRadius) unload(c);
            }
        }

        // Memory budget: farthest first, never inside the mesh radius
        if (m_settings.maxLoadedChunks == 0 || m_world.chunkCount() <= m_settings.maxLoadedChunks) {
            return;
        }
        std::vector<ChunkCoord> loaded = m_world.loadedChunks();
        std::sort(loaded.begin(), loaded.end(), [this](const ChunkCoord& a, const ChunkCoord& b) {
            return columnDistance(a, m_center) > columnDistance(b, m_center);
        });
        for (const ChunkCoord& c : loaded) {
            if (m_world.chunkCount() <= m_settings.maxLoadedChunks) break;
            if (columnDistance(c, m_center) <= m_settings.maxMeshRadius()) break;
            unload(c);
        }
    }

    void ChunkStreamer::findMissing() {
        m_missing.clear();
        const int r = m_settings.loadRadius;
        for (int x = m_center.x - r; x <= m_center.x + r; x++) {
            for (int z = m_center.z - r; z <= m_center.z + r; z++) {
                for (int y = m_settings.minChunkY; y <= m_settings.maxChunkY; y++) {
                    const ChunkCoord c{x, y, z};
                    if (!m_world.isLoaded(c) && m_generating.count(c) == 0) {
                        m_missing.push_back({c, urgencyOf(c)});
                    }
                }
            }
        }
        std::sort(m_missing.rbegin(), m_missing.rend());
    }

    // Already-meshed chunks whose LOD ring changed
    void ChunkStreamer::findLodChanges() {
        if (!m_settings.lodEnabled()) return;
        for (const auto& [c, lod] : m_chunkLod) {
            if (m_meshing.count(c) != 0) continue; // Checked when its mesh arrives
            const int next = targetLod(c, m_center, lod);
            if (next >= 0 && next != lod) m_world.markDirty(c);
        }
    }

    void ChunkStreamer::requestMeshes(int& budget) {
        if (m_jobs ? full() : budget <= 0) return;
        ScratchVector<Candidate> candidates;
        m_world.eachDirty([&](const ChunkCoord& c) {
            if (columnDistance(c, m_center) > m_settings.maxMeshRadius() || m_meshing.count(c) != 0) return;
            if (neighboursReady(c)) candidates->push_back({c, urgencyOf(c)});
        });
        std::sort(candidates->begin(), candidates->end());

        for (const Candidate& candidate : *candidates) {
            const ChunkCoord& c = candidate.coord;
            const int lod = targetLod(c, m_center, chunkLod(c));
            if (lod < 0) continue;
            if (m_jobs) {
                if (full()) break;
                // The snapshot is captured here (main thread); the job only reads it
                std::unique_ptr<Task> task = newTask(c, lod);
                task->snapshot = ChunkSnapshot::capture(m_world, c, std::move(task->snapshot));
                m_requested.push_back(std::move(task));
                m_meshing.insert(c);
            } else {
                if (budget <= 0) break;
                const ChunkSnapshot snapshot = ChunkSnapshot::capture(m_world, c);
                m_out.meshes.push_back(
                    {c, buildLodChunkMesh(snapshot, m_world.registry(), lod, m_settings.meshOptions), lod});
                m_chunkLod[c] = lod;
                budget--;
            }
            m_world.clearDirty(c); // If edited in the meantime, it's dirty again and the result is discarded
        }
    }

    void ChunkStreamer::requestGeneration(int& budget) {
        while (!m_missing.empty() && (m_jobs ? !full() : budget > 0)) {
            // Respect memory budget: do not generate more than can be kept loaded
            if (m_settings.maxLoadedChunks != 0 &&
                m_world.chunkCount() + m_generating.size() >= m_settings.maxLoadedChunks) {
                break;
            }
            const ChunkCoord c = m_missing.back().coord;
            if (m_jobs) {
                m_requested.push_back(newTask(c, -1));
                m_generating.insert(c);
            } else {
                // Single-threaded: generate here, with the same per-update budget
                ChunkData data;
                if (const TerrainGenerator* generator = m_world.generator()) generator->generate(c, data);
                insertChunk(c, data);
                budget--;
            }
            m_missing.pop_back();
        }
    }

    std::unique_ptr<ChunkStreamer::Task> ChunkStreamer::newTask(const ChunkCoord& coord, int lod) {
        std::unique_ptr<Task> task;
        if (m_free.empty()) {
            task = std::make_unique<Task>();
        } else {
            task = std::move(m_free.back());
            m_free.pop_back();
        }
        task->coord = coord;
        task->lod = lod;
        task->urgency = urgencyOf(coord);
        return task;
    }

    void ChunkStreamer::recycle(std::unique_ptr<Task> task) {
        constexpr std::size_t kMaxFree = 64;
        if (m_free.size() >= kMaxFree) return;
        task->mesh = {};
        m_free.push_back(std::move(task));
    }

    void ChunkStreamer::submitTasks() {
        if (m_requested.empty()) return;
        unsigned newWorkers = 0;
        {
            std::lock_guard<std::mutex> lock(m_work->mutex);
            for (std::unique_ptr<Task>& task : m_requested) {
                m_work->waiting.push_back(std::move(task));
                std::push_heap(m_work->waiting.begin(), m_work->waiting.end(), Work::later);
            }
            const unsigned threads = std::max(m_jobs->threadCount(), 1u);
            if (m_work->workers < threads) {
                newWorkers = static_cast<unsigned>(
                    std::min<std::size_t>(threads - m_work->workers, m_work->waiting.size()));
            }
            m_work->workers += newWorkers;
        }
        m_requested.clear();
        for (; newWorkers > 0; newWorkers--) Work::submitWorker(m_work);
    }

    StreamingStats ChunkStreamer::stats() const {
        StreamingStats s;
        s.loaded = m_world.chunkCount();
        s.pendingGenerate = m_generating.size();
        s.pendingMesh = m_meshing.size();
        s.pooled = m_world.pooledCount();
        s.discarded = m_discarded;
        return s;
    }

} // namespace mge

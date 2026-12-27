#include <mge/core/Jobs.h>

#include <mge/core/Log.h>

#include <chrono>

#if defined(_MSC_VER)
#include <intrin.h>
#endif

namespace mge {

    namespace {
        void relaxCpu() {
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
            _mm_pause();
#elif defined(_MSC_VER) && defined(_M_ARM64)
            __yield();
#elif defined(__x86_64__) || defined(__i386__)
            __builtin_ia32_pause();
#elif defined(__aarch64__) || defined(__arm__)
            __asm__ __volatile__("yield");
#endif
        }

        using Clock = std::chrono::steady_clock;

        // Looks for a while, or once
        template <typename Ready> bool lookFor(const Ready& ready, bool once) {
            if (ready()) return true;
            if (once) return false;
            const auto end = Clock::now() + JobSystem::kWakeUpTime;
            do {
                for (int i = 0; i < 16; ++i) relaxCpu();
                if (ready()) return true;
            } while (Clock::now() < end);
            return false;
        }

        // For a few instructions. Asking the system to wake up a thread takes far longer than those of
        // whoever has it, so it only sleeps if that thread has stopped running.
        class ShortLock {
        public:
            void lock() {
                for (int i = 0; i < 64; ++i) {
                    if (m_mutex.try_lock()) return;
                    relaxCpu();
                }
                m_mutex.lock();
            }
            void unlock() { m_mutex.unlock(); }

        private:
            std::mutex m_mutex;
        };

        struct ThisThread {
            const JobSystem* jobs = nullptr; // If it is one of its workers
            std::size_t queue = 0;
            JobGroup* group = nullptr; // Of the job that it is running
        };
        thread_local ThisThread thisThread;

        void logException(const std::exception_ptr& error) {
            try {
                std::rethrow_exception(error);
            } catch (const std::exception& e) {
                MGE_LOG_ERROR("Jobs", "Exception in a job: ", e.what());
            } catch (...) {
                MGE_LOG_ERROR("Jobs", "Exception in a job");
            }
        }
    }

    // The jobs that a thread has added to groups and that nobody has started. It takes its newest one, which
    // belongs to what it is doing now; others take the oldest one, which is likely to be the largest part of
    // the work. It also owns the memory of all jobs of its thread.
    struct alignas(64) JobSystem::Queue {
        // Adds `count` jobs, already linked to each other, and returns how many there are now
        std::size_t push(Job* oldest, Job* newest, std::size_t count) {
            const std::lock_guard<ShortLock> lock(mutex);
            oldest->previous = last;
            newest->next = nullptr;
            (last ? last->next : first) = oldest;
            last = newest;
            return size.fetch_add(count) + count;
        }

        // Only one that `group` waits for, if there is a group. Null if there are none.
        Job* take(bool newest, const JobGroup* group) {
            if (size.load() == 0) return nullptr;
            const std::lock_guard<ShortLock> lock(mutex);
            Job* job = newest ? last : first;
            while (job && group && !job->group->isPartOf(*group)) job = newest ? job->previous : job->next;
            if (!job) return nullptr;
            (job->previous ? job->previous->next : first) = job->next;
            (job->next ? job->next->previous : last) = job->previous;
            size.fetch_sub(1);
            return job;
        }

        void addMemory() {
            constexpr std::size_t kCount = 32;
            memory.push_back(std::make_unique<Job[]>(kCount));
            for (std::size_t i = 0; i < kCount; ++i) {
                Job& job = memory.back()[i];
                job.home = this;
                job.next = std::exchange(unused, &job);
            }
        }

        ShortLock mutex; // For the list
        Job* first = nullptr;
        Job* last = nullptr;
        alignas(64) std::atomic<std::size_t> size{0}; // Read without the lock

        alignas(64) ShortLock memoryMutex; // For the memory of the jobs
        Job* unused = nullptr;
        std::vector<std::unique_ptr<Job[]>> memory;
        alignas(64) std::atomic<Job*> returned{nullptr}; // By the threads that ran them
    };

    // A thread that sleeps until the jobs that it waits for finish, or there is one that it can run
    struct JobSystem::Waiting {
        const JobGroup* const group; // Null: for all background jobs
        Waiting* next;
        std::condition_variable changed;
    };

    // A parallelFor, on the stack of its caller
    struct JobSystem::Loop {
        // False if there are none left
        bool runBlock() {
            const std::size_t block = nextBlock.fetch_add(1, std::memory_order_relaxed);
            if (block >= blocks) return false;
            const std::size_t first = block * grain;
            try {
                call(fn, first, first + std::min(grain, count - first));
            } catch (...) {
                nextBlock.store(blocks, std::memory_order_relaxed);
                throw;
            }
            return true;
        }

        const std::size_t count, grain, blocks;
        const LoopFunction call;
        const void* const fn;
        std::atomic<std::size_t> nextBlock{0};
    };

    JobSystem::JobSystem(unsigned threads)
        : m_looksBeforeSleeping(std::max(threads, 1u) < std::thread::hardware_concurrency()) {
        if (!kHasThreads || threads == kNoThreads)
            threads = 0;
        else if (threads == 0)
            threads = std::max(2u, std::thread::hardware_concurrency()) - 1;
        m_queues = std::make_unique<Queue[]>(threads + 2);
        for (unsigned i = 0; i <= threads; i++) m_queues[i].addMemory();
        m_threads.reserve(threads); // Workers look at its size: it can't change while they run
        for (unsigned i = 0; i < threads; i++) m_threads.emplace_back();
        for (unsigned i = 0; i < threads; i++) m_threads[i] = std::thread([this, i] { workerLoop(i + 1); });
    }

    JobSystem::~JobSystem() {
        {
            const std::lock_guard<std::mutex> lock(m_sleepMutex);
            m_stopping = true;
        }
        m_called.notify_all();
        for (std::thread& thread : m_threads) thread.join();
        for (std::size_t i = 0; i < m_threads.size() + 2; ++i) {
            while (Job* job = m_queues[i].take(false, nullptr)) job->destroy(job->storage); // broken_promise
        }
    }

    JobSystem::Job* JobSystem::takeMemory() {
        Queue& queue = m_queues[ownQueue()];
        const std::lock_guard<ShortLock> lock(queue.memoryMutex);
        if (!queue.unused) queue.unused = queue.returned.exchange(nullptr, std::memory_order_acquire);
        if (!queue.unused) queue.addMemory();
        return std::exchange(queue.unused, queue.unused->next);
    }

    void JobSystem::giveBack(Job* job) {
        std::atomic<Job*>& returned = job->home->returned;
        job->next = returned.load(std::memory_order_relaxed);
        while (!returned.compare_exchange_weak(job->next, job, std::memory_order_release,
                                               std::memory_order_relaxed)) {}
    }

    std::size_t JobSystem::ownQueue() const {
        return thisThread.jobs == this ? thisThread.queue : 0;
    }

    void JobSystem::add(Job* job, JobGroup* group, bool wakeUp) {
        job->group = group;
        job->wakesUp = wakeUp;
        (group ? group->m_unfinished : m_pending).fetch_add(1);
        const std::size_t queued = m_queues[group ? ownQueue() : m_threads.size() + 1].push(job, job, 1);
        if (wakeUp) callWorkers(queued);
        if (m_waiting > 0) wakeWaiting(group, false);
        if (!group && m_threads.empty()) executeQueued();
    }

    // Without workers. Whoever is running them already goes on with the new ones, so a job that adds another
    // one, which adds another one... doesn't fill the stack.
    void JobSystem::executeQueued() {
        Queue& background = m_queues[m_threads.size() + 1];
        while (background.size > 0 && !m_executingQueued.exchange(true)) {
            while (Job* job = background.take(false, nullptr)) execute(job);
            m_executingQueued = false;
        }
    }

    // Any job if there is no group. Otherwise, one that it waits for
    JobSystem::Job* JobSystem::findJob(const JobGroup* group) {
        const std::size_t threads = m_threads.size() + 1;
        const std::size_t own = ownQueue();
        if (Job* job = m_queues[own].take(true, group)) return job;
        for (std::size_t i = 1; i < threads; ++i) {
            if (Job* job = m_queues[(own + i) % threads].take(false, group)) return job;
        }
        return group ? nullptr : m_queues[threads].take(false, nullptr);
    }

    bool JobSystem::hasJobs() const {
        for (std::size_t i = 0; i < m_threads.size() + 2; ++i) {
            if (m_queues[i].size > 0) return true;
        }
        return false;
    }

    void JobSystem::execute(Job* job) {
        JobGroup* const group = job->group;
        JobGroup* const outer = std::exchange(thisThread.group, group);
        std::exception_ptr error;
        try {
            job->call(job->storage);
        } catch (...) {
            error = std::current_exception();
        }
        job->destroy(job->storage);
        giveBack(job);
        thisThread.group = outer;
        if (error) {
            if (group) {
                group->fail(error);
            } else {
                logException(error);
            }
        }
        // After the last one, the thread that waits goes on: from here on, there may be no group
        const bool last = (group ? group->m_unfinished : m_pending).fetch_sub(1) == 1;
        if (last && m_waiting > 0) wakeWaiting(group, true);
    }

    void JobSystem::workerLoop(std::size_t queue) {
        thisThread = {this, queue, nullptr};
        while (!m_stopping) {
            Job* job = findJob(nullptr);
            if (!job) job = waitForJob();
            if (job) execute(job);
        }
    }

    // Null if it is time to stop
    JobSystem::Job* JobSystem::waitForJob() {
        m_searching.fetch_add(1);
        Job* job = nullptr;
        const auto ready = [&] { return m_stopping || (job = findJob(nullptr)); };
        while (!lookFor(ready, !m_looksBeforeSleeping)) {
            std::unique_lock<std::mutex> lock(m_sleepMutex);
            m_sleeping.fetch_add(1);
            m_searching.fetch_sub(1);
            // Whoever adds a job from here on sees that it is asleep, and calls it
            if (hasJobs()) {
                m_sleeping.fetch_sub(1);
                m_searching.fetch_add(1);
                continue;
            }
            m_called.wait(lock, [this] { return m_calls > 0 || m_stopping; });
            if (m_stopping) return nullptr;
            m_calls--; // Which has counted it as searching
        }
        // Another one may have been added without a call because this worker was already looking
        if (m_searching.fetch_sub(1) == 1 && job && job->wakesUp && hasJobs()) callWorkers(1);
        return job;
    }

    // There are jobs for this many: wakes some up unless there are enough looking for one
    void JobSystem::callWorkers(std::size_t count) {
        if (m_searching >= count || m_sleeping == 0) return;
        {
            const std::lock_guard<std::mutex> lock(m_sleepMutex);
            const std::size_t searching = m_searching;
            count = std::min(count > searching ? count - searching : 0, m_sleeping.load());
            m_sleeping.fetch_sub(count);
            m_searching.fetch_add(count);
            m_calls += count;
        }
        for (; count > 0; --count) m_called.notify_one();
    }

    void JobSystem::helpUntilDone(const std::atomic<std::size_t>& unfinished, const JobGroup* group) {
        while (unfinished > 0) {
            Job* job = nullptr;
            const auto ready = [&] { return unfinished == 0 || (job = findJob(group)); };
            if (!lookFor(ready, !m_looksBeforeSleeping)) {
                std::unique_lock<std::mutex> lock(m_sleepMutex);
                Waiting waiting{group, m_firstWaiting, {}};
                m_firstWaiting = &waiting;
                m_waiting.fetch_add(1);
                // Whoever changes something from here on sees that this thread is waiting, and tells it
                waiting.changed.wait(lock, ready);
                m_waiting.fetch_sub(1);
                Waiting** link = &m_firstWaiting;
                while (*link != &waiting) link = &(*link)->next;
                *link = waiting.next;
            }
            if (job) execute(job);
        }
    }

    // `group` (null for the background jobs) has finished, and then there may be nothing left of it, or has
    // another job
    void JobSystem::wakeWaiting(const JobGroup* group, bool hasFinished) {
        const std::lock_guard<std::mutex> lock(m_sleepMutex);
        for (Waiting* waiting = m_firstWaiting; waiting; waiting = waiting->next) {
            const bool changed = waiting->group == group || (!hasFinished && group && waiting->group &&
                                                             group->isPartOf(*waiting->group));
            if (changed) waiting->changed.notify_one();
        }
    }

    void JobSystem::waitIdle() {
        helpUntilDone(m_pending, nullptr);
    }

    void JobSystem::runLoop(std::size_t count, std::size_t grain, LoopFunction call, const void* fn,
                            std::atomic<Nanoseconds>& itemTime) {
        Loop loop{count, grain, (count - 1) / grain + 1, call, fn};
        JobGroup group(*this);
        const std::size_t helpers = std::min<std::size_t>(loop.blocks - 1, m_threads.size());
        Job *first = nullptr, *last = nullptr;
        for (std::size_t i = 0; i < helpers; ++i) {
            Job* const job = makeJob([&loop] {
                while (loop.runBlock()) {}
            });
            job->group = &group;
            job->wakesUp = false;
            job->previous = last;
            (last ? last->next : first) = job;
            last = job;
        }
        group.m_unfinished = helpers;
        Queue& queue = m_queues[ownQueue()];
        if (helpers > 0) queue.push(first, last, helpers);
        if (m_waiting > 0) wakeWaiting(&group, false);

        // Workers that are looking for a job find it at once. The others are called if what is left, which is
        // the time for one thread, is enough for it to pay off, going by the last time and by how it goes.
        const auto callFor = [&](Nanoseconds left) {
            const float workers = left / kWakeUpTime;
            callWorkers(static_cast<std::size_t>(std::min(workers, static_cast<float>(queue.size))));
        };
        callFor(itemTime.load(std::memory_order_relaxed) * static_cast<float>(count));
        std::size_t done = 0; // Items, by this thread
        const auto start = Clock::now();
        const auto timePerItem = [&] { return Nanoseconds(Clock::now() - start) / static_cast<float>(done); };
        try {
            while (loop.runBlock()) {
                done += grain;
                if (m_sleeping == 0) continue;
                const std::size_t next = loop.nextBlock.load(std::memory_order_relaxed) * grain;
                if (next < count) callFor(timePerItem() * static_cast<float>(count - next));
            }
            if (done > 0) itemTime.store(timePerItem(), std::memory_order_relaxed);
        } catch (...) {
            group.fail(std::current_exception());
        }
        group.wait();
    }

    // --- JobGroup ---

    JobGroup::JobGroup(JobSystem& jobs) : m_jobs(jobs), m_parent(thisThread.group) {}

    JobGroup::~JobGroup() {
        finish();
        if (m_error) logException(m_error);
    }

    void JobGroup::wait() {
        finish();
        if (m_failed.exchange(false)) std::rethrow_exception(std::exchange(m_error, nullptr));
    }

    void JobGroup::finish() {
        m_jobs.helpUntilDone(m_unfinished, this);
    }

    void JobGroup::callWorkers() {
        m_jobs.callWorkers(m_jobs.m_queues[m_jobs.ownQueue()].size);
    }

    bool JobGroup::isPartOf(const JobGroup& group) const {
        const JobGroup* outer = this;
        while (outer && outer != &group) outer = outer->m_parent;
        return outer != nullptr;
    }

    void JobGroup::fail(const std::exception_ptr& error) {
        if (!m_failed.exchange(true)) m_error = error;
    }
}

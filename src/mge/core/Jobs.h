#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <exception>
#include <future>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace mge {

    class JobGroup;

    // Worker threads (#56, #495), for two kinds of work:
    //   - Background jobs, with submit() and run(): generate a chunk, load a file... They start in order of
    //     arrival, and may take long.
    //   - Work that somebody is waiting for, with parallelFor(), JobGroup and TaskGraph: idle workers take it
    //     before any background job, and whoever waits does part of it instead of sleeping.
    // Any thread can use it, jobs included. Jobs must not touch main-thread state without synchronization.
    class JobSystem {
    public:
        // False in a WebAssembly build without threads: then every pool is one without workers (#386)
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
        static constexpr bool kHasThreads = false;
#else
        static constexpr bool kHasThreads = true;
#endif
        // For the constructor: no workers. A background job runs at once, where it is added (after the one
        // that adds it, if that is a job too), and the rest, on the thread that waits for it. Slower, but the
        // same results: also a way to find out whether a bug comes from the threads.
        static constexpr unsigned kNoThreads = ~0u;

        // threads = 0 → hardware_concurrency − 1 (at least 1): keeps the main thread free for the game
        explicit JobSystem(unsigned threads = 0);
        // Finishes running jobs, discards queued ones that haven't started, and joins all threads
        ~JobSystem();

        JobSystem(const JobSystem&) = delete;
        JobSystem& operator=(const JobSystem&) = delete;

        // About what it costs to wake up a sleeping thread: a few µs, or some 50 in a virtual machine, part
        // of it for whoever wakes it up. So workers look for work this long before they sleep, and a loop or
        // a task graph with less than this to do doesn't wake them up.
        static constexpr std::chrono::microseconds kWakeUpTime{50};

        // Enqueues fn and returns its result as a future (exceptions also travel through the future).
        // A future for a job discarded on pool destruction throws std::future_error (broken_promise).
        template <typename F> auto submit(F&& fn) -> std::future<std::invoke_result_t<std::decay_t<F>>> {
            std::packaged_task<std::invoke_result_t<std::decay_t<F>>()> task(std::forward<F>(fn));
            auto future = task.get_future();
            run(std::move(task));
            return future;
        }

        // The same without a future: it allocates nothing if fn takes up to 64 bytes. An exception is logged.
        template <typename F> void run(F&& fn) { add(makeJob(std::forward<F>(fn)), nullptr); }

        // Calls fn(first, last) for blocks of `grain` items (fewer in the last one) from 0 to count, on this
        // thread and on idle workers, and returns when all are done. The blocks are always the same, however
        // many threads there are, but not their order. Several run at once, so each one should only write
        // what belongs to its items, and not wait for others. If fn throws, the exception comes out of here
        // and the blocks that haven't started are skipped. It allocates nothing, and with very little to do
        // it takes about as long as a plain loop: a good block takes from some 5 µs to a tenth of the loop.
        //   jobs.parallelFor(bodies.size(), 256, [&](std::size_t first, std::size_t last) {
        //       for (std::size_t i = first; i < last; ++i) bodies[i].integrate(dt);
        //   });
        template <typename F> void parallelFor(std::size_t count, std::size_t grain, F&& fn) {
            grain = std::max<std::size_t>(grain, 1);
            if (count <= grain) {
                if (count > 0) fn(std::size_t{0}, count);
                return;
            }
            using Fn = std::remove_reference_t<F>;
            const LoopFunction call = [](const void* at, std::size_t first, std::size_t last) {
                (*static_cast<Fn*>(const_cast<void*>(at)))(first, last);
            };
            // The last time. Each lambda has its own, so it is that of this loop
            static std::atomic<Nanoseconds> itemTime{Nanoseconds(std::numeric_limits<float>::infinity())};
            runLoop(count, grain, call, std::addressof(fn), itemTime);
        }

        // Returns when no background jobs remain queued or running, and runs some of them meanwhile. Not for
        // jobs: they would wait for themselves.
        void waitIdle();

        unsigned threadCount() const { return static_cast<unsigned>(m_threads.size()); }
        // Background jobs, queued + running
        std::size_t pendingCount() const { return m_pending.load(); }

    private:
        friend class JobGroup;
        using LoopFunction = void (*)(const void* fn, std::size_t first, std::size_t last);
        using Nanoseconds = std::chrono::duration<float, std::nano>;
        struct Loop;
        struct Queue;
        struct Waiting;

        // Holds a callable. In place if it is small, so that a job costs no allocation.
        struct alignas(64) Job {
            template <typename F> void store(F&& fn) {
                using Fn = std::decay_t<F>;
                if constexpr (sizeof(Fn) <= sizeof(storage) && alignof(Fn) <= alignof(std::max_align_t)) {
                    ::new (static_cast<void*>(storage)) Fn(std::forward<F>(fn));
                    call = [](void* at) { (*std::launder(static_cast<Fn*>(at)))(); };
                    destroy = [](void* at) { std::launder(static_cast<Fn*>(at))->~Fn(); };
                } else {
                    store([large = std::make_unique<Fn>(std::forward<F>(fn))] { (*large)(); });
                }
            }

            unsigned char storage[64];
            void (*call)(void* storage) = nullptr;
            void (*destroy)(void* storage) = nullptr;
            JobGroup* group = nullptr; // Null for a background job
            bool wakesUp = true;       // Whether it is worth waking up a worker for it
            Queue* home = nullptr;     // Its memory is reused there
            Job* previous = nullptr;
            Job* next = nullptr;
        };

        template <typename F> Job* makeJob(F&& fn) {
            Job* job = takeMemory();
            try {
                job->store(std::forward<F>(fn));
            } catch (...) {
                giveBack(job);
                throw;
            }
            return job;
        }
        Job* takeMemory();
        static void giveBack(Job* job);

        std::size_t ownQueue() const;
        void add(Job* job, JobGroup* group, bool wakeUp = true);
        Job* findJob(const JobGroup* group);
        bool hasJobs() const;
        void execute(Job* job);
        void executeQueued();
        void runLoop(std::size_t count, std::size_t grain, LoopFunction call, const void* fn,
                     std::atomic<Nanoseconds>& itemTime);
        // Runs what findJob(group) finds until `unfinished`, which counts its jobs, is 0
        void helpUntilDone(const std::atomic<std::size_t>& unfinished, const JobGroup* group);
        void wakeWaiting(const JobGroup* group, bool hasFinished);

        void workerLoop(std::size_t queue);
        Job* waitForJob();
        void callWorkers(std::size_t count);

        const bool m_looksBeforeSleeping; // Not with more threads than cores: it would hold up the others
        std::vector<std::thread> m_threads;
        // One for the threads that aren't workers, one for each worker, and that of the background jobs
        std::unique_ptr<Queue[]> m_queues;
        std::atomic<std::size_t> m_pending{0}; // Background jobs that haven't finished

        std::atomic<bool> m_executingQueued{false}; // Without workers

        std::atomic<bool> m_stopping{false};
        std::atomic<std::size_t> m_searching{0}; // Workers that are awake and looking for a job
        std::atomic<std::size_t> m_sleeping{0};  // Workers
        std::atomic<std::size_t> m_waiting{0};   // Threads that sleep until jobs of others finish
        std::mutex m_sleepMutex;                 // For what follows
        std::condition_variable m_called;
        std::size_t m_calls = 0; // To sleeping workers, which haven't answered yet
        Waiting* m_firstWaiting = nullptr;
    };

    // Jobs to wait for together. Idle workers start them at once, and wait() runs those that nobody has
    // started: only these and what they wait for, so unrelated jobs don't hold it up. For one thread, but its
    // jobs can also add others.
    //   JobGroup group(app.jobs());
    //   group.run([&] { updateCrowd(); });
    //   group.run([&] { updateParticles(); });
    //   updatePlayer(); // Meanwhile
    //   group.wait();
    class JobGroup {
    public:
        explicit JobGroup(JobSystem& jobs);
        ~JobGroup(); // Waits
        JobGroup(const JobGroup&) = delete;
        JobGroup& operator=(const JobGroup&) = delete;

        // Allocates nothing if fn takes up to 64 bytes
        template <typename F> void run(F&& fn) { offer(std::forward<F>(fn), true); }
        // Rethrows the first exception of its jobs, when all have finished
        void wait();

    private:
        friend class JobSystem;
        friend class TaskGraph;

        // Without wakeUp, only workers that are already looking for work see it
        template <typename F> void offer(F&& fn, bool wakeUp) {
            m_jobs.add(m_jobs.makeJob(std::forward<F>(fn)), this, wakeUp);
        }
        void callWorkers(); // For the jobs that this thread has offered without it
        bool isPartOf(const JobGroup& group) const;
        void fail(const std::exception_ptr& error);
        void finish();

        JobSystem& m_jobs;
        JobGroup* const m_parent; // Whose job created this one, and so can't finish before it
        std::atomic<std::size_t> m_unfinished{0};
        std::atomic<bool> m_failed{false};
        std::exception_ptr m_error;
    };

    // The same blocks on this thread if there is no JobSystem
    template <typename F> void parallelFor(JobSystem* jobs, std::size_t count, std::size_t grain, F&& fn) {
        if (jobs) {
            jobs->parallelFor(count, grain, fn);
            return;
        }
        grain = std::max<std::size_t>(grain, 1);
        for (std::size_t first = 0; first < count; first += std::min(grain, count - first)) {
            fn(first, first + std::min(grain, count - first));
        }
    }
}

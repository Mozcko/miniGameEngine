#include "../Threads.h"
#include "ThreadChecks.h"

#include <doctest/doctest.h>
#include <mge/core/Allocations.h>
#include <mge/core/Application.h>
#include <mge/core/Jobs.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <numeric>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

using namespace mge;
using mge::test::keepBusy;
using mge::test::waitUntil;

namespace {
    // Keeps the only worker of a JobSystem in a job until it is released
    class BusyWorker {
    public:
        explicit BusyWorker(JobSystem& jobs) {
            jobs.run([this] {
                m_running = true;
                waitUntil([this] { return m_released.load(); });
                m_done = true;
            });
            waitUntil([this] { return m_running.load(); });
        }
        ~BusyWorker() {
            release();
            waitUntil([this] { return m_done.load(); });
        }
        void release() { m_released = true; }

    private:
        std::atomic<bool> m_running{false}, m_released{false}, m_done{false};
    };

    using Block = std::pair<std::size_t, std::size_t>;

    std::vector<Block> blocksOf(JobSystem* jobs, std::size_t count, std::size_t grain) {
        std::vector<Block> blocks;
        std::mutex mutex;
        parallelFor(jobs, count, grain, [&](std::size_t first, std::size_t last) {
            const std::lock_guard<std::mutex> lock(mutex);
            blocks.emplace_back(first, last);
        });
        std::sort(blocks.begin(), blocks.end());
        return blocks;
    }
}

TEST_CASE("JobSystem: each job runs once and futures return the result" * mge::test::needsThreads()) {
    JobSystem jobs(4);
    CHECK(jobs.threadCount() == 4);
    std::vector<std::atomic<int>> runs(1000);
    std::vector<std::future<int>> results;
    for (int i = 0; i < 1000; i++)
        results.push_back(jobs.submit([i, &runs] {
            runs[static_cast<std::size_t>(i)]++;
            return i * 2;
        }));
    long sum = 0;
    for (auto& result : results) sum += result.get();
    CHECK(sum == 2L * (999L * 1000L / 2L));
    for (const auto& count : runs) CHECK(count.load() == 1);
}

TEST_CASE("JobSystem: waitIdle waits for all jobs to finish") {
    JobSystem jobs(3);
    std::atomic<int> done{0};
    for (int i = 0; i < 50; i++)
        jobs.submit([&done] {
            std::this_thread::sleep_for(std::chrono::microseconds(200));
            done++;
        });
    jobs.waitIdle();
    CHECK(done.load() == 50);
    CHECK(jobs.pendingCount() == 0);
}

TEST_CASE("JobSystem: exceptions propagate through the future") {
    JobSystem jobs(1);
    auto failing = jobs.submit([]() -> int { throw std::runtime_error("failure"); });
    // The worker lets go of the exception before it is read here. Its count of owners is in libstdc++, where
    // ThreadSanitizer can't see it: without this, it sometimes reports a race that there isn't
    jobs.waitIdle();
    CHECK_THROWS_AS((void)failing.get(), std::runtime_error);
    CHECK(jobs.submit([] { return 7; }).get() == 7); // Thread stays alive
}

TEST_CASE("JobSystem: without workers, everything runs where it is added or waited for (#386)") {
    JobSystem jobs(JobSystem::kNoThreads);
    CHECK(jobs.threadCount() == 0);
    CHECK(jobs.submit([] { return std::this_thread::get_id(); }).get() == std::this_thread::get_id());
    auto failing = jobs.submit([]() -> int { throw std::runtime_error("failure"); });
    CHECK_THROWS_AS((void)failing.get(), std::runtime_error);

    // A job that adds others runs to its end first, and a long chain of them doesn't fill the stack
    std::vector<int> order;
    jobs.run([&] {
        jobs.run([&] { order.push_back(2); });
        jobs.run([&] { order.push_back(3); });
        order.push_back(1);
    });
    CHECK(order == std::vector<int>{1, 2, 3});
    int left = 200000;
    std::function<void()> next = [&] {
        if (--left > 0) jobs.run([&] { next(); });
    };
    next();
    CHECK(left == 0);
    CHECK(jobs.pendingCount() == 0);
    jobs.waitIdle();

    std::vector<int> items(100, 0);
    jobs.parallelFor(items.size(), 7, [&](std::size_t first, std::size_t last) {
        jobs.parallelFor(last - first, 2, [&](std::size_t begin, std::size_t end) {
            for (std::size_t i = begin; i < end; ++i) items[first + i]++;
        });
    });
    CHECK(std::count(items.begin(), items.end(), 1) == 100);

    // The jobs of a group wait for wait(), also with background jobs in the middle
    int ran = 0;
    JobGroup group(jobs);
    group.run([&] {
        ran++;
        group.run([&] { ran++; });
        jobs.run([&] { ran++; });
    });
    jobs.run([&] { ran++; });
    CHECK(ran == 1);
    group.wait();
    CHECK(ran == 4);
}

TEST_CASE("JobSystem: destroying with pending jobs is clean (unstarted jobs are dropped)" *
          mge::test::needsThreads()) {
    std::future<int> notStarted;
    std::atomic<bool> release{false};
    {
        JobSystem jobs(1);
        jobs.submit([&release] {
            while (!release) std::this_thread::yield();
        });
        notStarted = jobs.submit([] { return 1; }); // Behind the job blocking the single thread
        release = true;
    } // ~JobSystem: finishes the first, drops or finishes the second
    // If dropped: broken_promise; if it managed to run: 1. Never hangs or leaks memory
    // (get() outside CHECK: doctest would catch the exception itself)
    bool ranOrDropped = false;
    try {
        ranOrDropped = notStarted.get() == 1;
    } catch (const std::future_error& error) {
        ranOrDropped = error.code() == std::future_errc::broken_promise;
    }
    CHECK(ranOrDropped);
}

TEST_CASE("Application: jobs() is created lazily and waits for jobs before onShutdown") {
    struct App : Application {
        explicit App(ApplicationConfig config) : Application(std::move(config)) {}
        std::atomic<bool> finished{false};
        bool finishedAtShutdown = false;
        bool onInit() override {
            jobs().submit([this] {
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                finished = true;
            });
            return true;
        }
        void onShutdown() override { finishedAtShutdown = finished; }
    };
    ApplicationConfig config;
    config.maxFrames = 1;
    App app(config);
    CHECK(app.run() == 0);
    CHECK(app.finishedAtShutdown);
    CHECK((app.jobs().threadCount() > 0) == JobSystem::kHasThreads);
}

TEST_CASE("JobSystem: background jobs start in order of arrival (#495)") {
    JobSystem jobs(1);
    std::vector<int> order;
    for (int i = 0; i < 100; ++i) jobs.run([&order, i] { order.push_back(i); });
    REQUIRE(waitUntil([&] { return jobs.pendingCount() == 0; })); // waitIdle() would run some of them
    REQUIRE(order.size() == 100);
    CHECK(std::is_sorted(order.begin(), order.end()));
}

TEST_CASE("JobSystem: waitIdle runs jobs too (#495)" * mge::test::needsThreads()) {
    JobSystem jobs(1);
    BusyWorker worker(jobs);
    const std::thread::id here = std::this_thread::get_id();
    std::atomic<int> runHere{0};
    for (int i = 0; i < 5; ++i) jobs.run([&] { runHere += std::this_thread::get_id() == here; });
    jobs.run([&] { worker.release(); }); // The worker waits for this, so another thread has to run it
    jobs.waitIdle();
    CHECK(runHere >= 5);
    CHECK(jobs.pendingCount() == 0);
}

TEST_CASE("JobSystem: an exception of a job without a future doesn't stop its worker (#495)") {
    JobSystem jobs(1);
    std::atomic<bool> next{false};
    jobs.run([] { throw std::runtime_error("failure"); });
    jobs.run([&next] { next = true; });
    CHECK(waitUntil([&] { return next.load(); }));
}

TEST_CASE("JobSystem: large and move-only callables, each destroyed once (#495)" *
          mge::test::needsThreads()) {
    const auto alive = std::make_shared<int>(0);
    std::atomic<long> sum{0};
    {
        JobSystem jobs(2);
        std::array<long, 32> large{};
        std::iota(large.begin(), large.end(), 1L);
        for (int i = 0; i < 100; ++i) {
            jobs.run([large, alive, &sum] { sum += std::accumulate(large.begin(), large.end(), 0L); });
            jobs.run([one = std::make_unique<long>(1), alive, &sum] { sum += *one; });
        }
        jobs.waitIdle();
        CHECK(sum == 100 * (32 * 33 / 2 + 1));
        CHECK(alive.use_count() == 1);

        // Those that haven't started are also destroyed with the JobSystem
        BusyWorker first(jobs), second(jobs);
        for (int i = 0; i < 100; ++i) jobs.run([alive] {});
        CHECK(alive.use_count() == 101);
    }
    CHECK(alive.use_count() == 1);
}

TEST_CASE("JobSystem: workers never miss a job, awake or asleep (#495)") {
    JobSystem jobs(2);
    std::atomic<int> done{0};
    int expected = 0;
    // They sleep after looking for work for some time: the jobs arrive just before, just after and meanwhile
    for (int i = 0; i < 2000; ++i) {
        keepBusy(JobSystem::kWakeUpTime * (i % 40) / 20);
        const int count = 1 + i % 3;
        for (int k = 0; k < count; ++k) jobs.run([&done] { done++; });
        expected += count;
        REQUIRE(waitUntil([&] { return done == expected; })); // This thread doesn't help
    }
}

TEST_CASE("JobSystem: a job doesn't wait in the queue while a worker has nothing to do (#495)" *
          mge::test::needsThreads()) {
    JobSystem jobs(2);
    for (int i = 0; i < 2000; ++i) {
        CAPTURE(i);
        if (i % 4 >= 2) { // Only one of them is awake, looking for work
            std::this_thread::sleep_for(JobSystem::kWakeUpTime * 2);
            std::atomic<bool> awake{false};
            jobs.run([&] { awake = true; });
            REQUIRE(waitUntil([&] { return awake.load(); }));
        }
        keepBusy(JobSystem::kWakeUpTime * (i % 40) / 20);
        std::atomic<int> started{0}, together{0};
        const auto job = [&] {
            started++;
            together += waitUntil([&] { return started == 2; });
        };
        JobGroup group(jobs);
        for (int k = 0; k < 2; ++k) {
            if (i % 2 == 0) {
                jobs.run(job);
            } else {
                group.run(job);
            }
        }
        REQUIRE(waitUntil([&] { return together == 2; })); // This thread doesn't help
        REQUIRE(waitUntil([&] { return jobs.pendingCount() == 0; }));
    }
}

TEST_CASE("JobSystem: workers without work sleep (#495)") {
    JobSystem jobs(3);
    for (int round = 0; round < 10; ++round) {
        for (int i = 0; i < 20; ++i) jobs.run([] {});
        jobs.waitIdle();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    const test::ThreadUse before = test::threadUse();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(test::threadUse().running - before.running < std::chrono::milliseconds(10));
}

TEST_CASE("parallelFor: every item once, in the same blocks whatever the threads (#495)") {
    JobSystem one(1), several(7);
    for (const std::size_t count : {0u, 1u, 2u, 63u, 64u, 65u, 1000u}) {
        for (const std::size_t grain : {0u, 1u, 3u, 64u, 5000u}) {
            CAPTURE(count);
            CAPTURE(grain);
            std::vector<Block> expected;
            const std::size_t step = std::max<std::size_t>(grain, 1);
            for (std::size_t first = 0; first < count; first += step) {
                expected.emplace_back(first, std::min(first + step, count));
            }
            CHECK(blocksOf(nullptr, count, grain) == expected);
            CHECK(blocksOf(&one, count, grain) == expected);
            CHECK(blocksOf(&several, count, grain) == expected);
        }
    }
}

TEST_CASE("parallelFor: this thread and all workers, awake or asleep, do it together (#495)" *
          mge::test::needsThreads()) {
    JobSystem jobs(2);
    for (const int sleep : {0, 5}) { // ms: long enough for the workers to sleep
        CAPTURE(sleep);
        std::atomic<int> running{0}, most{0};
        const auto count = [&](std::size_t, std::size_t) {
            const int now = ++running;
            if (now > most) most = now;
            keepBusy(std::chrono::microseconds(100));
            running--;
        };
        CHECK(waitUntil([&] { // The system may be running other programs
            std::this_thread::sleep_for(std::chrono::milliseconds(sleep));
            jobs.parallelFor(40, 1, count);
            return most == 3;
        }));
    }
}

TEST_CASE("parallelFor: only wakes up workers if there is enough to do (#495)") {
    JobSystem jobs(2);
    std::size_t blocks = 0;
    std::chrono::microseconds blockTime{0};
    const auto loop = [&] {
        jobs.parallelFor(blocks, 1, [&](std::size_t, std::size_t) { keepBusy(blockTime); });
    };
    const auto little = [&] {
        blocks = 3;
        blockTime = std::chrono::microseconds(1);
        loop();
    };
    const auto enough = [&] {
        blocks = 10;
        blockTime = std::chrono::microseconds(500);
        loop();
    };
    // It goes by the last time, and by how it goes if it takes longer now
    little();
    long wokenByLittle = 0, wokenByEnough = 0;
    for (int i = 0; i < 20; ++i) {
        wokenByLittle += test::workersWokenBy(little);
        wokenByEnough += test::workersWokenBy(enough);
        little();
    }
    CAPTURE(wokenByLittle);
    CAPTURE(wokenByEnough);
    if (test::threadUse().sleeps > 0) CHECK(wokenByEnough - wokenByLittle > 20); // About 40 and 0
}

TEST_CASE("parallelFor: loops inside loops, also in jobs (#495)") {
    JobSystem jobs(3);
    const auto run = [&jobs] {
        std::vector<std::atomic<int>> runs(8 * 16 * 25);
        jobs.parallelFor(8, 1, [&](std::size_t a, std::size_t) {
            jobs.parallelFor(16, 3, [&](std::size_t first, std::size_t last) {
                for (std::size_t b = first; b < last; ++b) {
                    jobs.parallelFor(25, 4, [&](std::size_t from, std::size_t to) {
                        for (std::size_t c = from; c < to; ++c) runs[(a * 16 + b) * 25 + c]++;
                    });
                }
            });
        });
        return std::all_of(runs.begin(), runs.end(), [](const auto& count) { return count == 1; });
    };
    std::vector<std::future<bool>> inJobs;
    for (int i = 0; i < 20; ++i) inJobs.push_back(jobs.submit(run));
    for (int i = 0; i < 20; ++i) CHECK(run());
    for (auto& result : inJobs) CHECK(result.get());
}

TEST_CASE("parallelFor: a thread that waits for an inner loop doesn't start another outer block (#495)") {
    // So thread_local memory that a block is using stays as it was
    JobSystem jobs(3);
    static thread_local int outerBlocks = 0;
    std::atomic<int> deepest{0};
    jobs.parallelFor(200, 1, [&](std::size_t, std::size_t) {
        outerBlocks++;
        if (outerBlocks > deepest) deepest = outerBlocks;
        jobs.parallelFor(8, 1, [](std::size_t, std::size_t) { keepBusy(std::chrono::microseconds(2)); });
        outerBlocks--;
    });
    CHECK(deepest == 1);
}

TEST_CASE("parallelFor: an exception comes out of it, and skips what hasn't started (#495)" *
          mge::test::needsThreads()) {
    JobSystem jobs(3);
    std::atomic<int> runs{0};
    const auto fail = [&runs](JobSystem& where, std::size_t failing) {
        runs = 0;
        where.parallelFor(1000, 1, [&runs, failing](std::size_t first, std::size_t) {
            runs++;
            if (first == failing) throw std::runtime_error("failure");
        });
    };
    for (const std::size_t failing : {0u, 5u, 999u}) {
        CAPTURE(failing);
        CHECK_THROWS_WITH_AS(fail(jobs, failing), "failure", std::runtime_error);
        CHECK(blocksOf(&jobs, 10, 1).size() == 10); // Still in order
    }
    JobSystem one(1);
    BusyWorker worker(one); // So this thread does everything
    CHECK_THROWS_WITH_AS(fail(one, 5), "failure", std::runtime_error);
    CHECK(runs == 6);
}

TEST_CASE("JobGroup: wait returns when all its jobs have finished, also those that they add (#495)") {
    JobSystem jobs(3);
    for (int round = 0; round < 50; ++round) {
        JobGroup group(jobs);
        std::atomic<int> done{0};
        for (int i = 0; i < 10; ++i) {
            group.run([&] {
                for (int k = 0; k < 5; ++k) {
                    group.run([&] {
                        group.run([&] { done++; });
                        done++;
                    });
                }
                done++;
            });
        }
        group.wait();
        REQUIRE(done == 10 + 50 + 50);
        group.run([&] { done = -1; }); // It can go on
        group.wait();
        REQUIRE(done == -1);
    }
}

TEST_CASE("JobGroup: the destructor waits, and what its jobs captured is gone (#495)") {
    JobSystem jobs(2);
    const auto alive = std::make_shared<int>(0);
    std::atomic<int> done{0};
    {
        JobGroup group(jobs);
        for (int i = 0; i < 20; ++i) {
            group.run([alive, &done] {
                keepBusy(std::chrono::microseconds(20));
                done++;
            });
        }
    }
    CHECK(done == 20);
    CHECK(alive.use_count() == 1);
}

TEST_CASE("JobGroup: wait only runs what it waits for (#495)" * mge::test::needsThreads()) {
    std::atomic<bool> background{false},
        other{false}; // The worker may still set them when the pool is destroyed
    JobSystem jobs(1);
    BusyWorker worker(jobs);
    std::atomic<int> done{0};
    jobs.run([&] { background = true; });
    JobGroup unrelated(jobs);
    unrelated.run([&] { other = true; });
    JobGroup group(jobs);
    for (int i = 0; i < 10; ++i) group.run([&] { done++; });
    unrelated.run([&] { other = true; });
    group.wait(); // Without the worker
    CHECK(done == 10);
    CHECK_FALSE(other);
    CHECK_FALSE(background);
    unrelated.wait();
    CHECK(other);
    CHECK_FALSE(background);
}

TEST_CASE("JobGroup: wait doesn't start background jobs while others finish its own (#495)" *
          mge::test::needsThreads()) {
    JobSystem jobs(1);
    const std::thread::id here = std::this_thread::get_id();
    std::atomic<bool> started{false}, backgroundHere{false};
    JobGroup group(jobs);
    group.run([&] {
        started = true;
        keepBusy(std::chrono::milliseconds(2));
    });
    REQUIRE(waitUntil([&] { return started.load(); })); // By the worker
    jobs.run([&] { backgroundHere = std::this_thread::get_id() == here; });
    group.wait();
    REQUIRE(waitUntil([&] { return jobs.pendingCount() == 0; }));
    CHECK_FALSE(backgroundHere);
}

TEST_CASE("JobGroup: whoever waits for a job helps with the loops and groups inside it (#495)" *
          mge::test::needsThreads()) {
    JobSystem jobs(1);
    for (const int sleep : {0, 2}) { // ms: the thread that waits is still looking for work, or asleep
        CAPTURE(sleep);
        std::atomic<bool> started{false}, together{true};
        const auto needsTwoThreads = [&](std::atomic<int>& running) {
            running++;
            if (!waitUntil([&] { return running == 2; })) together = false;
        };
        JobGroup group(jobs);
        group.run([&] {
            started = true;
            std::atomic<int> inLoop{0}, inGroup{0};
            std::this_thread::sleep_for(std::chrono::milliseconds(sleep));
            jobs.parallelFor(2, 1, [&](std::size_t, std::size_t) { needsTwoThreads(inLoop); });
            std::this_thread::sleep_for(std::chrono::milliseconds(sleep));
            JobGroup inner(jobs);
            for (int i = 0; i < 2; ++i) inner.run([&] { needsTwoThreads(inGroup); });
            inner.wait();
        });
        REQUIRE(waitUntil([&] { return started.load(); })); // By the worker
        group.wait();
        CHECK(together);
    }
}

TEST_CASE("JobGroup: a thread that waits never misses the end of a job, awake or asleep (#495)" *
          mge::test::needsThreads()) {
    JobSystem jobs(1);
    for (int i = 0; i < 1000; ++i) {
        std::atomic<bool> started{false};
        JobGroup group(jobs);
        group.run([&started, i] {
            started = true;
            keepBusy(JobSystem::kWakeUpTime * (i % 40) / 20);
        });
        REQUIRE(waitUntil([&] { return started.load(); }));
        group.wait(); // Would hang
    }
}

TEST_CASE("JobGroup: several threads can wait at once, each for its own jobs (#495)" *
          mge::test::needsThreads()) {
    JobSystem jobs(3);
    std::atomic<int> done{0};
    const auto waitOften = [&](int seed) {
        for (int i = 0; i < 300; ++i) {
            std::atomic<bool> started{false};
            JobGroup group(jobs);
            group.run([&] {
                started = true;
                keepBusy(JobSystem::kWakeUpTime * ((i * 7 + seed) % 40) / 20);
                done++;
            });
            waitUntil([&] { return started.load(); });
            group.wait(); // Would hang
        }
    };
    std::vector<std::thread> threads;
    for (int seed = 0; seed < 3; ++seed) threads.emplace_back(waitOften, seed * 13);
    for (std::thread& thread : threads) thread.join();
    CHECK(done == 900);
}

TEST_CASE("JobGroup: the first exception comes out of wait, after the other jobs (#495)") {
    JobSystem jobs(2);
    JobGroup group(jobs);
    std::atomic<int> done{0};
    for (int i = 0; i < 20; ++i) {
        group.run([&done, i] {
            if (i == 7) throw std::runtime_error("failure");
            done++;
        });
    }
    CHECK_THROWS_WITH_AS(group.wait(), "failure", std::runtime_error);
    CHECK(done == 19);
    group.run([&done] { done++; });
    group.wait(); // Nothing left of the exception
    CHECK(done == 20);
}

TEST_CASE("JobSystem: idle workers take first what somebody waits for (#495)" * mge::test::needsThreads()) {
    JobSystem jobs(1);
    std::vector<int> order;
    std::atomic<int> done{0};
    const auto note = [&](int what) {
        order.push_back(what); // Only in the worker
        done++;
    };
    JobGroup group(jobs);
    {
        BusyWorker worker(jobs);
        jobs.run([&] { note(3); });
        group.run([&] { note(1); });
        group.run([&] { note(2); });
    }
    REQUIRE(waitUntil([&] { return done == 3; }));
    CHECK(order == std::vector<int>{1, 2, 3});
}

TEST_CASE("JobSystem: small jobs and loops allocate nothing (#495)") {
    if (!countsAllocations()) return;
    JobSystem jobs(3);
    std::array<std::size_t, 6> captured{}; // With the reference: 56 bytes
    std::atomic<std::size_t> sum{0};
    const auto round = [&] {
        JobGroup group(jobs);
        for (int i = 0; i < 64; ++i) {
            group.run([&sum, captured] { sum += captured.size(); });
            jobs.run([&sum, captured] { sum += captured.size(); });
        }
        jobs.parallelFor(100, 1, [&](std::size_t first, std::size_t last) { sum += last - first; });
        group.wait();
        jobs.waitIdle();
    };
    // Memory for the jobs is allocated the first time that so many are alive at once: from this thread, 128
    // and those of the loop
    {
        BusyWorker a(jobs), b(jobs), c(jobs);
        JobGroup group(jobs);
        for (int i = 0; i < 160; ++i) group.run([] {});
        group.wait();
    }
    const std::uint64_t before = totalAllocations().count;
    for (int i = 0; i < 200; ++i) round();
    CHECK(totalAllocations().count == before);
    CHECK(sum == 200 * (128 * 6 + 100));
}

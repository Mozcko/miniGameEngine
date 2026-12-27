#include "../Threads.h"
#include "ThreadChecks.h"

#include <doctest/doctest.h>
#include <mge/core/Allocations.h>
#include <mge/core/Random.h>
#include <mge/core/TaskGraph.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace mge;

TEST_CASE("TaskGraph: every task runs once, after those that it waits for (#495)") {
    constexpr std::size_t kTasks = 60;
    JobSystem one(1), several(4);
    Pcg32 rng(1495);
    for (int round = 0; round < 30; ++round) {
        TaskGraph graph;
        std::vector<std::vector<TaskGraph::Task>> after(kTasks);
        std::vector<std::atomic<int>> runs(kTasks);
        std::vector<std::size_t> started(kTasks), finished(kTasks);
        std::atomic<std::size_t> clock{0};
        for (std::size_t i = 0; i < kTasks; ++i) {
            for (std::size_t k = rng.range(0, 4); k > 0 && i > 0; --k) {
                after[i].push_back(static_cast<std::size_t>(rng.range(0, static_cast<int>(i))));
            }
            const TaskGraph::Task task = graph.add(
                [&, i] {
                    started[i] = clock++;
                    runs[i]++;
                    finished[i] = clock++;
                },
                after[i]);
            REQUIRE(task == i);
        }
        CHECK(graph.size() == kTasks);

        int times = 0;
        for (JobSystem* const jobs : {static_cast<JobSystem*>(nullptr), &one, &several, &several}) {
            graph.run(jobs);
            times++;
            bool ordered = true;
            for (std::size_t i = 0; i < kTasks; ++i) {
                REQUIRE(runs[i] == times);
                for (const std::size_t before : after[i]) ordered = ordered && finished[before] < started[i];
                if (!jobs && i > 0) ordered = ordered && finished[i - 1] < started[i];
            }
            REQUIRE(ordered);
        }
    }
}

TEST_CASE("TaskGraph: independent tasks run at the same time (#495)" * mge::test::needsThreads()) {
    JobSystem jobs(2);
    TaskGraph graph;
    std::atomic<int> running{0}, most{0};
    const TaskGraph::Task first = graph.add([] {});
    for (int i = 0; i < 6; ++i) {
        graph.add(
            [&] {
                const int now = ++running;
                if (now > most) most = now;
                test::keepBusy(std::chrono::microseconds(200));
                running--;
            },
            {first});
    }
    CHECK(test::waitUntil([&] { // The system may be running other programs
        graph.run(&jobs);
        return most == 3;
    }));
}

TEST_CASE("TaskGraph: only wakes up workers if there is enough to do (#495)") {
    JobSystem jobs(2);
    TaskGraph graph;
    std::chrono::microseconds time(0);
    const TaskGraph::Task first = graph.add([] {});
    for (int i = 0; i < 6; ++i) graph.add([&time] { test::keepBusy(time); }, {first});
    const auto little = [&] {
        time = std::chrono::microseconds(1);
        graph.run(&jobs);
    };
    const auto enough = [&] {
        time = std::chrono::microseconds(500);
        graph.run(&jobs);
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

TEST_CASE("TaskGraph: if a task throws, those that wait for it don't run (#495)") {
    JobSystem workers(2);
    for (JobSystem* const jobs : {static_cast<JobSystem*>(nullptr), &workers}) {
        CAPTURE(jobs != nullptr);
        TaskGraph graph;
        bool fails = true;
        std::atomic<int> alone{0}, waiting{0};
        const TaskGraph::Task failing = graph.add([&] {
            if (fails) throw std::runtime_error("failure");
        });
        const TaskGraph::Task next = graph.add([&] { waiting++; }, {failing});
        const TaskGraph::Task other = graph.add([&] { alone++; });
        graph.add([&] { waiting++; }, {next, other});
        CHECK_THROWS_WITH_AS(graph.run(jobs), "failure", std::runtime_error);
        CHECK(alone == 1);
        CHECK(waiting == 0);
        fails = false;
        graph.run(jobs);
        CHECK(alone == 2);
        CHECK(waiting == 2);
    }
}

TEST_CASE("TaskGraph: it can be empty, and start again (#495)") {
    JobSystem jobs(1);
    TaskGraph graph;
    graph.run(&jobs);
    graph.run(nullptr);
    std::vector<int> order;
    const TaskGraph::Task a = graph.add([&] { order.push_back(1); });
    graph.add([&] { order.push_back(2); }, {a, a}); // Twice is the same as once
    graph.run(&jobs);
    CHECK(order == std::vector<int>{1, 2});
    graph.clear();
    CHECK(graph.size() == 0);
    CHECK(graph.add([&] { order.push_back(3); }) == 0);
    graph.run(&jobs);
    CHECK(order == std::vector<int>{1, 2, 3});
}

TEST_CASE("TaskGraph: a run allocates nothing (#495)") {
    if (!countsAllocations()) return;
    JobSystem jobs(3);
    TaskGraph graph;
    std::atomic<int> runs{0};
    std::vector<TaskGraph::Task> layer;
    for (int depth = 0; depth < 5; ++depth) {
        std::vector<TaskGraph::Task> next;
        for (int i = 0; i < 8; ++i) next.push_back(graph.add([&] { runs++; }, layer));
        layer = next;
    }
    graph.run(&jobs);
    for (int i = 0; i < 50; ++i) graph.run(&jobs); // Any thread may be the one that offers the next layer
    const std::uint64_t before = totalAllocations().count;
    for (int i = 0; i < 500; ++i) graph.run(&jobs);
    CHECK(totalAllocations().count == before);
    CHECK(runs == 551 * 40);
}

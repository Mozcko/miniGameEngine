#pragma once

#include <mge/core/Jobs.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <vector>

namespace mge {

    // Jobs that wait for others (#495): each one runs once those before it have finished, on the thread that
    // runs the graph or on a worker. Build it once and run it as often as needed: running it allocates
    // nothing.
    //   TaskGraph frame;
    //   const TaskGraph::Task animate = frame.add([&] { updateAnimations(); });
    //   const TaskGraph::Task particles = frame.add([&] { updateParticles(); });
    //   frame.add([&] { buildDrawList(); }, {animate, particles});
    //   frame.run(&app.jobs());
    class TaskGraph {
    public:
        using Task = std::size_t; // 0 for the first one added, 1 for the second...

        // `after` = tasks of this graph, so there can't be cycles
        Task add(std::function<void()> fn, const std::vector<Task>& after = {});
        void clear();
        std::size_t size() const { return m_nodes.size(); }

        // Returns when all have finished. Without a JobSystem, they run on this thread in the order they were
        // added. If a task throws, those that wait for it don't run, and the first exception comes out of
        // here in the end.
        void run(JobSystem* jobs);

    private:
        struct Node {
            std::function<void()> fn;
            std::vector<Task> next; // Those that wait for it
            std::size_t before = 0; // How many it waits for
        };

        void runFrom(Task task, JobGroup& group);
        void offer(Task task, JobGroup& group);

        std::vector<Node> m_nodes;
        std::vector<std::atomic<std::size_t>> m_waitingFor; // How many are left before each one, in this run
        // It only wakes up workers if the tasks took long enough the last time, or are doing so in this run
        std::atomic<bool> m_wakesUp{true};
        std::atomic<std::chrono::nanoseconds::rep> m_time{0}; // Of the tasks that have finished in this run
    };
}

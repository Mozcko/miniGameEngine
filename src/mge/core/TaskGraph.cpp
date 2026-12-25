#include <mge/core/TaskGraph.h>

#include <mge/core/Log.h>

#include <exception>
#include <utility>

namespace mge {

    TaskGraph::Task TaskGraph::add(std::function<void()> fn, const std::vector<Task>& after) {
        const Task task = m_nodes.size();
        m_nodes.push_back({std::move(fn), {}, 0});
        for (const Task other : after) {
            if (!MGE_VERIFY(other < task, "A task can only wait for tasks that are already in the graph"))
                continue;
            m_nodes[other].next.push_back(task);
            m_nodes[task].before++;
        }
        m_wakesUp = true;
        return task;
    }

    void TaskGraph::clear() {
        m_nodes.clear();
    }

    void TaskGraph::run(JobSystem* jobs) {
        if (m_waitingFor.size() < m_nodes.size()) {
            m_waitingFor = std::vector<std::atomic<std::size_t>>(m_nodes.size());
        }
        for (Task task = 0; task < m_nodes.size(); ++task) {
            m_waitingFor[task].store(m_nodes[task].before, std::memory_order_relaxed);
        }

        if (jobs) {
            JobGroup group(*jobs);
            m_time = 0;
            // This thread starts with the first one, and offers the others
            for (Task task = 1; task < m_nodes.size(); ++task) {
                if (m_nodes[task].before == 0) offer(task, group);
            }
            try {
                if (!m_nodes.empty()) runFrom(0, group);
            } catch (...) {
                group.fail(std::current_exception());
            }
            group.wait();
            m_wakesUp = std::chrono::nanoseconds(m_time) > JobSystem::kWakeUpTime;
            return;
        }

        std::exception_ptr error;
        for (Task task = 0; task < m_nodes.size(); ++task) {
            if (m_waitingFor[task].load(std::memory_order_relaxed) > 0)
                continue; // One of those before it failed
            try {
                m_nodes[task].fn();
            } catch (...) {
                if (!error) error = std::current_exception();
                continue;
            }
            for (const Task next : m_nodes[task].next)
                m_waitingFor[next].fetch_sub(1, std::memory_order_relaxed);
        }
        if (error) std::rethrow_exception(error);
    }

    void TaskGraph::offer(Task task, JobGroup& group) {
        group.offer([this, task, &group] { runFrom(task, group); }, m_wakesUp);
    }

    // After each task, goes on with the first of those that can start then, and offers the others
    void TaskGraph::runFrom(Task task, JobGroup& group) {
        for (bool found = true; found;) {
            const Node& node = m_nodes[task];
            const auto start = std::chrono::steady_clock::now();
            node.fn();
            const std::chrono::nanoseconds time = std::chrono::steady_clock::now() - start;
            const std::chrono::nanoseconds before(m_time.fetch_add(time.count()));
            if (before + time > JobSystem::kWakeUpTime && !m_wakesUp.exchange(true)) {
                group.callWorkers(); // It is taking longer than the last time
            }
            found = false;
            for (const Task next : node.next) {
                if (m_waitingFor[next].fetch_sub(1, std::memory_order_acq_rel) > 1) continue;
                if (found) {
                    offer(next, group);
                } else {
                    task = next;
                    found = true;
                }
            }
        }
    }
}

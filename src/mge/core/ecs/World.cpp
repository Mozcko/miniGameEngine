#include <mge/core/ecs/World.h>

#include <mge/core/Allocations.h>
#include <mge/core/CpuTicks.h>
#include <mge/core/Profiler.h>
#include <mge/core/TaskGraph.h>

#include <utility>

namespace mge {

    namespace {
        // While a system that has declared what it uses runs on this thread
        class DeclaredScope {
        public:
            DeclaredScope(const Registry& registry, const SystemAccess& access)
                : m_outer(std::exchange(ecs_detail::runningSystem, {&registry, &access})) {}
            ~DeclaredScope() { ecs_detail::runningSystem = m_outer; }
            DeclaredScope(const DeclaredScope&) = delete;
            DeclaredScope& operator=(const DeclaredScope&) = delete;

        private:
            const ecs_detail::RunningSystem m_outer;
        };
    }

    // Consecutive systems of a phase: one, or several that have declared what they use
    struct World::Stretch {
        struct Measure {
            std::uint64_t ticks = 0;
            std::uint64_t allocations = 0;
        };

        std::size_t first = 0, last = 0;
        bool parallel = false; // Some can run at the same time
        TaskGraph graph;       // Only then
        std::vector<Measure> measures;
        // Of this run. Not captured by the tasks, because a World can be moved
        World* world = nullptr;
        System* systems = nullptr;
        float dt = 0.0f;
    };

    void World::setProfiler(Profiler* profiler) {
        m_profiler = profiler;
    }

    void World::add(SystemPhase phase, System system) {
        MGE_ASSERT(!m_parallel, "addSystem() called by a system with a SystemAccess");
        Phase& target = m_phases[static_cast<std::size_t>(phase)];
        target.systems.push_back(std::move(system));
        target.planned = false;
    }

    void World::addSystem(SystemPhase phase, std::string name, SystemFunction system) {
        add(phase, {std::move(name), std::move(system), std::nullopt, {}});
    }

    void World::addSystem(SystemPhase phase, std::string name, SystemAccess access, SystemFunction system) {
        add(phase, {std::move(name), std::move(system), std::move(access), {}});
    }

    std::size_t World::systemCount(SystemPhase phase) const {
        return m_phases[static_cast<std::size_t>(phase)].systems.size();
    }

    bool World::hasParallelSystems(SystemPhase phase) {
        for (const auto& stretch : planned(phase).stretches) {
            if (stretch->parallel) return true;
        }
        return false;
    }

    World::Phase& World::planned(SystemPhase phase) {
        Phase& target = m_phases[static_cast<std::size_t>(phase)];
        if (target.planned) return target;
        target.planned = true;
        target.stretches.clear();
        const std::vector<System>& systems = target.systems;
        for (std::size_t first = 0; first < systems.size();) {
            const auto stretch = std::make_shared<Stretch>();
            stretch->first = first;
            stretch->last = first + 1;
            target.stretches.push_back(stretch);
            first++;
            if (!systems[stretch->first].access) continue;
            while (first < systems.size() && systems[first].access) first++;
            stretch->last = first;

            for (std::size_t i = stretch->first; i < stretch->last; ++i) {
                std::vector<TaskGraph::Task> after;
                for (std::size_t k = stretch->first; k < i; ++k) {
                    if (systems[i].access->conflictsWith(*systems[k].access)) {
                        after.push_back(k - stretch->first);
                    }
                }
                stretch->parallel = stretch->parallel || after.size() < i - stretch->first;
                stretch->graph.add(
                    [run = stretch.get(), i] {
                        System& system = run->systems[i];
                        const DeclaredScope declared(run->world->m_registry, *system.access);
                        MGE_TRACY_ZONE_AT(system.name);
                        const std::uint64_t allocations = threadAllocations().count;
                        const std::uint64_t start = detail::cpuTicks();
                        system.function(*run->world, run->dt);
                        run->measures[i - run->first] = {detail::cpuTicks() - start,
                                                         threadAllocations().count - allocations};
                    },
                    after);
            }
            stretch->measures.resize(stretch->last - stretch->first);
        }
        return target;
    }

    JobSystem* World::jobs() const {
        if (m_deterministic) return nullptr;
        if (m_jobs) return m_jobs;
        return m_jobSource ? m_jobSource() : nullptr;
    }

    void World::run(SystemPhase phase, float dt, JobSystem* jobs) {
        Phase& target = planned(phase);
        struct RunJobs {
            JobSystem*& current;
            JobSystem* const outer;
            RunJobs(JobSystem*& at, JobSystem* now) : current(at), outer(std::exchange(at, now)) {}
            ~RunJobs() { current = outer; }
        };
        const RunJobs runJobs(m_jobs, jobs ? jobs : m_jobs);
        for (std::size_t i = 0; i < target.stretches.size(); ++i) {
            Stretch& stretch = *target.stretches[i];
            if (stretch.parallel && jobs && !m_deterministic) {
                runTogether(target, stretch, dt, *jobs);
                continue;
            }
            for (std::size_t k = stretch.first; k < stretch.last; ++k) runInOrder(target.systems[k], dt);
        }
    }

    void World::runInOrder(System& system, float dt) {
        MGE_PROFILE_SCOPE_AT(m_profiler, system.name, system.profileSite);
        if (system.access) {
            const DeclaredScope declared(m_registry, *system.access);
            system.function(*this, dt);
        } else {
            system.function(*this, dt);
        }
    }

    void World::runTogether(Phase& phase, Stretch& stretch, float dt, JobSystem& jobs) {
        for (std::size_t i = stretch.first; i < stretch.last; ++i) {
            for (const auto createPool : phase.systems[i].access->m_createPools) createPool(m_registry);
        }
        stretch.world = this;
        stretch.systems = phase.systems.data();
        stretch.dt = dt;
        struct Together {
            bool& flag;
            explicit Together(bool& parallel) : flag(parallel) { flag = true; }
            ~Together() { flag = false; }
        };
        {
            const Together together(m_parallel);
            stretch.graph.run(&jobs);
        }
#if MGE_PROFILING
        if (!m_profiler) return;
        for (std::size_t i = stretch.first; i < stretch.last; ++i) {
            const Stretch::Measure& measure = stretch.measures[i - stretch.first];
            m_profiler->add(phase.systems[i].name, phase.systems[i].profileSite, measure.ticks,
                            measure.allocations);
        }
#endif
    }
}

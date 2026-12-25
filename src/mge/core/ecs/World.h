#pragma once

#include <mge/core/ProfileSite.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/SystemAccess.h>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace mge {

    // When in the frame a system runs
    enum class SystemPhase {
        Fixed,  // Inside each fixed step (deterministic simulation), dt = fixedDelta
        Update, // Once per frame before onUpdate, dt = scaled delta
        Render, // Once per frame before onRender, dt = scaled delta
        Count
    };

    class World;
    class JobSystem;
    class Profiler;
    using SystemFunction = std::function<void(World& world, float dt)>;

    // Entity registry + systems ordered by phase. Application owns one (app.world()) and runs each phase in
    // its loop. The systems of a phase run in registration order, on the main thread. Those that declare what
    // they use (#496) run at the same time as others of the same phase, on any thread, if they don't touch
    // the same and there is no undeclared system between them. The result is the same as in order.
    class World {
    public:
        Registry& registry() { return m_registry; }
        const Registry& registry() const { return m_registry; }

        void addSystem(SystemPhase phase, std::string name, SystemFunction system);
        void addSystem(SystemPhase phase, std::string name, SystemAccess access, SystemFunction system);
        // Without a JobSystem, in order and on this thread
        void run(SystemPhase phase, float dt, JobSystem* jobs = nullptr);
        std::size_t systemCount(SystemPhase phase) const;
        // Whether some of its systems can run at the same time, and so a JobSystem is of use
        bool hasParallelSystems(SystemPhase phase);

        // Always in order and on one thread, also with a JobSystem: for rollback, replication and replays,
        // where a system that uses something without declaring it would only fail from time to time.
        // MGE_DETERMINISTIC=1 turns it on.
        void setDeterministic(bool deterministic) { m_deterministic = deterministic; }
        bool deterministic() const { return m_deterministic; }

        // For the loops inside a system, as parallelFor(world.jobs(), ...) (#497): the one of run(), else
        // what the source gives (Application: its jobs(), whose threads start at the first call). Null if
        // there is none, and if the world is deterministic. Ask for it only with enough work to share out.
        JobSystem* jobs() const;
        void setJobSource(std::function<JobSystem*()> source) { m_jobSource = std::move(source); }

        void setProfiler(Profiler* profiler);
        // Null while systems run at the same time: it is only for the main thread. Each system is still
        // timed.
        Profiler* profiler() const { return m_parallel ? nullptr : m_profiler; }

    private:
        struct System {
            std::string name;
            SystemFunction function;
            std::optional<SystemAccess> access;
            ProfileSite profileSite;
        };
        struct Stretch;
        struct Phase {
            std::vector<System> systems;
            std::vector<std::shared_ptr<Stretch>> stretches; // Made by planned()
            bool planned = false;
        };

        Phase& planned(SystemPhase phase);
        void add(SystemPhase phase, System system);
        void runInOrder(System& system, float dt);
        void runTogether(Phase& phase, Stretch& stretch, float dt, JobSystem& jobs);

        Registry m_registry;
        std::array<Phase, static_cast<std::size_t>(SystemPhase::Count)> m_phases;
        Profiler* m_profiler = nullptr;
        JobSystem* m_jobs = nullptr; // Of the run() in progress
        std::function<JobSystem*()> m_jobSource;
        bool m_deterministic = false;
        bool m_parallel = false; // Systems are running at the same time
    };
}

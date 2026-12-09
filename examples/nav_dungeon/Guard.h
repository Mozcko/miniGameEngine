#pragma once

#include <examples/nav_dungeon/DungeonLogic.h>
#include <mge/core/ai/Perception.h>
#include <mge/core/ai/StateMachine.h>
#include <mge/core/nav/NavMesh.h>

#include <string>
#include <vector>

// AI guard (#210): patrols between waypoints, notices the player in its sight cone (walls block the view),
// chases along navmesh paths, searches the last known position when the player escapes, then returns to its
// patrol. A hierarchical StateMachine drives it: Patrol | Alert{Chase, Search}. Headless and deterministic.
namespace navdungeon {

    struct GuardSettings {
        float patrolSpeed = 1.8f;
        float chaseSpeed = 3.4f;
        float repathInterval = 0.3f; // Chase: seconds between new paths to the target
        float searchSeconds = 3.0f;  // Looking around the last known position
        float turnSpeed = 6.0f;      // Radians per second the view turns towards where it walks
        float eyeHeight = 1.2f;
        mge::SightSettings sight{9.0f, 100.0f, 1.2f, 3.0f};
    };

    // Line of sight across the tile layout (walls = non-floor tiles), sampled every 0.1 tiles
    bool layoutLineOfSight(const Layout& layout, const glm::vec3& from, const glm::vec3& to);

    class Guard {
    public:
        Guard(const mge::NavMesh& navMesh, const Layout& layout, std::vector<glm::vec3> waypoints,
              const GuardSettings& settings = {});

        // One fixed step; player = the only target here, noises optional
        void step(float dt, const glm::vec3& player, const std::vector<mge::NoiseEvent>& noises = {});

        glm::vec3 position() const { return m_position; }
        glm::vec3 forward() const { return m_forward; }
        std::string state() const { return m_fsm.path(); } // "Patrol", "Alert/Chase", "Alert/Search"
        bool chasing() const { return m_fsm.isIn(m_chase); }
        bool alerted() const { return m_fsm.isIn(m_alert); }
        const mge::Perception& perception() const { return m_perception; }
        const mge::NavPath& path() const { return m_path; }
        std::size_t waypoint() const { return m_waypoint; }
        const GuardSettings& settings() const { return m_settings; }

        static constexpr mge::Entity kPlayer{1, 0};

    private:
        struct Context {
            Guard& guard;
            float dt = 0.0f;
        };

        void walkTo(const glm::vec3& goal);
        void follow(float speed, float dt);
        bool arrived() const;

        const mge::NavMesh& m_navMesh;
        const Layout& m_layout;
        std::vector<glm::vec3> m_waypoints;
        GuardSettings m_settings;
        mge::StateMachine<Context> m_fsm;
        int m_patrol = -1, m_alert = -1, m_chase = -1, m_search = -1;
        mge::Perception m_perception;

        glm::vec3 m_position{0.0f};
        glm::vec3 m_forward{0.0f, 0.0f, -1.0f};
        mge::NavPath m_path;
        std::size_t m_cursor = 1;
        std::size_t m_waypoint = 0;
        float m_repath = 0.0f;
        bool m_started = false;
    };

} // namespace navdungeon

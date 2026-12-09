#include <examples/nav_dungeon/Guard.h>

#include <algorithm>
#include <cmath>

namespace navdungeon {

    bool layoutLineOfSight(const Layout& layout, const glm::vec3& from, const glm::vec3& to) {
        const glm::vec2 a(from.x, from.z), b(to.x, to.z);
        const float length = glm::distance(a, b);
        const int samples = std::max(1, int(std::ceil(length / 0.1f)));
        for (int i = 0; i <= samples; ++i) {
            const glm::vec2 p = a + (b - a) * (float(i) / float(samples));
            if (!layout.isFloor(int(std::floor(p.x)), int(std::floor(p.y)))) return false;
        }
        return true;
    }

    Guard::Guard(const mge::NavMesh& navMesh, const Layout& layout, std::vector<glm::vec3> waypoints,
                 const GuardSettings& settings)
        : m_navMesh(navMesh), m_layout(layout), m_waypoints(std::move(waypoints)), m_settings(settings) {
        m_perception.settings.sight = settings.sight;
        if (!m_waypoints.empty()) m_position = m_waypoints[0];

        using Fsm = mge::StateMachine<Context>;
        Fsm::StateDesc patrol;
        patrol.onEnter = [](Context& c) {
            // Back to the nearest waypoint of the route
            Guard& g = c.guard;
            std::size_t nearest = 0;
            for (std::size_t i = 1; i < g.m_waypoints.size(); ++i)
                if (glm::distance(g.m_waypoints[i], g.m_position) <
                    glm::distance(g.m_waypoints[nearest], g.m_position))
                    nearest = i;
            g.m_waypoint = nearest;
            g.walkTo(g.m_waypoints[nearest]);
        };
        patrol.onUpdate = [](Context& c, float dt) {
            Guard& g = c.guard;
            if (g.arrived()) {
                g.m_waypoint = (g.m_waypoint + 1) % g.m_waypoints.size();
                g.walkTo(g.m_waypoints[g.m_waypoint]);
            }
            g.follow(g.m_settings.patrolSpeed, dt);
        };
        Fsm::StateDesc chase;
        chase.onEnter = [](Context& c) { c.guard.m_repath = 0.0f; };
        chase.onUpdate = [](Context& c, float dt) {
            Guard& g = c.guard;
            g.m_repath -= dt;
            const mge::PerceivedTarget* t = g.m_perception.find(kPlayer);
            if (t && g.m_repath <= 0.0f) {
                g.m_repath = g.m_settings.repathInterval;
                g.walkTo(t->lastKnownPosition - glm::vec3(0.0f, g.m_settings.eyeHeight, 0.0f));
            }
            g.follow(g.m_settings.chaseSpeed, dt);
        };
        Fsm::StateDesc search;
        search.onEnter = [](Context& c) {
            Guard& g = c.guard;
            if (const mge::PerceivedTarget* t = g.m_perception.find(kPlayer))
                g.walkTo(t->lastKnownPosition - glm::vec3(0.0f, g.m_settings.eyeHeight, 0.0f));
        };
        search.onUpdate = [](Context& c, float dt) {
            Guard& g = c.guard;
            if (!g.arrived()) {
                g.follow(g.m_settings.chaseSpeed * 0.8f, dt);
                return;
            }
            // Look around at the last known position
            const float angle = g.m_settings.turnSpeed * 0.3f * dt;
            g.m_forward = glm::vec3(std::cos(angle) * g.m_forward.x - std::sin(angle) * g.m_forward.z, 0.0f,
                                    std::sin(angle) * g.m_forward.x + std::cos(angle) * g.m_forward.z);
        };

        m_patrol = m_fsm.addState("Patrol", patrol);
        m_alert = m_fsm.addState("Alert");
        m_chase = m_fsm.addState("Chase", chase, m_alert);
        m_search = m_fsm.addState("Search", search, m_alert);
        auto seesPlayer = [](const Context& c) {
            const mge::PerceivedTarget* t = c.guard.m_perception.find(kPlayer);
            return t && t->visible;
        };
        m_fsm.addTransition(m_patrol, m_chase, seesPlayer);
        m_fsm.addTransition(m_chase, m_search, [seesPlayer](const Context& c) { return !seesPlayer(c); });
        m_fsm.addTransition(m_search, m_chase, seesPlayer);
        m_fsm.addTransition(m_search, m_patrol, [](const Context& c) {
            return c.guard.arrived() && c.guard.m_fsm.timeInState() >= c.guard.m_settings.searchSeconds;
        });
        // A noise puts a calm guard on alert: it goes to look
        m_fsm.addTransition(m_patrol, m_search, [](const Context& c) {
            const mge::PerceivedTarget* t = c.guard.m_perception.find(kPlayer);
            return t && t->heard;
        });
    }

    void Guard::walkTo(const glm::vec3& goal) {
        m_path = m_navMesh.findPath(m_position, goal);
        m_cursor = 1;
    }

    bool Guard::arrived() const {
        return !m_path.found() || m_cursor >= m_path.points.size();
    }

    void Guard::follow(float speed, float dt) {
        if (!m_path.found()) return;
        const glm::vec3 before = m_position;
        mge::advanceAlongPath(m_path, m_cursor, m_position, speed * dt);
        glm::vec3 moved = m_position - before;
        moved.y = 0.0f;
        const float len = glm::length(moved);
        if (len > 1e-5f) {
            // Turn the view towards the walking direction (smoothly)
            const glm::vec3 target = moved / len;
            const float blend = std::min(1.0f, m_settings.turnSpeed * dt);
            const glm::vec3 f = m_forward + (target - m_forward) * blend;
            const float fl = glm::length(f);
            m_forward = fl > 1e-5f ? f / fl : target;
        }
    }

    void Guard::step(float dt, const glm::vec3& player, const std::vector<mge::NoiseEvent>& noises) {
        Context context{*this, dt};
        if (!m_started) {
            m_fsm.start(context);
            m_started = true;
        }
        const glm::vec3 eye = m_position + glm::vec3(0.0f, m_settings.eyeHeight, 0.0f);
        const glm::vec3 playerEye = player + glm::vec3(0.0f, m_settings.eyeHeight, 0.0f);
        const Layout& layout = m_layout;
        m_perception.update(
            eye, m_forward, {{kPlayer, playerEye}}, noises,
            [&layout](const glm::vec3& a, const glm::vec3& b) { return layoutLineOfSight(layout, a, b); },
            dt);
        m_fsm.update(context, dt);
    }

} // namespace navdungeon

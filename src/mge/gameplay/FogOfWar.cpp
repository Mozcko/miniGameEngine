#include <mge/gameplay/FogOfWar.h>

#include <mge/core/Log.h>
#include <mge/core/ScratchVector.h>
#include <mge/core/ecs/Transform.h>

#include <algorithm>
#include <cmath>

namespace mge {

    namespace {
        // The viewers of entities have keys above those of the game's own
        constexpr std::uint64_t kEntityBit = std::uint64_t{1} << 63;

        std::uint64_t keyOf(Entity entity) {
            return kEntityBit | (static_cast<std::uint64_t>(entity.generation) << 32) | entity.index;
        }

        bool validTeam(int team) {
            return team >= 0 && team < FogOfWar::kMaxTeams;
        }

        constexpr std::int64_t floorDiv(std::int64_t a, std::int64_t b) { // b > 0
            return a >= 0 ? a / b : -((-a + b - 1) / b);
        }

        // Symmetric shadow casting (Albert Ford): in rows away from the eye, with exact slopes. If A sees the
        // open cell B, then B sees A. blocks(cell) and reveal(cell) get cells relative to the eye; the ones
        // on the diagonals can come twice.
        struct Slope {
            std::int64_t up = 0, down = 1; // down > 0
        };
        struct Row {
            int depth;
            Slope start, end;
        };
        template <typename Blocks, typename Reveal>
        void castQuadrant(glm::ivec2 forward, glm::ivec2 right, int depthLimit, std::vector<Row>& rows,
                          const Blocks& blocks, const Reveal& reveal) {
            rows.push_back({1, {-1, 1}, {1, 1}});
            while (!rows.empty()) {
                Row row = rows.back();
                rows.pop_back();
                if (row.depth > depthLimit) {
                    continue;
                }
                const std::int64_t depth = row.depth;
                // Round to the nearest column; halves towards the middle of the row
                const std::int64_t first =
                    floorDiv(2 * depth * row.start.up + row.start.down, 2 * row.start.down);
                const std::int64_t last = -floorDiv(row.end.down - 2 * depth * row.end.up, 2 * row.end.down);
                bool any = false, wallBefore = false;
                for (std::int64_t column = first; column <= last; ++column) {
                    const glm::ivec2 cell = forward * row.depth + right * static_cast<int>(column);
                    const bool wall = blocks(cell);
                    const bool centre = column * row.start.down >= depth * row.start.up &&
                                        column * row.end.down <= depth * row.end.up;
                    if (wall || centre) {
                        reveal(cell);
                    }
                    const Slope edge{2 * column - 1, 2 * depth};
                    if (any && wallBefore && !wall) {
                        row.start = edge;
                    }
                    if (any && !wallBefore && wall) {
                        rows.push_back({row.depth + 1, row.start, edge});
                    }
                    any = true;
                    wallBefore = wall;
                }
                if (any && !wallBefore) {
                    rows.push_back({row.depth + 1, row.start, row.end});
                }
            }
        }
    } // namespace

    void FogOfWar::reset(glm::ivec2 size) {
        const std::uint64_t revision = m_revision;
        *this = FogOfWar();
        m_revision = revision + 1;
        m_size = glm::max(size, glm::ivec2(0));
        const std::size_t cells = static_cast<std::size_t>(m_size.x) * static_cast<std::size_t>(m_size.y);
        m_height.assign(cells, 0.0f);
        m_visible.assign(cells, 0);
        m_explored.assign(cells, 0);
    }

    void FogOfWar::setHeight(glm::ivec2 cell, float height) {
        if (!inside(cell) || m_height[index(cell)] == height || std::isnan(height)) {
            return;
        }
        m_height[index(cell)] = height;
        for (auto& [key, viewer] : m_viewers) {
            const glm::vec2 away(cell - viewer.cell);
            if (glm::dot(away, away) <= viewer.how.radius * viewer.how.radius) {
                hide(viewer);
                show(viewer);
            }
        }
    }

    void FogOfWar::shareSight(int team, int ally, bool on) {
        if (!validTeam(team) || !validTeam(ally) || team == ally) {
            return;
        }
        const auto bit = static_cast<std::uint8_t>(1u << team);
        const auto all = static_cast<std::uint8_t>(on ? m_sees[ally] | bit : m_sees[ally] & ~bit);
        m_revision += all != m_sees[ally] ? 1 : 0;
        m_sees[ally] = all;
    }

    FogState FogOfWar::state(glm::ivec2 cell, int team) const {
        if (!inside(cell) || !validTeam(team)) {
            return FogState::Hidden;
        }
        const std::size_t i = index(cell);
        return (m_visible[i] & m_sees[team]) != 0    ? FogState::Visible
               : (m_explored[i] & m_sees[team]) != 0 ? FogState::Explored
                                                     : FogState::Hidden;
    }

    void FogOfWar::show(Viewer& viewer) {
        // Only the cells it sees; what was there before was taken back with hide()
        const glm::ivec2 eye = viewer.cell;
        const float radius = viewer.how.radius;
        if (!inside(eye) || !(radius >= 0.0f)) {
            return;
        }
        std::vector<std::uint16_t>& count = m_count[viewer.how.team];
        if (count.empty()) {
            count.assign(m_height.size(), 0);
        }
        const auto bit = static_cast<std::uint8_t>(1u << viewer.how.team);
        const float eyes = m_height[index(eye)] + viewer.how.eyeHeight;
        const auto reveal = [&](glm::ivec2 away) {
            const glm::ivec2 cell = eye + away;
            const glm::vec2 offset(away);
            if (!inside(cell) || glm::dot(offset, offset) > radius * radius) {
                return;
            }
            const std::size_t i = index(cell);
            viewer.seen.push_back(static_cast<std::uint32_t>(i));
            ++count[i];
            if ((m_visible[i] & bit) == 0) {
                m_visible[i] |= bit;
                m_explored[i] |= bit;
                ++m_revision;
            }
        };
        const auto blocks = [&](glm::ivec2 away) {
            const glm::ivec2 cell = eye + away;
            return !inside(cell) || m_height[index(cell)] > eyes;
        };
        reveal({0, 0});
        const int limit = static_cast<int>(
            std::min(radius, static_cast<float>(std::max(m_size.x, m_size.y)))); // No use to look further
        ScratchVector<Row> rows;
        // Cells on the diagonals come twice, and are counted twice: hide() takes both back
        constexpr glm::ivec2 kForward[4] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
        for (const glm::ivec2 forward : kForward) {
            castQuadrant(forward, {-forward.y, forward.x}, limit, *rows, blocks, reveal);
        }
    }

    void FogOfWar::hide(Viewer& viewer) {
        std::vector<std::uint16_t>& count = m_count[viewer.how.team];
        const auto bit = static_cast<std::uint8_t>(1u << viewer.how.team);
        for (const std::uint32_t i : viewer.seen) {
            if (--count[i] == 0) {
                m_visible[i] = static_cast<std::uint8_t>(m_visible[i] & ~bit);
                ++m_revision;
            }
        }
        viewer.seen.clear();
    }

    FogOfWar::Viewer& FogOfWar::lookAs(std::uint64_t key, glm::ivec2 cell, const FogViewer& how) {
        const auto [found, isNew] = m_viewers.try_emplace(key);
        Viewer& viewer = found->second;
        if (isNew || viewer.cell != cell || viewer.how.radius != how.radius || viewer.how.team != how.team ||
            viewer.how.eyeHeight != how.eyeHeight) {
            hide(viewer);
            viewer.cell = cell;
            viewer.how = how;
            show(viewer);
        }
        return viewer;
    }

    void FogOfWar::look(std::uint32_t viewer, glm::ivec2 cell, const FogViewer& how) {
        if (!validTeam(how.team)) {
            MGE_LOG_WARN("Gameplay", "FogOfWar::look: there is no team ", how.team);
            return;
        }
        lookAs(viewer, cell, how);
    }

    void FogOfWar::forget(std::uint32_t viewer) {
        const auto found = m_viewers.find(viewer);
        if (found != m_viewers.end()) {
            hide(found->second);
            m_viewers.erase(found);
        }
    }

    void FogOfWar::update(Registry& registry, const NavGridMapping& mapping) {
        ++m_round;
        registry.each<FogViewer, Transform>([&](Entity entity, const FogViewer& how, const Transform& at) {
            if (validTeam(how.team)) {
                // Wherever it is, a cell that fits an int: next to the map, nothing is seen
                const glm::vec2 grid =
                    glm::clamp(glm::floor(mapping.toGrid(at.position)), glm::vec2(-1.0f), glm::vec2(m_size));
                lookAs(keyOf(entity), glm::ivec2(grid), how).round = m_round;
            }
        });
        for (auto it = m_viewers.begin(); it != m_viewers.end();) {
            if ((it->first & kEntityBit) != 0 && it->second.round != m_round) {
                hide(it->second);
                it = m_viewers.erase(it);
            } else {
                ++it;
            }
        }
    }

    void FogOfWar::explore(glm::ivec2 cell, int team) {
        const auto bit = static_cast<std::uint8_t>(validTeam(team) ? 1u << team : 0u);
        if (inside(cell) && (m_explored[index(cell)] | bit) != m_explored[index(cell)]) {
            m_explored[index(cell)] |= bit;
            ++m_revision;
        }
    }

    void FogOfWar::exploreAll(int team) {
        for (int y = 0; y < m_size.y; ++y) {
            for (int x = 0; x < m_size.x; ++x) {
                explore({x, y}, team);
            }
        }
    }

    // For each team that has seen anything: how many cells in a row are hidden, then explored, then hidden …
    json::Value FogOfWar::save() const {
        json::Value::Array teams;
        for (int team = 0; team < kMaxTeams; ++team) {
            const auto bit = static_cast<std::uint8_t>(1u << team);
            json::Value::Array runs;
            bool now = false, any = false;
            int length = 0;
            for (const std::uint8_t cell : m_explored) {
                if (((cell & bit) != 0) != now) {
                    runs.emplace_back(length);
                    length = 0;
                    now = !now;
                    any = true;
                }
                ++length;
            }
            runs.emplace_back(length);
            if (any) {
                teams.emplace_back(json::Value::Object{{"team", team}, {"explored", std::move(runs)}});
            }
        }
        return json::Value::Object{{"size", json::Value::Array{m_size.x, m_size.y}},
                                   {"teams", std::move(teams)}};
    }

    bool FogOfWar::load(const json::Value& saved) {
        const json::Value& size = saved["size"];
        if (!saved["teams"].isArray() || size.size() != 2 || size[0].asInt(-1) != m_size.x ||
            size[1].asInt(-1) != m_size.y) {
            return false;
        }
        std::vector<std::uint8_t> explored = m_visible; // What is seen now is explored, whatever it says
        for (const json::Value& team : saved["teams"].asArray()) {
            const int which = team.integer("team", -1);
            if (!validTeam(which)) {
                return false;
            }
            std::size_t cell = 0;
            bool now = false;
            for (const json::Value& run : team["explored"].asArray()) {
                const int length = run.asInt(-1);
                if (length < 0 || static_cast<std::size_t>(length) > explored.size() - cell) {
                    return false;
                }
                for (int i = 0; i < length; ++i, ++cell) {
                    explored[cell] |= static_cast<std::uint8_t>(now ? 1u << which : 0u);
                }
                now = !now;
            }
        }
        m_explored = std::move(explored);
        ++m_revision;
        return true;
    }

    void addFogSystem(World& world, FogOfWar& fog, NavGridMapping mapping) {
        const SystemAccess access = SystemAccess().reads<FogViewer, Transform>().writesShared(&fog);
        world.addSystem(SystemPhase::Fixed, "FogSystem", access,
                        [&fog, mapping](World& w, float) { fog.update(w.registry(), mapping); });
    }

    bool FogPicture::update(const FogOfWar& fog, int team, float dt) {
        const glm::ivec2 size = fog.size();
        const std::size_t cells = static_cast<std::size_t>(size.x) * static_cast<std::size_t>(size.y);
        const bool fresh = m_alpha.size() != cells || team != m_team; // Another map or team: no fading
        if (!fresh && !m_fading && fog.revision() == m_revision) {
            return false;
        }
        m_team = team;
        m_revision = fog.revision();
        m_fading = false;
        m_alpha.resize(cells);
        m_pixels.resize(cells * 4, 0);
        const float most =
            fresh || fadeSeconds <= 0.0f ? std::numeric_limits<float>::infinity() : dt / fadeSeconds;
        bool changed = fresh;
        std::size_t i = 0;
        for (int y = 0; y < size.y; ++y) {
            for (int x = 0; x < size.x; ++x, ++i) {
                const FogState state = fog.state({x, y}, team);
                const float goal = state == FogState::Visible    ? 0.0f
                                   : state == FogState::Explored ? explored
                                                                 : hidden;
                const float step = goal - m_alpha[i];
                m_alpha[i] = std::abs(step) <= most ? goal : m_alpha[i] + std::copysign(most, step);
                m_fading |= m_alpha[i] != goal;
                const auto alpha =
                    static_cast<std::uint8_t>(std::lround(glm::clamp(m_alpha[i], 0.0f, 1.0f) * 255.0f));
                changed |= m_pixels[i * 4 + 3] != alpha;
                m_pixels[i * 4 + 3] = alpha;
            }
        }
        return changed;
    }

} // namespace mge

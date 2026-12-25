#include <mge/gameplay/GroupOrders.h>

#include <mge/core/Jobs.h>
#include <mge/core/Log.h>
#include <mge/core/ScratchVector.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/nav/AgentStep.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <unordered_map>
#include <utility>

namespace mge {

    namespace {
        using nav_detail::cellOf;

        constexpr float kFar = std::numeric_limits<float>::max();
        constexpr float kSwap = 0.25f;            // Seconds without getting closer: asks who is in the way
        constexpr float kCreep = 0.1f;            // Of its speed. Slower than this isn't getting closer
        constexpr int kMostSwaps = 3;             // With no room for all it would never end
        constexpr float kPatience = 1.0f;         // Seconds without getting closer, near its place
        constexpr std::uint32_t kKeepField = 120; // Steps that a field stays without being used

        glm::vec2 ground(const Transform& transform) {
            return {transform.position.x, transform.position.z};
        }
        glm::vec2 rightOf(glm::vec2 forward) {
            return {-forward.y, forward.x};
        } // In x/z, seen from above
    } // namespace

    std::vector<glm::vec2> formationOffsets(Formation formation, std::size_t count, float spacing) {
        std::vector<glm::vec2> all;
        all.reserve(count);
        if (formation == Formation::Circle) {
            constexpr float kPi = 3.14159265f;
            const auto n = static_cast<float>(count);
            const float radius = count > 1 ? spacing * 0.5f / std::sin(kPi / n) : 0.0f;
            for (std::size_t i = 0; i < count; ++i) {
                // Right and left of the front in turns, so that the front ones come first
                const float turns = static_cast<float>((i + 1) / 2) * (i % 2 == 0 ? -1.0f : 1.0f) / n;
                all.push_back(radius * glm::vec2(std::sin(turns * 2.0f * kPi), std::cos(turns * 2.0f * kPi)));
            }
            return all;
        }
        const float shape = formation == Formation::Line     ? 4.0f
                            : formation == Formation::Column ? 0.25f
                                                             : 1.0f;
        const auto width =
            static_cast<std::size_t>(std::ceil(std::sqrt(static_cast<float>(count) * shape) - 1e-3f));
        for (std::size_t row = 0; all.size() < count; ++row) {
            const std::size_t most =
                formation == Formation::Wedge ? row + 1 : std::max<std::size_t>(width, 1);
            const std::size_t here = std::min(most, count - all.size());
            for (std::size_t i = 0; i < here; ++i) {
                all.emplace_back((static_cast<float>(i) - static_cast<float>(here - 1) * 0.5f) * spacing,
                                 -static_cast<float>(row) * spacing);
            }
        }
        const float depth = all.empty() ? 0.0f : all.back().y;
        for (glm::vec2& place : all) {
            place.y -= depth * 0.5f;
        }
        return all;
    }

    void GroupOrders::setMap(glm::ivec2 size, std::vector<float> costs, NavGridMapping mapping) {
        size = glm::max(size, glm::ivec2(0));
        const std::size_t cells = static_cast<std::size_t>(size.x) * static_cast<std::size_t>(size.y);
        if (costs.size() != cells || !(mapping.cellSize > 0.0f)) {
            MGE_LOG_ERROR("Gameplay", "GroupOrders::setMap: ", costs.size(), " costs for ", cells, " cells");
            return;
        }
        m_size = size;
        m_costs = std::move(costs);
        m_mapping = mapping;
        m_changed = true;
    }

    void GroupOrders::setCost(glm::ivec2 cell, float cost) {
        if (inside(cell) && m_costs[index(cell)] != cost) {
            m_costs[index(cell)] = cost;
            m_changed = true;
        }
    }

    void GroupOrders::findRegions() {
        if (!m_changed) {
            return;
        }
        m_changed = false;
        m_newMap = true;
        m_fields.clear();
        m_regions.assign(m_costs.size(), 0);
        std::uint32_t last = 0;
        ScratchVector<glm::ivec2> open;
        for (int y = 0; y < m_size.y; ++y) {
            for (int x = 0; x < m_size.x; ++x) {
                if (!walkable({x, y}) || m_regions[index({x, y})] != 0) {
                    continue;
                }
                m_regions[index({x, y})] = ++last;
                open->push_back({x, y});
                while (!open->empty()) {
                    const glm::ivec2 cell = open->back();
                    open->pop_back();
                    // A diagonal step needs a free neighbour, so these four are enough
                    for (const glm::ivec2 step : {glm::ivec2(1, 0), {-1, 0}, {0, 1}, {0, -1}}) {
                        const glm::ivec2 next = cell + step;
                        if (walkable(next) && m_regions[index(next)] == 0) {
                            m_regions[index(next)] = last;
                            open->push_back(next);
                        }
                    }
                }
            }
        }
    }

    bool GroupOrders::clearLine(glm::vec2 a, glm::vec2 b) const {
        glm::ivec2 cell = cellOf(a);
        const glm::ivec2 end = cellOf(b);
        const glm::vec2 way = b - a;
        const glm::ivec2 step(way.x > 0.0f ? 1 : -1, way.y > 0.0f ? 1 : -1);
        const glm::vec2 perCell = 1.0f / glm::max(glm::abs(way), glm::vec2(1e-9f));
        const glm::vec2 first = glm::abs(glm::vec2(cell + glm::max(step, glm::ivec2(0))) - a);
        glm::vec2 next = first * perCell;
        for (int left = std::abs(end.x - cell.x) + std::abs(end.y - cell.y); walkable(cell); --left) {
            if (cell == end) {
                return true;
            }
            if (left <= 0) {
                return false; // Rounding took it past the end
            }
            if (std::abs(next.x - next.y) < 1e-5f) { // Through a corner: only if both sides are free
                if (!walkable({cell.x + step.x, cell.y}) || !walkable({cell.x, cell.y + step.y})) {
                    return false;
                }
                cell += step;
                next += perCell;
                --left;
            } else if (next.x < next.y) {
                cell.x += step.x;
                next.x += perCell.x;
            } else {
                cell.y += step.y;
                next.y += perCell.y;
            }
        }
        return false;
    }

    std::optional<glm::vec2> GroupOrders::closestPoint(glm::vec2 grid, std::uint32_t region) const {
        const auto good = [&](glm::ivec2 cell) {
            const std::uint32_t there = regionAt(cell);
            return there != 0 && (region == 0 || there == region);
        };
        if (good(cellOf(grid))) {
            return grid;
        }
        std::optional<glm::vec2> best;
        float bestDistance = kFar;
        for (int y = 0; y < m_size.y; ++y) {
            for (int x = 0; x < m_size.x; ++x) {
                const glm::vec2 centre(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f);
                const glm::vec2 away = centre - grid;
                const float distance = glm::dot(away, away);
                if (distance < bestDistance && good({x, y})) {
                    best = centre;
                    bestDistance = distance;
                }
            }
        }
        return best;
    }

    // Where the units really end, in cells: where they should, if it isn't a long way around from the goal
    std::vector<glm::vec2> GroupOrders::places(glm::vec2 goal, const std::vector<glm::vec2>& wanted,
                                               float spacing) const {
        std::vector<glm::vec2> all(wanted.size(), goal);
        float reach = 0.0f;
        for (const glm::vec2 place : wanted) {
            reach = std::max(reach, glm::distance(goal, place));
        }
        // Walks from the goal, nearest cells first, to a bit more than twice as far as the farthest place
        struct Step {
            float distance;
            std::size_t cell;
            bool operator<(const Step& o) const { // For a heap with the nearest on top
                return distance != o.distance ? distance > o.distance : cell > o.cell;
            }
        };
        const auto width = static_cast<std::size_t>(m_size.x);
        std::unordered_map<std::size_t, float> ways;
        std::vector<std::size_t> order;
        std::priority_queue<Step> open;
        ways[index(cellOf(goal))] = 0.0f;
        open.push({0.0f, index(cellOf(goal))});
        while (!open.empty()) {
            const Step now = open.top();
            open.pop();
            if (now.distance > ways[now.cell]) {
                continue;
            }
            order.push_back(now.cell);
            const glm::ivec2 cell(static_cast<int>(now.cell % width), static_cast<int>(now.cell / width));
            for (int k = 0; k < 9; ++k) {
                const glm::ivec2 step(k % 3 - 1, k / 3 - 1);
                const glm::ivec2 next = cell + step;
                const float distance = now.distance + glm::length(glm::vec2(step));
                if (step == glm::ivec2(0) || distance > 2.0f * reach + 4.0f || !walkable(next) ||
                    !walkable({next.x, cell.y}) || !walkable({cell.x, next.y})) {
                    continue;
                }
                const auto [known, isNew] = ways.try_emplace(index(next), distance);
                if (isNew || distance < known->second) {
                    known->second = distance;
                    open.push({distance, index(next)});
                }
            }
        }

        std::vector<glm::vec2> taken;
        std::vector<std::size_t> homeless;
        for (std::size_t i = 0; i < wanted.size(); ++i) {
            const auto way = walkable(cellOf(wanted[i])) ? ways.find(index(cellOf(wanted[i]))) : ways.end();
            if (way != ways.end() && way->second <= 1.5f * glm::distance(goal, wanted[i]) + 3.0f) {
                all[i] = wanted[i];
                taken.push_back(wanted[i]);
            } else {
                homeless.push_back(i);
            }
        }
        // The others get the nearest places that are left, on a grid around the goal
        std::vector<glm::vec2> spare;
        for (const std::size_t cell : order) {
            if (spare.size() >= homeless.size()) {
                break;
            }
            const glm::vec2 corner(static_cast<float>(cell % width), static_cast<float>(cell / width));
            const glm::vec2 first = glm::ceil((corner - goal) / spacing);
            for (float y = first.y; goal.y + y * spacing < corner.y + 1.0f; ++y) {
                for (float x = first.x; goal.x + x * spacing < corner.x + 1.0f; ++x) {
                    const glm::vec2 place = goal + spacing * glm::vec2(x, y);
                    const bool crowded = std::any_of(taken.begin(), taken.end(), [&](glm::vec2 other) {
                        return glm::distance(other, place) < spacing * 0.9f;
                    });
                    if (!crowded && walkable(cellOf(place))) {
                        spare.push_back(place);
                    }
                }
            }
        }
        for (const std::size_t i : homeless) {
            const auto nearest = std::min_element(spare.begin(), spare.end(), [&](glm::vec2 a, glm::vec2 b) {
                return glm::distance(a, wanted[i]) < glm::distance(b, wanted[i]);
            });
            if (nearest == spare.end()) {
                break; // No room: the rest crowd around the goal
            }
            all[i] = *nearest;
            spare.erase(nearest);
        }
        return all;
    }

    std::size_t GroupOrders::move(Registry& registry, const std::vector<Entity>& units,
                                  const glm::vec3& target, const Options& options) {
        findRegions();
        struct Unit {
            Entity entity;
            glm::vec2 from; // World x/z
            std::uint32_t region;
        };
        std::vector<Unit> all;
        float radius = 0.0f, pace = kFar;
        for (const Entity entity : units) {
            const NavAgent* const agent = registry.tryGet<NavAgent>(entity);
            const Transform* const transform = registry.tryGet<Transform>(entity);
            const bool twice =
                std::any_of(all.begin(), all.end(), [&](const Unit& unit) { return unit.entity == entity; });
            if (!agent || !transform || twice) {
                continue;
            }
            const auto stands = closestPoint(toGrid(ground(*transform)), 0);
            if (!stands) {
                continue; // There is no ground at all
            }
            const UnitOrders* const orders = registry.tryGet<UnitOrders>(entity);
            const bool after = options.queue && orders && orders->moving();
            all.push_back(
                {entity, after ? orders->moves.back().place : ground(*transform), regionAt(cellOf(*stands))});
            radius = std::max(radius, agent->radius);
            pace = std::min(pace, agent->maxSpeed);
        }
        const float spacing = options.spacing > 0.0f ? options.spacing : std::max(radius * 2.5f, 1e-3f);

        // Units between which there is no way go each to their side
        std::stable_sort(all.begin(), all.end(),
                         [](const Unit& a, const Unit& b) { return a.region < b.region; });
        for (auto first = all.begin(); first != all.end();) {
            const auto last = std::find_if(first, all.end(),
                                           [&](const Unit& unit) { return unit.region != first->region; });
            const auto goal = closestPoint(toGrid({target.x, target.z}), first->region);
            const glm::vec2 centre = toWorld(*goal);

            glm::vec2 middle(0.0f);
            std::for_each(first, last, [&](const Unit& unit) { middle += unit.from; });
            middle /= static_cast<float>(last - first);
            glm::vec2 forward = options.facing.value_or(centre - middle);
            forward = glm::length(forward) > 1e-4f ? glm::normalize(forward) : glm::vec2(0.0f, -1.0f);
            const glm::vec2 right = rightOf(forward);

            const std::vector<glm::vec2> offsets =
                formationOffsets(options.formation, static_cast<std::size_t>(last - first), spacing);
            std::vector<glm::vec2> wanted;
            for (const glm::vec2 offset : offsets) {
                wanted.push_back(toGrid(centre + right * offset.x + forward * offset.y));
            }
            const std::vector<glm::vec2> found = places(*goal, wanted, spacing / m_mapping.cellSize);

            // The ones in front get the front rows, and in a row each one keeps its side: few cross
            std::stable_sort(first, last, [&](const Unit& a, const Unit& b) {
                return glm::dot(a.from, forward) > glm::dot(b.from, forward);
            });
            for (std::size_t begin = 0; begin < offsets.size();) {
                std::size_t end = begin;
                while (end < offsets.size() && offsets[end].y > offsets[begin].y - spacing * 0.01f) {
                    ++end;
                }
                const auto row = first + static_cast<std::ptrdiff_t>(begin);
                std::stable_sort(row, first + static_cast<std::ptrdiff_t>(end),
                                 [&](const Unit& a, const Unit& b) {
                                     return glm::dot(a.from, right) < glm::dot(b.from, right);
                                 });
                std::vector<std::size_t> across;
                for (std::size_t i = begin; i < end; ++i) {
                    across.push_back(i);
                }
                std::stable_sort(across.begin(), across.end(),
                                 [&](std::size_t a, std::size_t b) { return offsets[a].x < offsets[b].x; });
                for (std::size_t i = 0; i < across.size(); ++i) {
                    const Entity entity = row[static_cast<std::ptrdiff_t>(i)].entity;
                    UnitOrders* orders = registry.tryGet<UnitOrders>(entity);
                    if (!orders) {
                        orders = &registry.add<UnitOrders>(entity);
                    }
                    if (!options.queue) {
                        orders->moves.clear();
                        orders->route.clear();
                    }
                    orders->swaps = 0;
                    if (orders->moves.empty()) {
                        orders->closest = kFar;
                        orders->waited = 0.0f;
                    }
                    orders->moves.push_back(
                        {centre, toWorld(found[across[i]]), options.keepTogether ? pace : 0.0f});
                }
                begin = end;
            }
            first = last;
        }
        return all.size();
    }

    void GroupOrders::stop(Registry& registry, const std::vector<Entity>& units) {
        for (const Entity entity : units) {
            const Transform* const transform = registry.tryGet<Transform>(entity);
            if (UnitOrders* const orders = registry.tryGet<UnitOrders>(entity); orders && transform) {
                orders->moves.clear();
                orders->route.clear();
                orders->post = ground(*transform);
                orders->hasPost = true;
                orders->lastGoal = std::nullopt;
            }
        }
    }

    void GroupOrders::step(Registry& registry, float dt, JobSystem* jobs) {
        if (dt <= 0.0f) {
            return;
        }
        findRegions();
        ++m_step;
        struct Item {
            NavAgent* agent;
            Transform* transform;
            glm::vec2 position; // World x/z
            UnitOrders* orders;
            const FlowField* field;
            std::optional<glm::vec2> out; // Something was built where it stands: the way out
            float left;                   // Of the way to its place, once it is around it
        };
        ScratchVector<Item> items;
        ScratchVector<std::pair<std::size_t, Field*>> missing;
        const bool newMap = std::exchange(m_newMap, false);
        registry.each<UnitOrders, NavAgent, Transform>(
            [&](Entity, UnitOrders& orders, NavAgent& agent, Transform& transform) {
                if (!agent.active) {
                    return;
                }
                Item item{&agent, &transform, ground(transform), &orders, nullptr, std::nullopt, kFar};
                const glm::vec2 grid = toGrid(item.position);
                const auto stands = closestPoint(grid, 0);
                if (!stands) {
                    return;
                }
                if (*stands != grid) {
                    item.out = toWorld(*stands);
                }
                if (newMap) {
                    orders.route.clear();
                }
                if (orders.moving()) {
                    UnitMove& move = orders.moves.front();
                    const std::uint32_t region = regionAt(cellOf(*stands));
                    if (regionAt(cellOf(toGrid(move.goal))) != region) { // The map isn't what it was
                        move.goal = move.place = toWorld(*closestPoint(toGrid(move.goal), region));
                    } else if (regionAt(cellOf(toGrid(move.place))) != region) {
                        move.place = move.goal;
                    }
                    const std::size_t cell = index(cellOf(toGrid(move.goal)));
                    const auto [found, isNew] = m_fields.try_emplace(cell);
                    if (isNew) {
                        missing->push_back({cell, &found->second});
                    }
                    found->second.used = m_step;
                    item.field = &found->second.flow;
                }
                items->push_back(item);
            });
        for (auto it = m_fields.begin(); it != m_fields.end();) {
            it = m_step - it->second.used > kKeepField ? m_fields.erase(it) : std::next(it);
        }
        const auto width = static_cast<std::size_t>(std::max(m_size.x, 1));
        parallelFor(jobs, missing->size(), 1, [&](std::size_t first, std::size_t last) {
            for (std::size_t i = first; i < last; ++i) {
                const auto& [cell, field] = (*missing)[i];
                const glm::ivec2 goal(static_cast<int>(cell % width), static_cast<int>(cell / width));
                field->flow.build(m_size, {goal}, [this](int x, int y) { return m_costs[index({x, y})]; });
            }
        });

        const auto desire = [&](Item& item) {
            const NavAgent& agent = *item.agent;
            const UnitOrders& orders = *item.orders;
            if (item.out) {
                return steering::seek(item.position, *item.out, agent.maxSpeed);
            }
            if (orders.hold) {
                return glm::vec2(0.0f);
            }
            const float slow =
                std::max(agent.radius, agent.maxSpeed * agent.maxSpeed / std::max(agent.maxAccel, 1e-3f));
            if (!orders.moving()) {
                return orders.hasPost ? steering::arrive(item.position, orders.post, agent.maxSpeed, slow)
                                      : glm::vec2(0.0f);
            }
            const UnitMove& move = orders.moves.front();
            const float speed = move.pace > 0.0f ? std::min(move.pace, agent.maxSpeed) : agent.maxSpeed;
            const glm::vec2 grid = toGrid(item.position);
            // Far from it, with the others. Then each one its own way: through the middle of the group they
            // would only stand in the way of those who are there
            const float around =
                std::max(4.0f, 2.0f * glm::distance(move.goal, move.place) / m_mapping.cellSize);
            const glm::vec2 place = toGrid(move.place);
            std::vector<glm::vec2>& route = item.orders->route;
            if (glm::distance(grid, place) <= around && clearLine(grid, place)) {
                route.assign(1, move.place);
            } else if (route.empty() && item.field->distance(cellOf(grid)) > around) {
                item.left = kFar;
                return item.field->sample(grid) * speed;
            } else if (route.empty() || !clearLine(grid, toGrid(route.front()))) {
                route.clear();
                for (const glm::ivec2 cell :
                     findGridPath(m_size, cellOf(grid), cellOf(place), m_costs.data())) {
                    route.push_back(toWorld(glm::vec2(cell) + 0.5f));
                }
                route.push_back(move.place);
            }
            while (route.size() > 1 && clearLine(grid, toGrid(route[1]))) {
                route.erase(route.begin());
            }
            item.left = glm::distance(item.position, route.front());
            for (std::size_t i = 1; i < route.size(); ++i) {
                item.left += glm::distance(route[i - 1], route[i]);
            }
            return orders.moves.size() > 1 || route.size() > 1
                       ? steering::seek(item.position, route.front(), speed)
                       : steering::arrive(item.position, route.front(), speed, slow);
        };
        const auto isFree = [&](const Item& item, glm::vec2 p) {
            return item.out.has_value() || walkable(cellOf(toGrid(p)));
        };
        nav_detail::stepAgents(*items, dt, jobs, desire, isFree);

        for (Item& item : *items) {
            UnitOrders& orders = *item.orders;
            item.agent->arrived = !orders.moving();
            if (!orders.moving()) {
                continue;
            }
            const glm::vec2 now = ground(*item.transform);
            const glm::vec2 place = orders.moves.front().place;
            const float distance = glm::distance(now, place);
            const bool passing = orders.moves.size() > 1;
            bool done = distance <= item.agent->radius * (passing ? 2.0f : 0.25f);
            glm::vec2 post = place;
            if (item.left == kFar || item.left < orders.closest - kCreep * kSwap * item.agent->maxSpeed) {
                orders.closest = item.left;
                orders.waited = 0.0f;
            } else {
                const float before = orders.waited;
                orders.waited += dt;
                if (!done && before < kSwap && orders.waited >= kSwap && orders.swaps < kMostSwaps) {
                    // Somebody of the group is already there, right in the way: that one goes on to this
                    // one's place, and this one takes the other
                    const float reach = item.agent->radius * 3.5f;
                    for (Item& other : *items) {
                        UnitOrders& theirs = *other.orders;
                        const glm::vec2 there = ground(*other.transform);
                        if (theirs.moving() || theirs.hold || theirs.swaps >= kMostSwaps || !theirs.hasPost ||
                            theirs.lastGoal != orders.moves.front().goal ||
                            glm::distance(now, there) > reach || glm::distance(there, place) >= distance) {
                            continue;
                        }
                        theirs.moves.push_back(orders.moves.front());
                        orders.moves.front().place = theirs.post;
                        for (UnitOrders* const both : {&orders, &theirs}) {
                            both->route.clear();
                            both->closest = kFar;
                            both->waited = 0.0f;
                            ++both->swaps;
                        }
                        break;
                    }
                }
                if (!done && orders.waited >= kPatience) {
                    done = true;
                    post = distance <= item.agent->radius * 2.0f ? place : now; // It may be free later
                }
            }
            if (done) {
                orders.lastGoal = orders.moves.front().goal;
                orders.moves.erase(orders.moves.begin());
                orders.post = post;
                orders.hasPost = true;
                orders.closest = kFar;
                orders.waited = 0.0f;
                orders.route.clear();
                item.agent->arrived = !orders.moving();
            }
        }
    }

    void addGroupOrderSystem(World& world, GroupOrders& orders) {
        const SystemAccess access =
            SystemAccess().writes<UnitOrders, NavAgent, Transform>().writesShared(&orders);
        world.addSystem(SystemPhase::Fixed, "GroupOrderSystem", access, [&orders](World& w, float dt) {
            constexpr std::size_t kWorthSharing = 128;
            JobSystem* const jobs = w.registry().count<UnitOrders>() >= kWorthSharing ? w.jobs() : nullptr;
            orders.step(w.registry(), dt, jobs);
        });
    }

} // namespace mge

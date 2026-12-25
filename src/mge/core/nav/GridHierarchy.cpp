#include <mge/core/nav/GridHierarchy.h>

#include <mge/core/Log.h>
#include <mge/core/nav/GridScratch.h>
#include <mge/core/nav/GridSearch.h>

#include <algorithm>
#include <cstdlib>
#include <numeric>

namespace mge {

    using nav_detail::CellPacking;
    using nav_detail::kInfinity;
    using nav_detail::kSqrt2;

    namespace {

        constexpr std::uint32_t kNone = 0xffffffffu;
        // Up to so many chunks apart, a few extra cells matter: a search over the cells comes first, though
        // not a long one
        constexpr int kNearby = 3;
        // A long opening gets a portal for every so many cells
        constexpr int kPortalEvery = 8;

    } // namespace

    GridHierarchy::GridHierarchy(glm::ivec2 size, std::vector<float> costs,
                                 const GridHierarchyOptions& options, JobSystem* jobs)
        : m_options(options) {
        if (size.x <= 0 || size.y <= 0 ||
            costs.size() != static_cast<std::size_t>(size.x) * static_cast<std::size_t>(size.y)) {
            MGE_LOG_ERROR("Nav", "GridHierarchy: ", costs.size(), " costs for ", size.x, " x ", size.y,
                          " cells");
            return;
        }
        m_options.chunkSize = std::clamp(options.chunkSize, 8, 64);
        m_size = size;
        m_costs = std::move(costs);
        m_chunkCount = (size + m_options.chunkSize - 1) / m_options.chunkSize;
        m_chunks.resize(static_cast<std::size_t>(m_chunkCount.x) * static_cast<std::size_t>(m_chunkCount.y));
        m_right.resize(m_chunks.size());
        m_lower.resize(m_chunks.size());
        for (int y = 0; y < m_chunkCount.y; y++) {
            for (int x = 0; x < m_chunkCount.x; x++) {
                m_right[chunkIndex({x, y})] = findBorder({x, y}, false);
                m_lower[chunkIndex({x, y})] = findBorder({x, y}, true);
            }
        }
        std::vector<std::uint32_t> all(m_chunks.size());
        std::iota(all.begin(), all.end(), 0u);
        buildChunks(all, jobs);
        connectChunks();
    }

    GridHierarchy::Border GridHierarchy::findBorder(glm::ivec2 chunk, bool lower) const {
        const glm::ivec2 step = lower ? glm::ivec2(0, 1) : glm::ivec2(1, 0);
        const glm::ivec2 next = chunk + step;
        Border border;
        if (next.x >= m_chunkCount.x || next.y >= m_chunkCount.y) return border;
        const glm::ivec2 along(step.y, step.x);
        const glm::ivec2 first = next * m_options.chunkSize; // On the side of the next chunk
        const int length = lower ? chunkSize(chunk).x : chunkSize(chunk).y;
        const auto crossing = [&](int i) { // What it costs, both ways together; 0 when blocked
            const float there = m_costs[index(first + along * i)];
            const float here = m_costs[index(first + along * i - step)];
            return there > 0.0f && here > 0.0f ? there + here : 0.0f;
        };
        for (int i = 0; i < length; i++) {
            if (crossing(i) <= 0.0f) continue;
            int end = i + 1;
            while (end < length && crossing(end) > 0.0f) end++;
            const int count = (end - i + kPortalEvery - 1) / kPortalEvery;
            for (int k = 0; k < count; k++) {
                const int from = i + (end - i) * k / count;
                const int to = i + (end - i) * (k + 1) / count;
                // The cheapest place, such as a road, and of those the one in the middle
                int best = from;
                const auto offCentre = [&](int at) { return std::abs(2 * at + 1 - from - to); };
                for (int at = from + 1; at < to; at++) {
                    const float more = crossing(at) - crossing(best);
                    if (more < 0.0f || (more == 0.0f && offCentre(at) < offCentre(best))) best = at;
                }
                border.push_back(static_cast<std::uint8_t>(best));
            }
            i = end;
        }
        return border;
    }

    void GridHierarchy::buildChunks(const std::vector<std::uint32_t>& chunks, JobSystem* jobs) {
        parallelFor(jobs, chunks.size(), 8, [&](std::size_t first, std::size_t last) {
            nav_detail::withScratch(nullptr, [&](GridPathScratch::Data& data) {
                for (std::size_t i = first; i < last; i++) buildChunk(chunks[i], data);
                return true;
            });
        });
    }

    void GridHierarchy::buildChunk(std::size_t chunkAt, GridPathScratch::Data& data) {
        Chunk& chunk = m_chunks[chunkAt];
        const auto width = static_cast<std::size_t>(m_chunkCount.x);
        const glm::ivec2 at(static_cast<int>(chunkAt % width), static_cast<int>(chunkAt / width));
        const glm::ivec2 size = chunkSize(at);

        std::vector<glm::ivec2> cells;
        const auto add = [&](std::size_t side, const Border* border, glm::ivec2 first, glm::ivec2 along) {
            chunk.first[side] = static_cast<std::uint32_t>(cells.size());
            if (!border) return;
            for (const std::uint8_t place : *border) cells.push_back(first + along * static_cast<int>(place));
        };
        add(0, at.x > 0 ? &m_right[chunkAt - 1] : nullptr, {0, 0}, {0, 1});
        add(1, &m_right[chunkAt], {size.x - 1, 0}, {0, 1});
        add(2, at.y > 0 ? &m_lower[chunkAt - width] : nullptr, {0, 0}, {1, 0});
        add(3, &m_lower[chunkAt], {0, size.y - 1}, {1, 0});
        chunk.first[4] = static_cast<std::uint32_t>(cells.size());

        chunk.ways.resize(cells.size() * cells.size());
        data.chunk.load(chunkCosts(at), m_size.x, size, m_options.allowDiagonal, m_options.cutCorners);
        auto way = chunk.ways.begin();
        for (const glm::ivec2 from : cells) {
            data.chunk.run(from, false, data.open);
            for (const glm::ivec2 to : cells) *way++ = data.chunk.distance(to);
        }
        labelCells(at, chunk);
    }

    void GridHierarchy::labelCells(glm::ivec2 chunk, Chunk& to) const {
        const glm::ivec2 size = chunkSize(chunk);
        const float* const costs = chunkCosts(chunk);
        const auto count = static_cast<std::size_t>(size.x) * static_cast<std::size_t>(size.y);
        const auto isFree = [&](glm::ivec2 p) {
            return costs[static_cast<std::ptrdiff_t>(p.y) * m_size.x + p.x] > 0.0f;
        };
        const auto label = [&](glm::ivec2 p) -> std::uint16_t& {
            return to.labels[static_cast<std::size_t>(p.y * size.x + p.x)];
        };
        to.labels.assign(count, kBlocked);
        to.labelCount = 0;
        std::size_t labelled = 0;
        // Diagonal steps never lead where straight ones don't: they need a free cell beside them
        std::vector<glm::ivec2> open;
        for (int y = 0; y < size.y; y++) {
            for (int x = 0; x < size.x; x++) {
                if (!isFree({x, y}) || label({x, y}) != kBlocked) continue;
                const auto mine = static_cast<std::uint16_t>(to.labelCount++);
                label({x, y}) = mine;
                open.assign(1, {x, y});
                while (!open.empty()) {
                    const glm::ivec2 cell = open.back();
                    open.pop_back();
                    labelled++;
                    for (const glm::ivec2 step : {glm::ivec2(1, 0), {-1, 0}, {0, 1}, {0, -1}}) {
                        const glm::ivec2 next = cell + step;
                        if (next.x < 0 || next.y < 0 || next.x >= size.x || next.y >= size.y) continue;
                        if (!isFree(next) || label(next) != kBlocked) continue;
                        label(next) = mine;
                        open.push_back(next);
                    }
                }
            }
        }
        if (labelled == count) to.labels = {};
    }

    void GridHierarchy::connectChunks() {
        std::uint32_t portals = 0;
        std::uint32_t labels = 0;
        for (Chunk& chunk : m_chunks) {
            chunk.firstPortal = portals;
            chunk.firstLabel = labels;
            portals += chunk.first[4];
            labels += chunk.labelCount;
        }
        m_portals.resize(portals);
        m_regions.resize(labels);
        std::iota(m_regions.begin(), m_regions.end(), 0u);

        const auto root = [&](std::uint32_t label) {
            while (m_regions[label] != label) {
                m_regions[label] = m_regions[m_regions[label]];
                label = m_regions[label];
            }
            return label;
        };
        const auto labelOf = [&](glm::ivec2 cell) {
            const glm::ivec2 at = chunkOf(cell);
            const Chunk& chunk = m_chunks[chunkIndex(at)];
            if (chunk.labels.empty()) return chunk.firstLabel;
            const glm::ivec2 local = cell - at * m_options.chunkSize;
            return chunk.firstLabel +
                   chunk.labels[static_cast<std::size_t>(local.y * chunkSize(at).x + local.x)];
        };
        const auto join = [&](glm::ivec2 chunk, bool lower) {
            const std::size_t from = chunkIndex(chunk);
            const Border& border = lower ? m_lower[from] : m_right[from];
            if (border.empty()) return;
            const glm::ivec2 step = lower ? glm::ivec2(0, 1) : glm::ivec2(1, 0);
            const glm::ivec2 along(step.y, step.x);
            const std::size_t to = chunkIndex(chunk + step);
            const glm::ivec2 first = (chunk + step) * m_options.chunkSize;
            for (std::size_t i = 0; i < border.size(); i++) {
                const auto k = static_cast<std::uint32_t>(i);
                const std::uint32_t here =
                    m_chunks[from].firstPortal + m_chunks[from].first[lower ? 3 : 1] + k;
                const std::uint32_t there = m_chunks[to].firstPortal + m_chunks[to].first[lower ? 2 : 0] + k;
                const glm::ivec2 cell = first + along * static_cast<int>(border[i]);
                m_portals[here] = {cell - step, there, static_cast<std::uint32_t>(from)};
                m_portals[there] = {cell, here, static_cast<std::uint32_t>(to)};
                const std::uint32_t a = root(labelOf(cell - step));
                const std::uint32_t b = root(labelOf(cell));
                m_regions[std::max(a, b)] = std::min(a, b);
            }
        };
        for (int y = 0; y < m_chunkCount.y; y++) {
            for (int x = 0; x < m_chunkCount.x; x++) {
                join({x, y}, false);
                join({x, y}, true);
            }
        }
        for (std::uint32_t& region : m_regions) region = root(region);
    }

    void GridHierarchy::setCost(glm::ivec2 cell, float cost) {
        if (!inside(cell)) return;
        m_changes.push_back({cell, cost});
    }

    void GridHierarchy::update(JobSystem* jobs) {
        std::vector<std::uint32_t> touched;
        for (const Change& change : m_changes) {
            float& cost = m_costs[index(change.cell)];
            if (cost == change.cost) continue;
            cost = change.cost;
            touched.push_back(static_cast<std::uint32_t>(chunkIndex(chunkOf(change.cell))));
        }
        m_changes.clear();
        if (touched.empty()) return;
        const auto sortOut = [](std::vector<std::uint32_t>& chunks) {
            std::sort(chunks.begin(), chunks.end());
            chunks.erase(std::unique(chunks.begin(), chunks.end()), chunks.end());
        };
        sortOut(touched);

        // A chunk beside a changed one only has to be built again when their portals moved
        std::vector<std::uint32_t> dirty = touched;
        const auto width = static_cast<std::uint32_t>(m_chunkCount.x);
        const auto renew = [&](std::uint32_t chunk, bool lower) {
            const glm::ivec2 at(static_cast<int>(chunk % width), static_cast<int>(chunk / width));
            Border& border = lower ? m_lower[chunk] : m_right[chunk];
            Border now = findBorder(at, lower);
            if (now == border) return;
            border = std::move(now);
            dirty.push_back(chunk);
            dirty.push_back(chunk + (lower ? width : 1u));
        };
        for (const std::uint32_t chunk : touched) {
            renew(chunk, false);
            renew(chunk, true);
            if (chunk % width > 0) renew(chunk - 1, false);
            if (chunk >= width) renew(chunk - width, true);
        }
        sortOut(dirty);
        buildChunks(dirty, jobs);
        connectChunks();
    }

    std::uint32_t GridHierarchy::regionOf(glm::ivec2 cell) const {
        if (!inside(cell)) return kNone;
        const glm::ivec2 at = chunkOf(cell);
        const Chunk& chunk = m_chunks[chunkIndex(at)];
        if (chunk.labels.empty()) return m_regions[chunk.firstLabel];
        const glm::ivec2 local = cell - at * m_options.chunkSize;
        const std::uint16_t label =
            chunk.labels[static_cast<std::size_t>(local.y * chunkSize(at).x + local.x)];
        return label == kBlocked ? kNone : m_regions[chunk.firstLabel + label];
    }

    bool GridHierarchy::connected(glm::ivec2 a, glm::ivec2 b) const {
        const std::uint32_t region = regionOf(a);
        return region != kNone && region == regionOf(b);
    }

    std::size_t GridHierarchy::memoryBytes() const {
        std::size_t bytes = m_costs.capacity() * sizeof(float) + m_chunks.capacity() * sizeof(Chunk) +
                            (m_right.capacity() + m_lower.capacity()) * sizeof(Border) +
                            m_portals.capacity() * sizeof(Portal) +
                            m_regions.capacity() * sizeof(std::uint32_t);
        for (const Chunk& chunk : m_chunks) {
            bytes += chunk.ways.capacity() * sizeof(float) + chunk.labels.capacity() * sizeof(std::uint16_t);
        }
        return bytes;
    }

    GridPathOptions GridHierarchy::stepRules(int maxExpanded) const {
        GridPathOptions options;
        options.allowDiagonal = m_options.allowDiagonal;
        options.cutCorners = m_options.cutCorners;
        options.maxExpanded = maxExpanded;
        return options;
    }

    // Without anything in the way
    float GridHierarchy::straight(glm::ivec2 from, glm::ivec2 to) const {
        const nav_detail::GridQuery query{m_size, from, to, nullptr, nullptr, stepRules(0)};
        return query.heuristic(from.x, from.y);
    }

    float GridHierarchy::pathCost(const std::vector<glm::ivec2>& path) const {
        float sum = 0.0f;
        for (std::size_t i = 1; i < path.size(); i++) {
            const glm::ivec2 step = path[i] - path[i - 1];
            sum += m_costs[index(path[i])] * (step.x != 0 && step.y != 0 ? kSqrt2 : 1.0f);
        }
        return sum;
    }

    std::vector<glm::ivec2> GridHierarchy::findPath(glm::ivec2 start, glm::ivec2 goal,
                                                    GridPathScratch* scratch) const {
        if (!connected(start, goal)) return {};
        if (start == goal) return {start};
        return nav_detail::withScratch(scratch, [&](GridPathScratch::Data& data) {
            std::vector<glm::ivec2> direct;
            float directCost = kInfinity;
            const int chunkSize = m_options.chunkSize;
            const glm::ivec2 chunks = glm::abs(chunkOf(start) - chunkOf(goal));
            if (std::max(chunks.x, chunks.y) <= kNearby) {
                // With a chunk more at each side: only a way longer than two chunks could leave this box
                const glm::ivec2 first = (glm::min(chunkOf(start), chunkOf(goal)) - 1) * chunkSize;
                direct =
                    findIn(data.nearby, first, kNearby + 3, 4 * chunkSize * chunkSize, start, goal, data);
                if (!direct.empty()) directCost = pathCost(direct);
                const auto surely = static_cast<float>(2 * chunkSize);
                if (directCost <= std::max(surely, 1.02f * straight(start, goal))) return direct;
            }
            std::vector<glm::ivec2> path = follow(findRoute(start, goal, data), data);
            return pathCost(path) < directCost ? path : direct;
        });
    }

    // Start, then the portals the way goes through (both sides of each), then the goal
    std::vector<glm::ivec2> GridHierarchy::findRoute(glm::ivec2 start, glm::ivec2 goal,
                                                     GridPathScratch::Data& data) const {
        nav_detail::PortalSearch& search = data.portals;
        for (const std::uint32_t portal : search.touched) search.portals[portal] = {};
        search.touched.clear();
        const auto count = static_cast<std::uint32_t>(m_portals.size());
        const std::uint32_t goalId = count; // After the portals
        if (search.portals.size() <= count) search.portals.resize(std::size_t{count} + 1);

        const auto load = [&](glm::ivec2 at) {
            data.chunk.load(chunkCosts(at), m_size.x, chunkSize(at), m_options.allowDiagonal,
                            m_options.cutCorners);
        };
        const glm::ivec2 goalChunk = chunkOf(goal);
        const Chunk& last = m_chunks[chunkIndex(goalChunk)];
        load(goalChunk);
        data.chunk.run(goal - goalChunk * m_options.chunkSize, true, data.open);
        search.toGoal.resize(last.first[4]);
        for (std::uint32_t i = 0; i < last.first[4]; i++) {
            search.toGoal[i] =
                data.chunk.distance(m_portals[last.firstPortal + i].cell - goalChunk * m_options.chunkSize);
        }
        const glm::ivec2 startChunk = chunkOf(start);
        const Chunk& first = m_chunks[chunkIndex(startChunk)];
        load(startChunk);
        data.chunk.run(start - startChunk * m_options.chunkSize, false, data.open);

        nav_detail::OpenList& open = data.open;
        int bits = 1;
        while ((std::uint64_t{1} << bits) <= count) bits++;
        open.reset(straight(start, goal), bits);
        const auto heuristic = [&](std::uint32_t id) {
            return id == goalId ? 0.0f : straight(m_portals[id].cell, goal);
        };
        const auto reach = [&](std::uint32_t id, float g, std::uint32_t from) {
            nav_detail::PortalSearch::Portal& portal = search.portals[id];
            if (!(g < portal.best)) return;
            if (portal.best == kInfinity) search.touched.push_back(id);
            portal = {g, from};
            const float h = heuristic(id);
            open.push(g + h, h, id);
        };
        // Through the portals of a chunk, and out on their other side. That is where the search always is.
        const auto leave = [&](const Chunk& chunk, float g, std::uint32_t from, const auto& way) {
            for (std::uint32_t i = 0; i < chunk.first[4]; i++) {
                const float distance = way(i);
                if (distance == kInfinity) continue;
                const std::uint32_t other = m_portals[chunk.firstPortal + i].other;
                reach(other, g + distance + m_costs[index(m_portals[other].cell)], from);
            }
        };
        leave(first, 0.0f, kNone, [&](std::uint32_t i) {
            return data.chunk.distance(m_portals[first.firstPortal + i].cell -
                                       startChunk * m_options.chunkSize);
        });
        if (startChunk == goalChunk) {
            const float inside = data.chunk.distance(goal - startChunk * m_options.chunkSize);
            if (inside < kInfinity) reach(goalId, inside, kNone);
        }

        const auto isCurrent = [&](float f, float h, std::uint32_t id) {
            return search.portals[id].best + h == f;
        };
        std::uint32_t next = 0;
        while (open.pop(next, isCurrent)) {
            nav_detail::PortalSearch::Portal& portal = search.portals[next];
            if (next == goalId) break;
            const float g = portal.best;
            if (g == -kInfinity) continue;
            portal.best = -kInfinity;
            const Chunk& chunk = m_chunks[m_portals[next].chunk];
            const std::uint32_t local = next - chunk.firstPortal;
            if (&chunk == &last && search.toGoal[local] < kInfinity) {
                reach(goalId, g + search.toGoal[local], next);
            }
            const float* const ways = chunk.ways.data() + std::size_t{local} * chunk.first[4];
            leave(chunk, g, next, [&](std::uint32_t i) { return ways[i]; });
        }

        std::vector<glm::ivec2> route{goal};
        for (std::uint32_t at = search.portals[goalId].from; at != kNone; at = search.portals[at].from) {
            route.push_back(m_portals[at].cell);
            route.push_back(m_portals[m_portals[at].other].cell);
        }
        route.push_back(start);
        std::reverse(route.begin(), route.end());
        return route;
    }

    // The best way inside a square of so many chunks
    std::vector<glm::ivec2> GridHierarchy::findIn(nav_detail::AStar& search, glm::ivec2 corner, int chunks,
                                                  int maxExpanded, glm::ivec2 from, glm::ivec2 to,
                                                  GridPathScratch::Data& data) const {
        const glm::ivec2 size = glm::min(glm::ivec2(chunks * m_options.chunkSize), m_size);
        const glm::ivec2 first = glm::clamp(corner, glm::ivec2(0), m_size - size);
        nav_detail::GridQuery query{size,    from - first,          to - first, m_costs.data() + index(first),
                                    nullptr, stepRules(maxExpanded)};
        query.stride = m_size.x;
        std::vector<glm::ivec2> path = search.find(query, data.open);
        for (glm::ivec2& cell : path) cell += first;
        return path;
    }

    std::vector<glm::ivec2> GridHierarchy::follow(const std::vector<glm::ivec2>& route,
                                                  GridPathScratch::Data& data) const {
        std::vector<glm::ivec2> path{route.front()};
        // The way from the end of the path to route[target], without its first cell
        std::vector<glm::ivec2> ahead;
        std::size_t target = 0;
        while (target + 1 < route.size() || !ahead.empty()) {
            // Look past the next chunk of the route, to where it leaves the one after that. (Farther isn't
            // better: the way there could turn off the route, and back again with the next look.)
            const glm::ivec2 at = path.back();
            const glm::ivec2 chunk = chunkOf(at);
            std::size_t farthest = target;
            while (farthest + 1 < route.size()) {
                const glm::ivec2 next = chunkOf(route[farthest + 1]);
                const glm::ivec2 away = glm::abs(next - chunk);
                if (std::max(away.x, away.y) > 1) break;
                const glm::ivec2 last = chunkOf(route[farthest]);
                if (farthest > target && last != chunk && last != next) break;
                farthest++;
            }
            if (farthest > target) {
                std::vector<glm::ivec2> found =
                    findIn(data.window, (chunk - 1) * m_options.chunkSize, 3,
                           m_options.chunkSize * m_options.chunkSize * 9, at, route[farthest], data);
                if (found.empty() && ahead.empty()) return {}; // Can't be: the route is a way
                if (!found.empty()) {
                    found.erase(found.begin());
                    ahead = std::move(found);
                    target = farthest;
                }
            }
            // Go on to the next chunk, and look again from there
            std::size_t steps = 0;
            while (steps < ahead.size() && (target + 1 == route.size() || chunkOf(ahead[steps]) == chunk)) {
                steps++;
            }
            steps = std::min(steps + 1, ahead.size());
            path.insert(path.end(), ahead.begin(), ahead.begin() + static_cast<std::ptrdiff_t>(steps));
            ahead.erase(ahead.begin(), ahead.begin() + static_cast<std::ptrdiff_t>(steps));
        }
        return path;
    }

} // namespace mge

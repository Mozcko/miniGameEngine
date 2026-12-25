#include <mge/core/nav/AStar.h>

#include <mge/core/Bits.h>

#include <algorithm>

namespace mge::nav_detail {

    namespace {

        // The four sides, then the four corners between them (k & 1 → left, k & 2 → up)
        constexpr glm::ivec2 kSteps[8] = {{1, 0}, {-1, 0}, {0, 1},  {0, -1},
                                          {1, 1}, {-1, 1}, {1, -1}, {-1, -1}};
        constexpr float kStepLength[8] = {1.0f, 1.0f, 1.0f, 1.0f, kSqrt2, kSqrt2, kSqrt2, kSqrt2};

        // Corners that can be entered with these free sides (bit k → kSteps[k], also for the corners)
        unsigned cornersPastSides(unsigned freeSides, const GridPathOptions& options) {
            if (!options.allowDiagonal) return 0;
            unsigned corners = 0;
            for (unsigned k = 0; k < 4; k++) {
                const bool side = ((freeSides >> (k & 1u)) & 1u) != 0;
                const bool other = ((freeSides >> (2u + (k >> 1))) & 1u) != 0;
                // Without corner cutting both sides must be free; with it, at least one
                if (options.cutCorners ? (side || other) : (side && other)) corners |= 16u << k;
            }
            return corners;
        }

    } // namespace

    void AStar::prepare(glm::ivec2 size) {
        if (size != m_size) {
            m_size = {0, 0}; // In case the memory runs out
            m_stride = size.x + 2;
            const std::size_t count =
                static_cast<std::size_t>(m_stride) * (static_cast<std::size_t>(size.y) + 2);
            m_cells.assign(count, Cell{-kInfinity, 0.0f});
            m_arrivals.resize(count);
            m_size = size;
            m_firstRow = 0;
            m_lastRow = size.y - 1;
        }
        for (int y = m_firstRow; y <= m_lastRow; y++) {
            std::fill_n(m_cells.begin() + static_cast<std::ptrdiff_t>(index(0, y)), size.x, Cell{});
        }
        // All of them again, in case the cost function throws
        m_firstRow = 0;
        m_lastRow = size.y - 1;
    }

    std::vector<glm::ivec2> AStar::find(const GridQuery& query, OpenList& open) {
        prepare(query.size);
        const CellPacking packing(query.size);
        const std::ptrdiff_t stride = m_stride;
        const std::ptrdiff_t steps[8] = {1,          -1,         stride,      -stride,
                                         stride + 1, stride - 1, -stride + 1, -stride - 1};
        unsigned corners[16];
        for (unsigned sides = 0; sides < 16; sides++) {
            corners[sides] = cornersPastSides(sides, query.options);
        }

        const glm::ivec2 start = query.start;
        const std::uint32_t goal = packing.pack(query.goal.x, query.goal.y);
        Cell& first = m_cells[index(start.x, start.y)];
        first.best = 0.0f;
        first.cost = query.cost(start.x, start.y);
        const float h0 = query.heuristic(start.x, start.y);
        open.reset(h0, packing.bits);
        open.push(h0, h0, packing.pack(start.x, start.y));

        int firstRow = start.y;
        int lastRow = start.y;
        int expanded = 0;
        bool found = false;
        const auto isCurrent = [&](float f, float h, std::uint32_t cell) {
            return m_cells[index(packing.x(cell), packing.y(cell))].best + h == f;
        };
        std::uint32_t next = 0;
        while (open.pop(next, isCurrent)) {
            const int x = packing.x(next);
            const int y = packing.y(next);
            const std::size_t here = index(x, y);
            Cell* const cell = m_cells.data() + here;
            const float g = cell->best;
            if (g == -kInfinity) continue; // There was a cheaper way, already expanded
            if (next == goal) {
                found = true;
                break;
            }
            if (++expanded > query.options.maxExpanded) break;
            cell->best = -kInfinity;
            firstRow = std::min(firstRow, y);
            lastRow = std::max(lastRow, y);

            // Neighbours with a cheaper way through this cell, or never seen (they count as free here)
            const Cell* const above = cell - stride;
            const Cell* const below = cell + stride;
            const auto isBetter = [g](const Cell& to) { return g + to.cost < to.best ? 1u : 0u; };
            const auto isBetterAcross = [g](const Cell& to) {
                return g + to.cost * kSqrt2 < to.best ? 1u : 0u;
            };
            const auto isFree = [](const Cell& to) { return to.cost > 0.0f ? 1u : 0u; };
            const unsigned better = isBetter(cell[1]) | isBetter(cell[-1]) << 1 | isBetter(below[0]) << 2 |
                                    isBetter(above[0]) << 3 | isBetterAcross(below[1]) << 4 |
                                    isBetterAcross(below[-1]) << 5 | isBetterAcross(above[1]) << 6 |
                                    isBetterAcross(above[-1]) << 7;
            unsigned freeSides =
                isFree(cell[1]) | isFree(cell[-1]) << 1 | isFree(below[0]) << 2 | isFree(above[0]) << 3;
            const auto relax = [&](unsigned k) { // Returns whether the neighbour is free
                Cell& to = cell[steps[k]];
                const int toX = x + kSteps[k].x;
                const int toY = y + kSteps[k].y;
                if (to.cost == 0.0f) {
                    const float cost = query.cost(toX, toY);
                    if (!(cost > 0.0f)) {
                        to.best = -kInfinity;
                        return false;
                    }
                    to.cost = cost;
                }
                const float tentative = g + to.cost * kStepLength[k];
                if (!(tentative < to.best)) return true;
                to.best = tentative;
                m_arrivals[here + static_cast<std::size_t>(steps[k])] = static_cast<std::uint8_t>(k);
                const float h = query.heuristic(toX, toY);
                open.push(tentative + h, h, packing.pack(toX, toY));
                return true;
            };
            for (unsigned left = better & 15u; left != 0; left &= left - 1) {
                const unsigned k = static_cast<unsigned>(lowestBit(left));
                freeSides |= (relax(k) ? 1u : 0u) << k;
            }
            for (unsigned left = better & corners[freeSides]; left != 0; left &= left - 1) {
                relax(static_cast<unsigned>(lowestBit(left)));
            }
        }
        m_firstRow = std::max(firstRow - 1, 0);
        m_lastRow = std::min(lastRow + 1, m_size.y - 1);
        if (!found) return {};

        const auto before = [&](glm::ivec2 cell) { return cell - kSteps[m_arrivals[index(cell.x, cell.y)]]; };
        std::size_t length = 1;
        for (glm::ivec2 cell = query.goal; cell != start; cell = before(cell)) length++;
        std::vector<glm::ivec2> path(length);
        glm::ivec2 cell = query.goal;
        for (std::size_t i = length - 1; i > 0; i--, cell = before(cell)) path[i] = cell;
        path[0] = start;
        return path;
    }

} // namespace mge::nav_detail

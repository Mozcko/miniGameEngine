#include <mge/core/nav/GridPath.h>

#include <mge/core/Bits.h>
#include <mge/core/Log.h>
#include <mge/core/nav/GridSearch.h>
#include <mge/core/nav/JumpPoints.h>
#include <mge/core/nav/OpenList.h>

#include <algorithm>

namespace mge {

    namespace {

        using nav_detail::CellPacking;
        using nav_detail::GridQuery;
        using nav_detail::kInfinity;
        using nav_detail::kSqrt2;
        using nav_detail::OpenList;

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

        class AStar {
        public:
            std::vector<glm::ivec2> find(const GridQuery& query, OpenList& open);
            std::size_t memoryBytes() const {
                return m_cells.capacity() * sizeof(Cell) + m_arrivals.capacity();
            }

        private:
            struct Cell {
                // Cost of the cheapest way here so far. -infinity: no way can be better any more, because the
                // cell is blocked or was expanded
                float best = kInfinity;
                float cost = 0.0f; // 0 until the search gets to the cell, and for blocked ones
            };

            void prepare(glm::ivec2 size);
            std::size_t index(int x, int y) const {
                return static_cast<std::size_t>(y + 1) * static_cast<std::size_t>(m_stride) +
                       static_cast<std::size_t>(x + 1);
            }

            glm::ivec2 m_size{0, 0};
            int m_stride = 0;                     // Of a row, with a blocked cell at each end
            std::vector<Cell> m_cells;            // With a blocked row at each end as well: no edges to check
            std::vector<std::uint8_t> m_arrivals; // The step (kSteps) of the best way into each cell
            int m_firstRow = 0;                   // Rows to reset before the next search
            int m_lastRow = -1;
        };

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
                const unsigned better = isBetter(cell[1]) | isBetter(cell[-1]) << 1 |
                                        isBetter(below[0]) << 2 | isBetter(above[0]) << 3 |
                                        isBetterAcross(below[1]) << 4 | isBetterAcross(below[-1]) << 5 |
                                        isBetterAcross(above[1]) << 6 | isBetterAcross(above[-1]) << 7;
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

            const auto before = [&](glm::ivec2 cell) {
                return cell - kSteps[m_arrivals[index(cell.x, cell.y)]];
            };
            std::size_t length = 1;
            for (glm::ivec2 cell = query.goal; cell != start; cell = before(cell)) length++;
            std::vector<glm::ivec2> path(length);
            glm::ivec2 cell = query.goal;
            for (std::size_t i = length - 1; i > 0; i--, cell = before(cell)) path[i] = cell;
            path[0] = start;
            return path;
        }

    } // namespace

    struct GridPathScratch::Data {
        AStar aStar;
        nav_detail::JumpPointSearch jumpPoints;
        OpenList open;
    };

    GridPathScratch::GridPathScratch() : m_data(std::make_unique<Data>()) {}
    GridPathScratch::~GridPathScratch() = default;
    GridPathScratch::GridPathScratch(GridPathScratch&& other) noexcept = default;
    GridPathScratch& GridPathScratch::operator=(GridPathScratch&& other) noexcept = default;

    GridPathScratch::Data& GridPathScratch::data() {
        if (!m_data) m_data = std::make_unique<Data>(); // It was moved from
        return *m_data;
    }

    std::size_t GridPathScratch::memoryBytes() const {
        if (!m_data) return 0;
        return m_data->aStar.memoryBytes() + m_data->jumpPoints.memoryBytes() + m_data->open.memoryBytes();
    }

    namespace {

        std::vector<glm::ivec2> findPath(const GridQuery& query, GridPathScratch* scratch) {
            const auto inside = [&](glm::ivec2 p) {
                return p.x >= 0 && p.y >= 0 && p.x < query.size.x && p.y < query.size.y;
            };
            if (!inside(query.start) || !inside(query.goal)) return {};
            if (query.cost(query.start.x, query.start.y) <= 0.0f) return {};
            if (query.cost(query.goal.x, query.goal.y) <= 0.0f) return {};
            if (query.start == query.goal) return {query.start};
            if (CellPacking(query.size).bits > 32) {
                MGE_LOG_ERROR("Nav", "findGridPath: the grid is too large (", query.size.x, " x ",
                              query.size.y, ")");
                return {};
            }

            const auto search = [&](GridPathScratch::Data& data) {
                return query.options.uniformCost ? data.jumpPoints.find(query, data.open)
                                                 : data.aStar.find(query, data.open);
            };
            if (scratch) return search(scratch->data());

            // The thread's own one. It is taken while in use, since the cost function could search as well
            constexpr std::size_t kKeptBytes = std::size_t{16} << 20;
            thread_local std::unique_ptr<GridPathScratch> idle;
            std::unique_ptr<GridPathScratch> own = std::move(idle);
            if (!own) own = std::make_unique<GridPathScratch>();
            std::vector<glm::ivec2> path = search(own->data());
            if (own->memoryBytes() <= kKeptBytes) idle = std::move(own);
            return path;
        }

    } // namespace

    std::vector<glm::ivec2> findGridPath(glm::ivec2 size, glm::ivec2 start, glm::ivec2 goal,
                                         const GridCost& cost, const GridPathOptions& options,
                                         GridPathScratch* scratch) {
        if (!cost) return {};
        return findPath({size, start, goal, nullptr, &cost, options}, scratch);
    }

    std::vector<glm::ivec2> findGridPath(glm::ivec2 size, glm::ivec2 start, glm::ivec2 goal,
                                         const float* costs, const GridPathOptions& options,
                                         GridPathScratch* scratch) {
        if (!costs) return {};
        return findPath({size, start, goal, costs, nullptr, options}, scratch);
    }

} // namespace mge

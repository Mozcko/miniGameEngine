#pragma once

#include <mge/core/nav/GridSearch.h>
#include <mge/core/nav/OpenList.h>

#include <cstddef>
#include <cstdint>
#include <vector>

// Internal to mge_core
namespace mge::nav_detail {

    // A* over the cells of a grid, with a bucketed open list (#498)
    class AStar {
    public:
        std::vector<glm::ivec2> find(const GridQuery& query, OpenList& open);
        std::size_t memoryBytes() const { return m_cells.capacity() * sizeof(Cell) + m_arrivals.capacity(); }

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

} // namespace mge::nav_detail

#pragma once

#include <mge/core/nav/GridSearch.h>
#include <mge/core/nav/OpenList.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace mge::nav_detail {

    // Jump Point Search (#498; Harabor & Grastien 2011 and 2014) for grids where every free cell costs 1. Of
    // the many equally short paths across open ground it only follows the ones that move diagonally first and
    // then straight (without diagonals: up or down first, then sideways). Straight runs only stop at jump
    // points, the cells where an obstacle beside the run ends and paths can turn around it, so few cells go
    // through the open list. The runs look at 64 cells at a time: the free cells are kept as bits by row and
    // by column.
    class JumpPointSearch {
    public:
        std::vector<glm::ivec2> find(const GridQuery& query, OpenList& open);
        std::size_t memoryBytes() const;

    private:
        // Free cells of all the rows or all the columns. A blocked line and a blocked word at each side spare
        // the runs from looking for the edges of the grid.
        struct Lines {
            std::vector<std::uint64_t> words;
            std::ptrdiff_t stride = 0; // Words from a line to the next one

            void resize(int lineCount, int length);
            std::uint64_t* line(int i) { return words.data() + (i + 1) * stride + 1; }
        };
        struct Cell {
            float best = kInfinity; // Cheapest way here so far; -infinity once expanded
            std::uint32_t parent = 0;
        };

        void prepare(const GridQuery& query);
        // The bits are read from the costs block by block, as the runs get there: know() makes sure of those
        // of a block and of the blocks around it.
        void know(int blockX, int blockY) {
            if (m_known[blockIndex(blockX, blockY)] != kAround) readAround(blockX, blockY);
        }
        void readAround(int blockX, int blockY);
        void readBlock(int blockX, int blockY);
        std::size_t blockIndex(int blockX, int blockY) const {
            return static_cast<std::size_t>(blockY) * static_cast<std::size_t>(m_blocks.x) +
                   static_cast<std::size_t>(blockX);
        }
        std::size_t cellIndex(int x, int y) const {
            return static_cast<std::size_t>(y) * static_cast<std::size_t>(m_size.x) +
                   static_cast<std::size_t>(x);
        }
        bool isFree(int x, int y) { return ((m_rows.line(y)[x >> 6] >> (x & 63)) & 1u) != 0; }

        // The first jump point after `from` along a line (a row, or a column), or -1 when an obstacle comes
        // first. The goal is one as well; goal < 0 when it is on another line.
        int runForward(bool column, int line, int from, int goal);
        int runBackward(bool column, int line, int from, int goal);
        // Straight and diagonal runs from a cell; they reach() the jump points they find
        void runStraight(glm::ivec2 from, glm::ivec2 direction, float g);
        void runDiagonal(glm::ivec2 from, glm::ivec2 direction, float g);
        void runVertical(glm::ivec2 from, int direction, float g); // Without diagonals
        void reach(glm::ivec2 cell, float g);
        void expand(glm::ivec2 cell, glm::ivec2 arrival, float g);
        std::vector<glm::ivec2> pathToGoal() const;

        // Of the bits of a block of 64 × 64 cells
        static constexpr std::uint8_t kUnknown = 0;
        static constexpr std::uint8_t kRead = 1;
        static constexpr std::uint8_t kAround = 2; // Read, like the blocks around it

        glm::ivec2 m_size{0, 0};
        glm::ivec2 m_blocks{0, 0};
        Lines m_rows;
        Lines m_columns;
        std::vector<std::uint8_t> m_known; // Per block
        std::vector<Cell> m_cells;
        std::vector<std::uint32_t> m_touched; // Cells to reset before the next search

        // The search in progress
        const GridQuery* m_query = nullptr;
        bool m_cutCorners = false;
        CellPacking m_packing{glm::ivec2(1)};
        OpenList* m_open = nullptr;
        std::uint32_t m_parent = 0; // The cell being expanded
    };

} // namespace mge::nav_detail

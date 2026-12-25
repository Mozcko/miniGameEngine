#include <mge/core/nav/JumpPoints.h>

#include <mge/core/Bits.h>

#include <algorithm>

namespace mge::nav_detail {

    namespace {

        constexpr std::uint64_t kAllBits = ~std::uint64_t{0};

        // The bits of a line moved by one, so that each cell sees the one before or after it
        std::uint64_t cellsBefore(const std::uint64_t* line, int word) {
            return (line[word] << 1) | (line[word - 1] >> 63);
        }
        std::uint64_t cellsAfter(const std::uint64_t* line, int word) {
            return (line[word] >> 1) | (line[word + 1] << 63);
        }

        // Which of up to 64 cells are free: bit i for costs[i]
        std::uint64_t freeCells(const float* costs, int count) {
            std::uint8_t free[64] = {};
            for (int i = 0; i < count; i++) free[i] = costs[i] > 0.0f ? 1 : 0;
            std::uint64_t bits = 0;
            for (int i = 0; i < 64; i += 8) {
                std::uint64_t bytes = 0;
                for (int k = 0; k < 8; k++) bytes |= std::uint64_t{free[i + k]} << (8 * k);
                // Eight bytes of 0 or 1 to eight bits: the factor brings byte k to bit 56 + k
                bits |= ((bytes * 0x0102040810204080ull) >> 56) << i;
            }
            return bits;
        }

        // Bit x of word y becomes bit y of word x: swaps ever smaller squares across the diagonal
        void transpose(std::uint64_t (&bits)[64]) {
            std::uint64_t mask = 0x00000000ffffffffull;
            for (int size = 32; size != 0; size /= 2, mask ^= mask << size) {
                for (int i = 0; i < 64; i = ((i | size) + 1) & ~size) {
                    const std::uint64_t changed = ((bits[i] >> size) ^ bits[i | size]) & mask;
                    bits[i] ^= changed << size;
                    bits[i | size] ^= changed;
                }
            }
        }

    } // namespace

    void JumpPointSearch::Lines::resize(int lineCount, int length) {
        stride = (length + 63) / 64 + 2;
        words.assign(static_cast<std::size_t>(stride) * (static_cast<std::size_t>(lineCount) + 2), 0);
    }

    std::size_t JumpPointSearch::memoryBytes() const {
        return (m_rows.words.capacity() + m_columns.words.capacity()) * sizeof(std::uint64_t) +
               m_known.capacity() + m_cells.capacity() * sizeof(Cell) +
               m_touched.capacity() * sizeof(std::uint32_t);
    }

    void JumpPointSearch::prepare(const GridQuery& query) {
        m_query = &query;
        m_cutCorners = query.options.allowDiagonal && query.options.cutCorners;
        if (query.size != m_size) {
            const glm::ivec2 size = query.size;
            m_size = {0, 0}; // In case the memory runs out
            m_blocks = (size - 1) / 64 + 1;
            m_rows.resize(size.y, size.x);
            m_columns.resize(size.x, size.y);
            m_cells.assign(static_cast<std::size_t>(size.x) * static_cast<std::size_t>(size.y), Cell{});
            m_size = size;
        } else {
            for (const std::uint32_t i : m_touched) m_cells[i] = Cell{};
        }
        m_touched.clear();
        m_known.assign(blockIndex(0, m_blocks.y), kUnknown);
    }

    void JumpPointSearch::readAround(int blockX, int blockY) {
        for (int y = std::max(blockY - 1, 0); y <= std::min(blockY + 1, m_blocks.y - 1); y++) {
            for (int x = std::max(blockX - 1, 0); x <= std::min(blockX + 1, m_blocks.x - 1); x++) {
                if (m_known[blockIndex(x, y)] == kUnknown) readBlock(x, y);
            }
        }
        m_known[blockIndex(blockX, blockY)] = kAround;
    }

    void JumpPointSearch::readBlock(int blockX, int blockY) {
        const glm::ivec2 first(blockX * 64, blockY * 64);
        const glm::ivec2 size = glm::min(m_size - first, glm::ivec2(64));
        std::uint64_t bits[64] = {};
        for (int y = 0; y < size.y; y++) {
            if (m_query->values) {
                bits[y] = freeCells(m_query->values + cellIndex(first.x, first.y + y), size.x);
            } else {
                for (int x = 0; x < size.x; x++) {
                    bits[y] |= std::uint64_t{m_query->cost(first.x + x, first.y + y) > 0.0f} << x;
                }
            }
            m_rows.line(first.y + y)[blockX] = bits[y];
        }
        transpose(bits);
        for (int x = 0; x < size.x; x++) m_columns.line(first.x + x)[blockY] = bits[x];
        m_known[blockIndex(blockX, blockY)] = kRead;
    }

    int JumpPointSearch::runForward(bool column, int line, int from, int goal) {
        Lines& lines = column ? m_columns : m_rows;
        const std::uint64_t* const middle = lines.line(line);
        const std::uint64_t* const sideA = middle - lines.stride;
        const std::uint64_t* const sideB = middle + lines.stride;
        const int wordCount = column ? m_blocks.y : m_blocks.x;
        std::uint64_t ahead = kAllBits << ((from + 1) & 63);
        for (int word = (from + 1) >> 6; word < wordCount; word++, ahead = kAllBits) {
            know(column ? line >> 6 : word, column ? word : line >> 6);
            std::uint64_t stops = ~middle[word];
            if (m_cutCorners) {
                // Obstacles beside the run whose next cell is free, and can be entered diagonally
                stops |=
                    ((~sideA[word] & cellsAfter(sideA, word)) | (~sideB[word] & cellsAfter(sideB, word))) &
                    cellsAfter(middle, word);
            } else {
                // Free cells beside the run after an obstacle
                stops |=
                    (sideA[word] & ~cellsBefore(sideA, word)) | (sideB[word] & ~cellsBefore(sideB, word));
            }
            if (goal >> 6 == word) stops |= std::uint64_t{1} << (goal & 63);
            stops &= ahead;
            if (stops == 0) continue;
            const int stop = lowestBit(stops);
            return ((middle[word] >> stop) & 1u) != 0 ? word * 64 + stop : -1;
        }
        return -1;
    }

    int JumpPointSearch::runBackward(bool column, int line, int from, int goal) {
        Lines& lines = column ? m_columns : m_rows;
        const std::uint64_t* const middle = lines.line(line);
        const std::uint64_t* const sideA = middle - lines.stride;
        const std::uint64_t* const sideB = middle + lines.stride;
        std::uint64_t ahead = kAllBits >> (63 - ((from - 1) & 63));
        for (int word = (from - 1) >> 6; word >= 0; word--, ahead = kAllBits) {
            know(column ? line >> 6 : word, column ? word : line >> 6);
            std::uint64_t stops = ~middle[word];
            if (m_cutCorners) {
                stops |=
                    ((~sideA[word] & cellsBefore(sideA, word)) | (~sideB[word] & cellsBefore(sideB, word))) &
                    cellsBefore(middle, word);
            } else {
                stops |= (sideA[word] & ~cellsAfter(sideA, word)) | (sideB[word] & ~cellsAfter(sideB, word));
            }
            if (goal >> 6 == word) stops |= std::uint64_t{1} << (goal & 63);
            stops &= ahead;
            if (stops == 0) continue;
            const int stop = highestBit(stops);
            return ((middle[word] >> stop) & 1u) != 0 ? word * 64 + stop : -1;
        }
        return -1;
    }

    void JumpPointSearch::reach(glm::ivec2 cell, float g) {
        const std::size_t index = cellIndex(cell.x, cell.y);
        Cell& to = m_cells[index];
        if (!(g < to.best)) return;
        if (to.best == kInfinity) m_touched.push_back(static_cast<std::uint32_t>(index));
        to.best = g;
        to.parent = m_parent;
        const float h = m_query->heuristic(cell.x, cell.y);
        m_open->push(g + h, h, m_packing.pack(cell.x, cell.y));
    }

    void JumpPointSearch::runStraight(glm::ivec2 from, glm::ivec2 direction, float g) {
        const bool column = direction.y != 0;
        const int along = column ? 1 : 0;
        const int across = 1 - along;
        const glm::ivec2 goal = m_query->goal;
        const int goalAt = goal[across] == from[across] ? goal[along] : -1;
        const int stop = direction[along] > 0 ? runForward(column, from[across], from[along], goalAt)
                                              : runBackward(column, from[across], from[along], goalAt);
        if (stop < 0) return;
        glm::ivec2 cell = from;
        cell[along] = stop;
        reach(cell, g + static_cast<float>(std::abs(stop - from[along])));
    }

    void JumpPointSearch::runDiagonal(glm::ivec2 from, glm::ivec2 direction, float g) {
        glm::ivec2 cell = from;
        for (int steps = 1;; steps++) {
            know(cell.x >> 6, cell.y >> 6);
            const glm::ivec2 next = cell + direction;
            const bool sideX = isFree(next.x, cell.y);
            const bool sideY = isFree(cell.x, next.y);
            if (m_cutCorners ? !sideX && !sideY : !sideX || !sideY) return;
            if (!isFree(next.x, next.y)) return;
            const float here = g + static_cast<float>(steps) * kSqrt2;
            if (next == m_query->goal) return reach(next, here);
            // Cutting corners, paths can turn right behind an obstacle beside the run
            if (m_cutCorners &&
                ((!sideY && isFree(cell.x, next.y + direction.y) && isFree(next.x, next.y + direction.y)) ||
                 (!sideX && isFree(next.x + direction.x, cell.y) && isFree(next.x + direction.x, next.y)))) {
                return reach(next, here);
            }
            // The straight parts of the paths that turn here
            runStraight(next, {direction.x, 0}, here);
            runStraight(next, {0, direction.y}, here);
            cell = next;
        }
    }

    void JumpPointSearch::runVertical(glm::ivec2 from, int direction, float g) {
        glm::ivec2 cell = from;
        for (int steps = 1;; steps++) {
            know(cell.x >> 6, cell.y >> 6);
            cell.y += direction;
            if (!isFree(cell.x, cell.y)) return;
            const float here = g + static_cast<float>(steps);
            if (cell == m_query->goal) return reach(cell, here);
            runStraight(cell, {1, 0}, here);
            runStraight(cell, {-1, 0}, here);
        }
    }

    // Goes on in the directions that no other path of the same length covers. `arrival` is the direction of
    // the last step into the cell, (0, 0) at the start.
    void JumpPointSearch::expand(glm::ivec2 cell, glm::ivec2 arrival, float g) {
        know(cell.x >> 6, cell.y >> 6);
        const bool atStart = arrival == glm::ivec2(0);
        if (!m_query->options.allowDiagonal) {
            for (const int x : {1, -1}) {
                if (atStart || arrival.x == x) runStraight(cell, {x, 0}, g);
            }
            for (const int y : {1, -1}) {
                if (atStart || !isFree(cell.x - arrival.x, cell.y + y)) runVertical(cell, y, g);
            }
            return;
        }
        if (atStart) {
            for (const int side : {1, -1}) {
                runStraight(cell, {side, 0}, g);
                runStraight(cell, {0, side}, g);
                runDiagonal(cell, {side, 1}, g);
                runDiagonal(cell, {side, -1}, g);
            }
            return;
        }
        if (arrival.x != 0 && arrival.y != 0) { // Only when corners can be cut
            runStraight(cell, {arrival.x, 0}, g);
            runStraight(cell, {0, arrival.y}, g);
            runDiagonal(cell, arrival, g);
            if (!isFree(cell.x - arrival.x, cell.y)) runDiagonal(cell, {-arrival.x, arrival.y}, g);
            if (!isFree(cell.x, cell.y - arrival.y)) runDiagonal(cell, {arrival.x, -arrival.y}, g);
            return;
        }
        runStraight(cell, arrival, g);
        for (const int turn : {1, -1}) {
            const glm::ivec2 side(arrival.y * turn, arrival.x * turn);
            const glm::ivec2 obstacle = m_cutCorners ? cell + side : cell - arrival + side;
            if (isFree(obstacle.x, obstacle.y)) continue;
            runStraight(cell, side, g); // Stops at once at an obstacle right there
            runDiagonal(cell, arrival + side, g);
        }
    }

    std::vector<glm::ivec2> JumpPointSearch::pathToGoal() const {
        const auto parentOf = [&](glm::ivec2 cell) {
            const std::uint32_t parent = m_cells[cellIndex(cell.x, cell.y)].parent;
            return glm::ivec2(m_packing.x(parent), m_packing.y(parent));
        };
        const bool diagonal = m_query->options.allowDiagonal;
        const glm::ivec2 start = m_query->start;
        std::size_t length = 1;
        for (glm::ivec2 cell = m_query->goal; cell != start;) {
            const glm::ivec2 parent = parentOf(cell);
            const glm::ivec2 distance = glm::abs(parent - cell);
            length += static_cast<std::size_t>(diagonal ? std::max(distance.x, distance.y)
                                                        : distance.x + distance.y);
            cell = parent;
        }
        std::vector<glm::ivec2> path(length);
        glm::ivec2 cell = m_query->goal;
        glm::ivec2 parent = cell;
        for (std::size_t i = length; i-- > 0;) {
            path[i] = cell;
            if (cell == parent) parent = parentOf(cell);
            // Backwards: the straight part, then the diagonal (without diagonals: sideways, then up or down)
            const glm::ivec2 distance = glm::abs(parent - cell);
            const glm::ivec2 step = glm::sign(parent - cell);
            if (distance.x > distance.y || (!diagonal && distance.x != 0)) {
                cell.x += step.x;
            } else if (distance.y > distance.x) {
                cell.y += step.y;
            } else {
                cell += step;
            }
        }
        return path;
    }

    std::vector<glm::ivec2> JumpPointSearch::find(const GridQuery& query, OpenList& open) {
        prepare(query);
        m_packing = CellPacking(query.size);
        m_open = &open;
        m_parent = m_packing.pack(query.start.x, query.start.y);
        open.reset(query.heuristic(query.start.x, query.start.y), m_packing.bits);
        reach(query.start, 0.0f);

        const auto isCurrent = [&](float f, float h, std::uint32_t cell) {
            return m_cells[cellIndex(m_packing.x(cell), m_packing.y(cell))].best + h == f;
        };
        int expanded = 0;
        std::uint32_t next = 0;
        while (open.pop(next, isCurrent)) {
            const glm::ivec2 cell(m_packing.x(next), m_packing.y(next));
            if (cell == query.goal) return pathToGoal();
            Cell& here = m_cells[cellIndex(cell.x, cell.y)];
            const float g = here.best;
            if (g == -kInfinity) continue; // There was a cheaper way, already expanded
            if (++expanded > query.options.maxExpanded) return {};
            here.best = -kInfinity;
            // Its way in ended with the straight part, if there was one
            glm::ivec2 way = cell - glm::ivec2(m_packing.x(here.parent), m_packing.y(here.parent));
            const glm::ivec2 distance = glm::abs(way);
            if (!query.options.allowDiagonal || distance.x > distance.y) {
                way.y = 0;
            } else if (distance.y > distance.x) {
                way.x = 0;
            }
            m_parent = next;
            expand(cell, glm::sign(way), g);
        }
        return {};
    }

} // namespace mge::nav_detail

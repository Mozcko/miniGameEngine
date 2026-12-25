#include <mge/core/nav/HierarchySearch.h>

#include <algorithm>

namespace mge::nav_detail {

    void ChunkSearch::load(const float* costs, std::ptrdiff_t stride, glm::ivec2 size, bool allowDiagonal,
                           bool cutCorners) {
        m_allowDiagonal = allowDiagonal;
        m_cutCorners = cutCorners;
        m_size = size;
        m_stride = size.x + 2;
        const std::size_t count = static_cast<std::size_t>(m_stride) * static_cast<std::size_t>(size.y + 2);
        m_costs.assign(count, 0.0f);
        m_best.resize(count);
        m_sameCost = costs[0];
        for (int y = 0; y < size.y; y++) {
            for (int x = 0; x < size.x; x++) {
                const float cost = costs[y * stride + x];
                m_costs[index({x, y})] = cost > 0.0f ? cost : 0.0f;
                if (cost != m_sameCost) m_sameCost = 0.0f;
            }
        }
    }

    void ChunkSearch::run(glm::ivec2 cell, bool towards, OpenList& open) {
        if (m_sameCost > 0.0f) { // Open ground, and most maps have much of it
            for (int y = 0; y < m_size.y; y++) {
                for (int x = 0; x < m_size.x; x++) {
                    const auto dx = static_cast<float>(std::abs(x - cell.x));
                    const auto dy = static_cast<float>(std::abs(y - cell.y));
                    const float shorter = m_allowDiagonal ? std::min(dx, dy) : 0.0f;
                    m_best[index({x, y})] = m_sameCost * (dx + dy + (kSqrt2 - 2.0f) * shorter);
                }
            }
            return;
        }

        std::fill(m_best.begin(), m_best.end(), kInfinity);
        const std::ptrdiff_t stride = m_stride;
        const std::ptrdiff_t sides[4] = {1, -1, stride, -stride};
        // The buckets of the open list are as wide as the floats are far apart: it starts away from 0
        constexpr float kFirst = 128.0f;
        int bits = 1;
        while ((std::size_t{1} << bits) < m_best.size()) bits++;
        open.reset(kFirst, bits);
        const auto start = static_cast<std::uint32_t>(index(cell));
        m_best[start] = 0.0f;
        open.push(kFirst, 0.0f, start);
        const auto isCurrent = [&](float f, float, std::uint32_t i) { return m_best[i] + kFirst == f; };
        std::uint32_t next = 0;
        while (open.pop(next, isCurrent)) {
            const float* const costs = m_costs.data() + next;
            float* const best = m_best.data() + next;
            const float g = *best;
            const auto relax = [&](std::ptrdiff_t step, float length) {
                const float reached = g + (towards ? costs[0] : costs[step]) * length;
                if (reached < best[step]) {
                    best[step] = reached;
                    open.push(reached + kFirst, 0.0f,
                              static_cast<std::uint32_t>(static_cast<std::ptrdiff_t>(next) + step));
                }
            };
            for (const std::ptrdiff_t side : sides) {
                if (costs[side] > 0.0f) relax(side, 1.0f);
            }
            if (!m_allowDiagonal) continue;
            for (int k = 0; k < 4; k++) {
                const std::ptrdiff_t across = sides[k & 1];
                const std::ptrdiff_t along = sides[2 + (k >> 1)];
                const bool one = costs[across] > 0.0f;
                const bool other = costs[along] > 0.0f;
                if (costs[across + along] > 0.0f && (m_cutCorners ? (one || other) : (one && other))) {
                    relax(across + along, kSqrt2);
                }
            }
        }
    }

} // namespace mge::nav_detail

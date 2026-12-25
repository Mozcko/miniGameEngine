#pragma once

#include <mge/core/nav/GridSearch.h>
#include <mge/core/nav/OpenList.h>

#include <cstddef>
#include <cstdint>
#include <vector>

// The two small searches of GridHierarchy (#518). Internal to mge_core.
namespace mge::nav_detail {

    // The distances between one cell of a chunk and all its others, for ways that don't leave the chunk
    class ChunkSearch {
    public:
        // costs: the first cell of the chunk, with `stride` values from a row to the next one
        void load(const float* costs, std::ptrdiff_t stride, glm::ivec2 size, bool allowDiagonal,
                  bool cutCorners);
        // From this cell to the others or, with `towards`, from the others to this one
        void run(glm::ivec2 cell, bool towards, OpenList& open);
        // Of the last run; infinity when there is no way
        float distance(glm::ivec2 cell) const { return m_best[index(cell)]; }

        std::size_t memoryBytes() const { return (m_costs.capacity() + m_best.capacity()) * sizeof(float); }

    private:
        std::size_t index(glm::ivec2 cell) const {
            return static_cast<std::size_t>(cell.y + 1) * static_cast<std::size_t>(m_stride) +
                   static_cast<std::size_t>(cell.x + 1);
        }

        glm::ivec2 m_size{0, 0};
        int m_stride = 0;           // Of a row, with a blocked cell at each end
        std::vector<float> m_costs; // With a blocked row at each end as well
        std::vector<float> m_best;
        bool m_allowDiagonal = true;
        bool m_cutCorners = false;
        float m_sameCost = 0.0f; // Of all the cells, or 0 when they differ
    };

    // What the search through the portals of all chunks knows about each one
    struct PortalSearch {
        struct Portal {
            float best = kInfinity; // As in A*: -infinity once expanded
            std::uint32_t from = 0;
        };
        std::vector<Portal> portals;
        std::vector<std::uint32_t> touched; // To reset before the next search
        std::vector<float> toGoal;          // From each portal of the chunk of the goal

        std::size_t memoryBytes() const {
            return portals.capacity() * sizeof(Portal) + touched.capacity() * sizeof(std::uint32_t) +
                   toGoal.capacity() * sizeof(float);
        }
    };

} // namespace mge::nav_detail

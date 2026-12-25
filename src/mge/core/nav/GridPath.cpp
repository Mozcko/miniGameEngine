#include <mge/core/nav/GridPath.h>

#include <mge/core/Log.h>
#include <mge/core/nav/GridScratch.h>
#include <mge/core/nav/GridSearch.h>

namespace mge {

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
        return m_data->aStar.memoryBytes() + m_data->jumpPoints.memoryBytes() + m_data->open.memoryBytes() +
               m_data->window.memoryBytes() + m_data->nearby.memoryBytes() + m_data->chunk.memoryBytes() +
               m_data->portals.memoryBytes();
    }

    namespace {

        using nav_detail::CellPacking;
        using nav_detail::GridQuery;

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

            return nav_detail::withScratch(scratch, [&](GridPathScratch::Data& data) {
                return query.options.uniformCost ? data.jumpPoints.find(query, data.open)
                                                 : data.aStar.find(query, data.open);
            });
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

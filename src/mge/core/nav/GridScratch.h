#pragma once

#include <mge/core/nav/AStar.h>
#include <mge/core/nav/GridPath.h>
#include <mge/core/nav/HierarchySearch.h>
#include <mge/core/nav/JumpPoints.h>
#include <mge/core/nav/OpenList.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

// The working memory of the grid searches. Internal to mge_core.
namespace mge {

    struct GridPathScratch::Data {
        nav_detail::AStar aStar;
        nav_detail::JumpPointSearch jumpPoints;
        nav_detail::OpenList open;
        // GridHierarchy: searches in two sizes of parts of the grid, distances in a chunk, and the graph of
        // portals
        nav_detail::AStar window;
        nav_detail::AStar nearby;
        nav_detail::ChunkSearch chunk;
        nav_detail::PortalSearch portals;
    };

    namespace nav_detail {

        // Calls search(data) with the caller's scratch, or with the thread's own one: that is taken while in
        // use, since a cost function could search as well, and freed when it got large
        template <typename Search> auto withScratch(GridPathScratch* scratch, const Search& search) {
            if (scratch) return search(scratch->data());
            constexpr std::size_t kKeptBytes = std::size_t{16} << 20;
            thread_local std::unique_ptr<GridPathScratch> idle;
            std::unique_ptr<GridPathScratch> own = std::move(idle);
            if (!own) own = std::make_unique<GridPathScratch>();
            auto result = search(own->data());
            if (own->memoryBytes() <= kKeptBytes) idle = std::move(own);
            return result;
        }

    } // namespace nav_detail

} // namespace mge

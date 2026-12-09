#pragma once

#include <mge/core/nav/GridPath.h>
#include <mge/physics/GridQuery.h>

#include <glm/glm.hpp>

#include <utility>

// Voxel worlds as a walkable grid (#209): one floor level of a voxel world becomes a GridCost for
// findGridPath / FlowField. Grid cell (x, y) is block column (origin.x + x, origin.z + y); it is walkable
// when the block under origin.y is solid and `clearance` blocks from origin.y up are free.
namespace mge {

    inline GridCost voxelWalkableCost(SolidQuery isSolid, glm::ivec3 origin, int clearance = 2) {
        return [isSolid = std::move(isSolid), origin, clearance](int x, int y) {
            const glm::ivec3 feet(origin.x + x, origin.y, origin.z + y);
            if (!isSolid({feet.x, feet.y - 1, feet.z})) return 0.0f;
            for (int h = 0; h < clearance; h++)
                if (isSolid({feet.x, feet.y + h, feet.z})) return 0.0f;
            return 1.0f;
        };
    }

} // namespace mge

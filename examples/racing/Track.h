#pragma once

#include <mge/procgen/MeshData.h>

#include <glm/glm.hpp>

#include <cstddef>
#include <vector>

// racing (#511): the rules of the racing game, headless and deterministic. Units are metres, y up.
namespace racing {

    // A place on the center of the road
    struct RoadPoint {
        glm::vec3 position{0.0f};
        glm::vec3 forward{0.0f, 0.0f, -1.0f};
        glm::vec3 right{1.0f, 0.0f, 0.0f};
        glm::vec3 up{0.0f, 1.0f, 0.0f};
        float curvature = 0.0f; // 1/m, positive to the right
    };

    // A closed road through a few points, banked in its curves, and the hills around it. Distances are
    // measured along the center from the start line, and go around.
    class Track {
    public:
        static constexpr float kHalfWidth = 5.5f; // Of the asphalt
        static constexpr float kCurb = 0.8f;      // Width of the red and white edges
        static constexpr float kExtent = 170.0f;  // The ground goes from -kExtent to kExtent

        Track();

        float length() const { return m_length; }
        float wrap(float distance) const; // To [0, length)
        RoadPoint at(float distance) const;
        // Distance along the road of the point nearest to `position`: anywhere, or no farther than `reach`
        // from `around`, so that a car can't cut through the grass to another part of the track
        float nearest(const glm::vec3& position) const;
        float nearest(const glm::vec3& position, float around, float reach) const;
        // Metres to the right of the center, for the point of the road at `distance`
        float offset(const glm::vec3& position, float distance) const;

        float groundHeight(float x, float z) const;

        mge::MeshData roadMesh() const;
        mge::MeshData groundMesh() const;

    private:
        static constexpr float kStep = 2.0f; // Between two points of m_points

        const RoadPoint& point(long index) const;

        std::vector<RoadPoint> m_points;
        float m_length = 0.0f;
        float m_step = kStep; // The same, so that a whole number of them makes a lap
    };

} // namespace racing

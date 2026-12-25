#pragma once

#include <mge/physics/Collision2D.h>

#include <glm/glm.hpp>

#include <array>
#include <vector>

// Shapes that turn and what they touch in 2D (#510): contact points for the solver, and the overlaps and rays
// of tilted shapes. Internal to mge_physics: not installed.
namespace mge {

    // A convex polygon with round corners, in the world. A circle is one point and a capsule two.
    struct Hull2D {
        std::array<glm::vec2, ConvexPolygon2D::kMaxPoints>
            points{}; // Their outward side is right of each edge
        std::uint32_t count = 0;
        float radius = 0.0f;
        glm::vec2 center{0.0f}; // Of mass

        static Hull2D of(const Shape2D& shape);
        const glm::vec2& next(std::uint32_t i) const { return points[i + 1 < count ? i + 1 : 0]; }
        glm::vec2 normal(std::uint32_t edge) const;
        Rect2 bounds() const;
    };

    // Of a shape with mass 1 and the same density everywhere, around its center of mass
    float unitInertia(const Hull2D& hull);

    // Up to two points where shapes touch, or will soon: `separation` is negative if they overlap
    struct Manifold2D {
        struct Point {
            glm::vec2 position{0.0f}; // Between the two surfaces
            float separation = 0.0f;
        };
        glm::vec2 normal{0.0f}; // From A to B
        std::array<Point, 2> points{};
        std::uint32_t count = 0;
    };

    // Shapes farther than `margin` have none. `slop`: overlaps that mean nothing.
    Manifold2D collideHulls(const Hull2D& a, const Hull2D& b, float margin, float slop);

    // A piece of the outline of solid ground, with the outside on the side of `normal`. What comes from
    // behind doesn't touch it. The neighbours are there so that a shape that slides from one to the next
    // doesn't trip.
    struct GroundEdge {
        glm::vec2 from{0.0f};
        glm::vec2 to{0.0f};
        glm::vec2 normal{0.0f};
        glm::vec2 normalBefore{0.0f}; // Of the piece that ends in `from`
        glm::vec2 normalAfter{0.0f};
        bool cornerBefore = true; // It turns away there. If not, nothing can touch the end.
        bool cornerAfter = true;
        bool oneWay = false;

        // One that stands alone
        static GroundEdge alone(const glm::vec2& from, const glm::vec2& to, bool oneWay);
    };

    // The normal goes from the ground to the body
    Manifold2D collideGround(const GroundEdge& ground, const Hull2D& body, float margin, float slop);

    // How far the body is above the ground
    float heightOver(const GroundEdge& ground, const Hull2D& body);

    // Outline of the tiles that touch `area`. Slopes are solid below their surface.
    void findGround(const TileCollisionMap& tiles, const Rect2& area, std::vector<GroundEdge>& edges);

    bool overlapHulls(const Hull2D& a, const Hull2D& b, Contact2D* contact);
    std::optional<float> raycastHull(const Hull2D& hull, const glm::vec2& origin, const glm::vec2& direction,
                                     float maxDistance, glm::vec2* normal);

} // namespace mge

#pragma once

#include <mge/core/ecs/Entity.h>
#include <mge/physics/TileCollision2D.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <utility>
#include <vector>

// 2D shape colliders (#217, #510), headless: boxes, circles, capsules and convex polygons, straight or
// turned, with layers/masks, triggers, raycasts and overlap queries, plus kinematic box movement against
// tiles and solid boxes (moving platforms). Same conventions as TileCollision2D: world units, y down.
namespace mge {

    class Registry;

    enum class Shape2DType : std::uint8_t {
        Box,
        Circle,
        Capsule,
        Polygon
    };

    // Convex, of 3 to 8 corners, in the order in which hull() leaves them
    struct ConvexPolygon2D {
        static constexpr std::size_t kMaxPoints = 8;
        std::array<glm::vec2, kMaxPoints> points{};
        std::uint32_t count = 0;

        // The smallest convex polygon around the points, in any order. Not valid() if it has no area or more
        // than 8 corners.
        static ConvexPolygon2D hull(const std::vector<glm::vec2>& points);
        bool valid() const { return count >= 3 && count <= kMaxPoints; }
    };

    // A shape placed in the world. Capsule = segment from centre − (0, halfSegment) to centre + (0,
    // halfSegment), inflated by radius. All of them turn by `angle` around the centre.
    struct Shape2D {
        Shape2DType type = Shape2DType::Box;
        glm::vec2 center{0.0f};
        glm::vec2 halfExtents{0.5f}; // Box
        float radius = 0.5f;         // Circle, Capsule
        float halfSegment = 0.0f;    // Capsule
        float angle = 0.0f;          // Radians, clockwise on screen
        ConvexPolygon2D corners{};   // Polygon, relative to the centre

        static Shape2D box(const Rect2& r) {
            return {Shape2DType::Box, r.center(), r.size() * 0.5f, 0.0f, 0.0f};
        }
        static Shape2D circle(const glm::vec2& c, float r) {
            return {Shape2DType::Circle, c, glm::vec2(r), r, 0.0f};
        }
        // Vertical capsule of total height `height` centred on c
        static Shape2D capsule(const glm::vec2& c, float r, float height) {
            return {Shape2DType::Capsule, c, glm::vec2(r, height * 0.5f), r,
                    std::max(height * 0.5f - r, 0.0f)};
        }
        static Shape2D polygon(const glm::vec2& c, const ConvexPolygon2D& corners) {
            Shape2D s;
            s.type = Shape2DType::Polygon;
            s.center = c;
            s.corners = corners;
            return s;
        }
        // Around its own centre
        Shape2D turned(float radians) const {
            Shape2D s = *this;
            s.angle += radians;
            return s;
        }
        Rect2 bounds() const;
    };

    struct Contact2D {
        glm::vec2 normal{0.0f, -1.0f}; // From a towards b
        float depth = 0.0f;            // Penetration along the normal
    };

    // Overlap test; on overlap, `contact` (optional) receives the normal from a to b and the depth.
    bool overlaps(const Shape2D& a, const Shape2D& b, Contact2D* contact = nullptr);

    // Ray against one shape: distance along the normalised direction, or nullopt. Rays starting inside hit at
    // 0.
    std::optional<float> raycastShape(const Shape2D& shape, const glm::vec2& origin,
                                      const glm::vec2& direction, float maxDistance,
                                      glm::vec2* normal = nullptr);

    // Collider component (attach with a Transform; the collider sits at Transform::position.xy + offset)
    struct Collider2D {
        Shape2DType shape = Shape2DType::Box;
        glm::vec2 offset{0.0f};
        glm::vec2 halfExtents{0.5f};      // Box
        float radius = 0.5f;              // Circle, Capsule
        float height = 1.0f;              // Capsule (total)
        std::uint32_t layer = 1u;         // Layers this collider is on
        std::uint32_t mask = 0xFFFFFFFFu; // Layers it interacts with (triggers and queries test both ways)
        bool isTrigger = false;           // Never blocks; reports Enter/Stay/Exit
        bool oneWay = false;              // Box only: blocks movers from above only (platforms)
        bool enabled = true;
        // Turns with Transform::rotation (around z), and physics turns it. Otherwise it stays straight
        // whatever the Transform says. `offset` turns with it.
        bool rotates = false;
        ConvexPolygon2D corners{}; // Polygon, relative to the offset

        static Collider2D box(const glm::vec2& halfExtents, bool trigger = false) {
            Collider2D c;
            c.halfExtents = halfExtents;
            c.isTrigger = trigger;
            return c;
        }
        static Collider2D circle(float radius, bool trigger = false) {
            Collider2D c;
            c.shape = Shape2DType::Circle;
            c.radius = radius;
            c.isTrigger = trigger;
            return c;
        }
        static Collider2D capsule(float radius, float height, bool trigger = false) {
            Collider2D c;
            c.shape = Shape2DType::Capsule;
            c.radius = radius;
            c.height = height;
            c.isTrigger = trigger;
            return c;
        }
        // Convex hull of the points; see ConvexPolygon2D::hull
        static Collider2D polygon(const std::vector<glm::vec2>& points, bool trigger = false) {
            Collider2D c;
            c.shape = Shape2DType::Polygon;
            c.corners = ConvexPolygon2D::hull(points);
            c.isTrigger = trigger;
            return c;
        }
        // The same one with `rotates`: Collider2D::box({0.5f, 0.5f}).rotating()
        Collider2D rotating() const {
            Collider2D c = *this;
            c.rotates = true;
            return c;
        }
        // `angle` only counts if it rotates
        Shape2D at(const glm::vec2& position, float angle = 0.0f) const;
    };

    enum class TriggerEvent2DType : std::uint8_t {
        Enter,
        Stay,
        Exit
    };

    struct TriggerEvent2D {
        TriggerEvent2DType type = TriggerEvent2DType::Enter;
        Entity trigger = kNullEntity; // The trigger collider
        Entity other = kNullEntity;   // What entered it (may be another trigger)
    };

    struct RaycastHit2D {
        Entity entity = kNullEntity; // Null when a tile was hit
        float distance = 0.0f;
        glm::vec2 point{0.0f};
        glm::vec2 normal{0.0f};
        bool hitTile = false;
        glm::ivec2 tile{0};
    };

    // Colliders by entity. Deterministic: everything iterates in (index, generation) order. Queries test
    // every collider (no broadphase): fine for hundreds of colliders.
    class CollisionWorld2D {
    public:
        // Adds or moves a collider. displacement(entity) = position − previous position (moving platforms
        // carry what stands on them by that much).
        void upsert(Entity entity, const Collider2D& collider, const glm::vec2& position, float angle = 0.0f);
        // Moves a collider without changing its displacement() (corrections within the same step)
        void move(Entity entity, const glm::vec2& position);
        void remove(Entity entity);
        void clear();
        std::size_t size() const { return m_entries.size(); }
        bool contains(Entity entity) const;
        // All entities with Transform + Collider2D (position = Transform::position.xy, and the angle of its
        // rotation around z for those that rotate); removes the others
        void syncFromRegistry(Registry& registry);

        std::optional<Shape2D> shape(Entity entity) const;
        const Collider2D* collider(Entity entity) const;
        glm::vec2 displacement(Entity entity) const;

        struct Placed {
            Entity entity = kNullEntity;
            Collider2D collider;
            glm::vec2 position{0.0f};
            glm::vec2 previous{0.0f};
            float angle = 0.0f; // Radians
            float previousAngle = 0.0f;
        };
        // Every collider, in order: fn(const Placed&)
        template <typename Fn> void each(Fn&& fn) const {
            for (const auto& entry : m_entries) fn(entry.second);
        }

        // Enter/Stay/Exit since the previous call, for every trigger and every collider its mask accepts
        const std::vector<TriggerEvent2D>& stepTriggers();
        const std::vector<TriggerEvent2D>& triggerEvents() const { return m_events; }

        std::optional<RaycastHit2D> raycast(const glm::vec2& origin, const glm::vec2& direction,
                                            float maxDistance, std::uint32_t mask = 0xFFFFFFFFu,
                                            bool includeTriggers = false, Entity ignore = kNullEntity) const;
        void overlap(const Shape2D& shape, std::vector<Entity>& out, std::uint32_t mask = 0xFFFFFFFFu,
                     bool includeTriggers = true, Entity ignore = kNullEntity) const;

        // Solid boxes (non-trigger, enabled, layer in mask) whose bounds intersect `area`, for movers. Not
        // those that are tilted by more than about 3°.
        struct SolidBox {
            Entity entity;
            Rect2 box;
            bool oneWay = false;
        };
        void solidBoxes(const Rect2& area, std::uint32_t mask, Entity ignore,
                        std::vector<SolidBox>& out) const;

    private:
        static std::uint64_t key(Entity e) { return (std::uint64_t(e.index) << 32) | e.generation; }

        std::map<std::uint64_t, Placed> m_entries;
        // (trigger, other) touching now, sorted
        std::vector<std::pair<std::uint64_t, std::uint64_t>> m_touching;
        std::vector<TriggerEvent2D> m_events;
    };

    // What a mover collides with: tiles and/or the solid boxes of a collision world
    struct Collision2DScene {
        const TileCollisionMap* tiles = nullptr;
        const CollisionWorld2D* colliders = nullptr;
        std::uint32_t mask = 0xFFFFFFFFu; // Collider layers that block
        Entity ignore = kNullEntity;      // The mover's own collider
    };

    // moveBox2D against tiles and solid box colliders (other shapes and tilted boxes don't block movers).
    // One-way boxes block from above only. `MoveResult2D::groundEntity` is the collider stood on (kNullEntity
    // on tiles). Colliders the box already overlaps don't block (it can move out).
    MoveResult2D moveBox2D(const Rect2& box, const glm::vec2& delta, const Collision2DScene& scene,
                           const MoveOptions2D& options = {});

    // First hit among tiles and colliders
    std::optional<RaycastHit2D> raycast2D(const Collision2DScene& scene, const glm::vec2& origin,
                                          const glm::vec2& direction, float maxDistance,
                                          bool includeTriggers = false);

} // namespace mge

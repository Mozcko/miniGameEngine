#include <examples/golden_drop/GoldenDrop.h>

#include <mge/core/ecs/Transform.h>

#include <algorithm>
#include <cmath>

namespace golden_drop {

    using mge::Collider2D;
    using mge::Entity;
    using mge::RigidBody2D;
    using mge::Transform;

    namespace {
        constexpr float kPi = 3.14159265f;
        constexpr float kBallRadius = 0.4f;
        constexpr float kRopeReach = 0.25f; // How close to a rope a click has to be
        constexpr float kRestTime = 1.0f;

        float areaOf(const Collider2D& collider) {
            switch (collider.shape) {
            case mge::Shape2DType::Box: return 4.0f * collider.halfExtents.x * collider.halfExtents.y;
            case mge::Shape2DType::Circle: return kPi * collider.radius * collider.radius;
            case mge::Shape2DType::Capsule:
                return kPi * collider.radius * collider.radius +
                       2.0f * collider.radius * (collider.height - 2.0f * collider.radius);
            case mge::Shape2DType::Polygon: break;
            }
            float twice = 0.0f;
            for (std::uint32_t i = 0; i < collider.corners.count; ++i) {
                const glm::vec2& a = collider.corners.points[i];
                const glm::vec2& b = collider.corners.points[(i + 1) % collider.corners.count];
                twice += a.x * b.y - a.y * b.x;
            }
            return std::abs(twice) * 0.5f;
        }

        float angleOf(const Transform& transform) {
            return 2.0f * std::atan2(transform.rotation.z, transform.rotation.w);
        }

        float distanceToSegment(const glm::vec2& p, const glm::vec2& a, const glm::vec2& b) {
            const glm::vec2 along = b - a;
            const float t =
                std::clamp(glm::dot(p - a, along) / std::max(glm::dot(along, along), 1e-6f), 0.0f, 1.0f);
            return glm::length(p - a - along * t);
        }
    } // namespace

    Puzzle::Puzzle(int level) {
        m_physics.settings.gravity = {0.0f, 12.0f};
        m_ground.shape = [](const glm::ivec2& tile) {
            return tile.y >= static_cast<int>(kGroundLevel) ? mge::TileShape::solid()
                                                            : mge::TileShape::empty();
        };

        const Collider2D ball = Collider2D::circle(kBallRadius);
        const Collider2D crate = Collider2D::box({0.5f, 0.5f});
        switch (level) {
        case 0:
            m_hint = "Click on the wood to take it away";
            makePad({10.0f, 9.0f}, 2.0f);
            drop(Material::Wood, crate, {10.0f, 8.25f});
            drop(Material::Wood, Collider2D::box({1.4f, 0.15f}), {10.0f, 7.6f});
            drop(Material::Wood, crate, {9.2f, 6.95f});
            drop(Material::Wood, crate, {10.8f, 6.95f});
            drop(Material::Wood, Collider2D::box({1.4f, 0.15f}), {10.0f, 6.3f});
            m_ball = drop(Material::Gold, ball, {10.0f, 5.75f});
            break;
        case 1: {
            m_hint = "What holds the ball?";
            makePad({15.0f, 9.0f}, 1.8f);
            constexpr float kSlope = 0.35f;
            const glm::vec2 along(std::cos(kSlope), std::sin(kSlope));
            const glm::vec2 up(along.y, -along.x);
            const glm::vec2 middle(7.5f, 5.5f);
            place(Material::Iron, Collider2D::box({5.0f, 0.2f}), middle, kSlope);
            place(Material::Wood, Collider2D::polygon({{-0.4f, -0.4f}, {-0.4f, 0.4f}, {0.4f, 0.4f}}),
                  middle - along * 2.0f + up * 0.6f, kSlope);
            m_ball = drop(Material::Gold, ball, middle - along * 3.0f + up * 0.61f);
            // In the way: these have to go first
            drop(Material::Wood, Collider2D::box({0.3f, 0.9f}), {13.6f, 7.85f});
            drop(Material::Wood, Collider2D::box({1.0f, 0.2f}), {13.6f, 6.75f});
            break;
        }
        case 2: {
            m_hint = "Cut the ropes, the second one in time";
            makePad({15.5f, 9.0f}, 1.6f);
            m_ball = drop(Material::Gold, ball, {4.0f, 4.0f});
            hang(m_ball, {8.5f, 1.0f});
            hang(m_ball, {1.0f, 2.0f});
            break;
        }
        default: {
            m_hint = "The heavy one lifts the light one";
            const Entity foot =
                place(Material::Iron, Collider2D::polygon({{0.0f, -0.9f}, {0.8f, 0.8f}, {-0.8f, 0.8f}}),
                      {9.0f, 10.2f});
            const Entity plank = drop(Material::Iron, Collider2D::box({4.0f, 0.12f}), {9.0f, 9.3f}, 0.5f);
            mge::RevoluteJoint2DDesc pivot;
            pivot.anchor = {9.0f, 9.3f};
            pivot.minAngle = -0.35f;
            pivot.maxAngle = 0.35f;
            m_physics.addRevoluteJoint(m_registry, plank, foot, pivot);
            // Holds the light end
            place(Material::Iron, Collider2D::box({0.25f, 0.78f}), {5.6f, 10.2f});
            m_ball = drop(Material::Gold, ball, {5.6f, 8.78f});
            const Entity weight = drop(Material::Iron, Collider2D::box({0.6f, 0.6f}), {12.2f, 3.5f}, 5.0f);
            hang(weight, {12.2f, 1.0f});
            // The ball goes up through the pad
            makePad({5.6f, 5.0f}, 1.8f);
            break;
        }
        }
    }

    Entity Puzzle::place(Material material, const Collider2D& collider, const glm::vec2& position,
                         float angle) {
        const Entity entity = m_registry.create();
        Transform& transform = m_registry.add<Transform>(entity);
        transform.position = glm::vec3(position, 0.0f);
        transform.rotation = glm::angleAxis(angle, glm::vec3(0.0f, 0.0f, 1.0f));
        m_registry.add<Collider2D>(entity, collider.rotating());
        m_pieces.push_back({entity, material});
        return entity;
    }

    Entity Puzzle::drop(Material material, const Collider2D& collider, const glm::vec2& position,
                        float density) {
        const Entity entity = place(material, collider, position);
        RigidBody2D& body = m_registry.add<RigidBody2D>(entity);
        body.mass = areaOf(collider) * density;
        body.friction = 0.6f;
        body.angularDamping = 0.5f;
        body.previousPosition = position;
        return entity;
    }

    void Puzzle::hang(Entity load, const glm::vec2& top) {
        mge::DistanceJoint2DDesc rope;
        rope.anchorA = glm::vec2(m_registry.get<Transform>(load).position);
        rope.anchorB = top;
        rope.minDistance = 0.0f; // It pulls, but doesn't push
        const mge::JointId joint = m_physics.addDistanceJoint(m_registry, load, mge::kNullEntity, rope);
        m_ropes.push_back({joint, load, top, glm::length(rope.anchorA - top)});
    }

    void Puzzle::makePad(const glm::vec2& position, float halfWidth) {
        Collider2D floor = Collider2D::box({halfWidth, 0.25f});
        floor.oneWay = true;
        place(Material::Iron, floor, position);
        for (const float side : {-1.0f, 1.0f}) {
            place(Material::Iron, Collider2D::box({0.1f, 0.4f}),
                  position + glm::vec2(side * (halfWidth + 0.1f), -0.15f));
        }
        m_pad = {position - glm::vec2(halfWidth, 0.25f), position + glm::vec2(halfWidth, 0.25f)};
    }

    Pose Puzzle::pose(Entity entity, float alpha) {
        const Transform& transform = m_registry.get<Transform>(entity);
        Pose pose{glm::vec2(transform.position), angleOf(transform)};
        if (const RigidBody2D* body = m_registry.tryGet<RigidBody2D>(entity)) {
            const float turn = pose.angle - body->previousAngle;
            pose.position = glm::mix(body->previousPosition, pose.position, alpha);
            pose.angle -= (turn - 2.0f * kPi * std::round(turn / (2.0f * kPi))) * (1.0f - alpha);
        }
        return pose;
    }

    bool Puzzle::click(const glm::vec2& point) {
        if (m_state != State::Playing) {
            return false;
        }
        const auto rope = std::find_if(m_ropes.begin(), m_ropes.end(), [&](const Rope& r) {
            return distanceToSegment(point, r.top, pose(r.load).position) < kRopeReach;
        });
        if (rope != m_ropes.end()) {
            m_physics.removeJoint(rope->joint);
            m_ropes.erase(rope);
            ++m_clicks;
            return true;
        }
        std::vector<Entity> hits;
        m_colliders.syncFromRegistry(m_registry);
        m_colliders.overlap(mge::Shape2D::circle(point, 0.05f), hits);
        const auto piece = std::find_if(m_pieces.begin(), m_pieces.end(), [&](const Piece& p) {
            return p.material == Material::Wood &&
                   std::find(hits.begin(), hits.end(), p.entity) != hits.end();
        });
        if (piece == m_pieces.end()) {
            return false;
        }
        m_registry.destroy(piece->entity);
        m_pieces.erase(piece);
        ++m_clicks;
        return true;
    }

    void Puzzle::step(float dt) {
        m_colliders.syncFromRegistry(m_registry);
        m_physics.step(m_registry, m_colliders, &m_ground, dt);
        if (m_state != State::Playing) {
            return;
        }
        const glm::vec2 position = ball();
        if (position.y > kGroundLevel - kBallRadius - 0.03f) {
            m_state = State::Lost;
            return;
        }
        const bool onPad = position.x > m_pad.min.x && position.x < m_pad.max.x &&
                           std::abs(position.y + kBallRadius - m_pad.min.y) < 0.05f;
        const bool still = glm::length(m_registry.get<RigidBody2D>(m_ball).velocity) < 0.3f;
        m_restTime = onPad && still ? m_restTime + dt : 0.0f;
        if (m_restTime >= kRestTime) {
            m_state = State::Won;
        }
    }

} // namespace golden_drop

#pragma once

#include <mge/core/ecs/Registry.h>
#include <mge/physics/PhysicsWorld2D.h>

#include <glm/glm.hpp>

#include <vector>

// The rules of a physics puzzle (#510), headless: take away wood and cut ropes until the golden ball comes to
// rest on the green pad. If it touches the ground, it is lost. One unit is a metre and y goes down.
namespace golden_drop {

    constexpr glm::vec2 kField{20.0f, 12.0f};
    constexpr float kGroundLevel = 11.0f;
    constexpr int kLevelCount = 4;

    enum class Material {
        Wood, // A click removes it
        Iron,
        Gold // The ball
    };

    struct Piece {
        mge::Entity entity;
        Material material = Material::Wood;
    };

    // Something hangs from it. A click cuts it.
    struct Rope {
        mge::JointId joint;
        mge::Entity load;
        glm::vec2 top{0.0f};
        float length = 0.0f;
    };

    enum class State {
        Playing,
        Won,
        Lost
    };

    // Where to draw something: `alpha` goes from the last step (0) to the current one (1)
    struct Pose {
        glm::vec2 position{0.0f};
        float angle = 0.0f;
    };

    class Puzzle {
    public:
        explicit Puzzle(int level);

        // Whether there was something there to remove or cut
        bool click(const glm::vec2& point);
        void step(float dt);

        State state() const { return m_state; }
        int clicks() const { return m_clicks; }
        const char* hint() const { return m_hint; }

        const std::vector<Piece>& pieces() const { return m_pieces; }
        const std::vector<Rope>& ropes() const { return m_ropes; }
        const mge::Rect2& pad() const { return m_pad; }
        const mge::Collider2D& shape(mge::Entity entity) { return m_registry.get<mge::Collider2D>(entity); }
        Pose pose(mge::Entity entity, float alpha = 1.0f);
        glm::vec2 ball() { return pose(m_ball).position; }

    private:
        mge::Entity place(Material material, const mge::Collider2D& collider, const glm::vec2& position,
                          float angle = 0.0f);
        // Density is 1 kg per m²
        mge::Entity drop(Material material, const mge::Collider2D& collider, const glm::vec2& position,
                         float density = 1.0f);
        void hang(mge::Entity load, const glm::vec2& top);
        // The green pad, with an edge at each side so that the ball stays
        void makePad(const glm::vec2& position, float halfWidth);

        mge::Registry m_registry;
        mge::CollisionWorld2D m_colliders;
        mge::PhysicsWorld2D m_physics;
        mge::TileCollisionMap m_ground;

        std::vector<Piece> m_pieces;
        std::vector<Rope> m_ropes;
        mge::Rect2 m_pad;
        mge::Entity m_ball;
        State m_state = State::Playing;
        const char* m_hint = "";
        int m_clicks = 0;
        float m_restTime = 0.0f; // Of the ball on the pad
    };

} // namespace golden_drop

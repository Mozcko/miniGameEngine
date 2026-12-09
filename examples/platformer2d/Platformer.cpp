#include <examples/platformer2d/Platformer.h>

#include <algorithm>
#include <cmath>

namespace platformer {

    namespace {
        bool overlaps(const glm::vec2& aPos, const glm::vec2& aSize, const glm::vec2& bPos,
                      const glm::vec2& bSize) {
            return aPos.x < bPos.x + bSize.x && bPos.x < aPos.x + aSize.x && aPos.y < bPos.y + bSize.y &&
                   bPos.y < aPos.y + aSize.y;
        }

        mge::KinematicSettings2D playerSettings() {
            mge::KinematicSettings2D s;
            s.size = Platformer::kPlayerSize;
            s.runSpeed = Platformer::kRunSpeed;
            s.jumpSpeed = Platformer::kJumpSpeed;
            s.gravity = Platformer::kGravity;
            s.maxFallSpeed = Platformer::kMaxFallSpeed;
            s.jumpCutMultiplier = 1.0f; // Fixed jump height, as before the port
            return s;
        }
    }

    Platformer::Platformer(Level level)
        : m_level(std::move(level)), m_body(playerSettings()), m_collected(m_level.items.size(), false) {
        // Enemies drop down to the ground or water (in the file they sit on the items row)
        for (glm::ivec2& enemy : m_level.enemies)
            while (enemy.y + 1 < m_level.height && m_level.at(enemy.x, enemy.y + 1) == Tile::Empty) enemy.y++;
        respawn();
    }

    mge::TileCollisionMap Platformer::collision() const {
        mge::TileCollisionMap map;
        map.shape = [level = &m_level](const glm::ivec2& t) {
            return t.x < 0 || level->solid(t.x, t.y) ? mge::TileShape::solid() : mge::TileShape::empty();
        };
        return map;
    }

    void Platformer::respawn() {
        // Standing at the bottom of the spawn cell, centered
        const glm::vec2 cell(m_level.spawn);
        m_body.teleport({cell.x + (1.0f - kPlayerSize.x) * 0.5f, cell.y + 1.0f - kPlayerSize.y});
    }

    StepEvents Platformer::step(const PlayerInput& input, float dt) {
        StepEvents events;
        mge::KinematicInput2D move;
        move.move = input.move;
        move.jump = input.jump;
        events.jumped = m_body.step(move, collision(), dt).jumped;
        const glm::vec2 position = m_body.position();

        for (std::size_t i = 0; i < m_level.items.size(); i++) {
            if (m_collected[i]) continue;
            if (overlaps(position, kPlayerSize, glm::vec2(m_level.items[i].cell), glm::vec2(1.0f))) {
                m_collected[i] = true;
                m_coins++;
                events.coins++;
            }
        }
        // Are the player's feet in water?
        const glm::vec2 feet = position + glm::vec2(kPlayerSize.x * 0.5f, kPlayerSize.y - 0.1f);
        const bool inWater = m_level.at(int(std::floor(feet.x)), int(std::floor(feet.y))) == Tile::Water;
        bool hitEnemy = false;
        for (const glm::ivec2& enemy : m_level.enemies)
            hitEnemy = hitEnemy || overlaps(position, kPlayerSize, glm::vec2(enemy) + glm::vec2(0.15f, 0.3f),
                                            glm::vec2(0.7f, 0.7f));
        if (hitEnemy || inWater || position.y > float(m_level.height) + 2.0f) {
            events.died = true;
            m_deaths++;
            respawn();
        }
        if (position.x + kPlayerSize.x >= float(m_level.width)) events.finished = true;
        return events;
    }
}

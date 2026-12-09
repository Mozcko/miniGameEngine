#include <examples/breakout/BreakoutLogic.h>

#include <algorithm>
#include <cmath>

namespace breakout {
    namespace {
        // Closest point of the box to the circle centre; overlap when closer than the radius
        bool circleOverlapsBox(const glm::vec2& centre, float radius, const Box& box, glm::vec2& normal) {
            const glm::vec2 closest = glm::clamp(centre, box.min, box.max);
            const glm::vec2 offset = centre - closest;
            const float distSq = glm::dot(offset, offset);
            if (distSq >= radius * radius) return false;
            if (distSq > 1e-8f) {
                // Corner or edge hit: push out along the offset, snapped to the dominant axis so the
                // bounce stays a clean reflection
                normal = std::abs(offset.x) > std::abs(offset.y)
                             ? glm::vec2(offset.x > 0.0f ? 1.0f : -1.0f, 0.0f)
                             : glm::vec2(0.0f, offset.y > 0.0f ? 1.0f : -1.0f);
                return true;
            }
            // Centre inside the box (should not happen with sub-steps): leave by the shallowest side
            const float left = centre.x - box.min.x;
            const float right = box.max.x - centre.x;
            const float top = centre.y - box.min.y;
            const float bottom = box.max.y - centre.y;
            const float least = std::min({left, right, top, bottom});
            if (least == left)
                normal = {-1.0f, 0.0f};
            else if (least == right)
                normal = {1.0f, 0.0f};
            else if (least == top)
                normal = {0.0f, -1.0f};
            else
                normal = {0.0f, 1.0f};
            return true;
        }

        // Moves the centre out of the box along the normal
        glm::vec2 pushOut(const glm::vec2& centre, float radius, const Box& box, const glm::vec2& normal) {
            glm::vec2 p = centre;
            if (normal.x > 0.0f) p.x = box.max.x + radius;
            if (normal.x < 0.0f) p.x = box.min.x - radius;
            if (normal.y > 0.0f) p.y = box.max.y + radius;
            if (normal.y < 0.0f) p.y = box.min.y - radius;
            return p;
        }
    }

    int brickPoints(int row) {
        return (kBrickRows - row) * 10;
    }

    Breakout::Breakout() {
        reset();
    }

    void Breakout::reset() {
        m_bricks.clear();
        const float totalWidth = kBrickColumns * kBrickWidth + (kBrickColumns - 1) * kBrickGap;
        const float left = (kFieldWidth - totalWidth) * 0.5f;
        for (int row = 0; row < kBrickRows; row++) {
            for (int col = 0; col < kBrickColumns; col++) {
                Brick brick;
                brick.box.min = {left + col * (kBrickWidth + kBrickGap),
                                 kBrickTop + row * (kBrickHeight + kBrickGap)};
                brick.box.max = brick.box.min + glm::vec2(kBrickWidth, kBrickHeight);
                brick.row = row;
                brick.hits = row == 0 ? 2 : 1;
                m_bricks.push_back(brick);
            }
        }
        m_score = 0;
        m_lives = kStartLives;
        m_paused = false;
        m_paddleX = kFieldWidth * 0.5f;
        serve();
    }

    void Breakout::serve() {
        m_state = GameState::Serving;
        m_speed = kBallStartSpeed;
        m_ballVel = {0.0f, 0.0f};
        m_ballPos = {m_paddleX, kPaddleY - kBallRadius - 1.0f};
    }

    Box Breakout::paddleBox() const {
        return {{m_paddleX - kPaddleWidth * 0.5f, kPaddleY},
                {m_paddleX + kPaddleWidth * 0.5f, kPaddleY + kPaddleHeight}};
    }

    void Breakout::setBall(const glm::vec2& position, const glm::vec2& velocity) {
        m_ballPos = position;
        m_ballVel = velocity;
        m_speed = glm::length(velocity);
        m_state = GameState::Playing;
    }

    StepEvents Breakout::step(const Input& input, float dt) {
        StepEvents events;
        if (input.restart) {
            reset();
            return events;
        }
        if (m_state == GameState::Won || m_state == GameState::Lost) return events;
        if (input.pause) m_paused = !m_paused;
        if (m_paused || dt <= 0.0f) return events;

        const float half = kPaddleWidth * 0.5f;
        m_paddleX = std::clamp(m_paddleX + std::clamp(input.move, -1.0f, 1.0f) * kPaddleSpeed * dt, half,
                               kFieldWidth - half);

        if (m_state == GameState::Serving) {
            m_ballPos = {m_paddleX, kPaddleY - kBallRadius - 1.0f};
            if (input.launch) {
                // Slightly off vertical so the first bounce is not a straight loop
                const float angle = 0.3f;
                m_ballVel = m_speed * glm::vec2(std::sin(angle), -std::cos(angle));
                m_state = GameState::Playing;
            }
            return events;
        }

        moveBall(dt, events);
        if (m_bricks.empty()) {
            m_state = GameState::Won;
            events.won = true;
        }
        return events;
    }

    void Breakout::moveBall(float dt, StepEvents& events) {
        // Sub-steps no longer than half the radius: the ball can never skip over a brick or the paddle
        const float distance = glm::length(m_ballVel) * dt;
        const int steps = std::max(1, static_cast<int>(std::ceil(distance / (kBallRadius * 0.5f))));
        const float subDt = dt / static_cast<float>(steps);

        for (int i = 0; i < steps; i++) {
            m_ballPos += m_ballVel * subDt;

            // Walls (left, right, top)
            if (m_ballPos.x - kBallRadius < 0.0f && m_ballVel.x < 0.0f) {
                m_ballPos.x = kBallRadius;
                m_ballVel.x = -m_ballVel.x;
                events.wallBounces++;
            } else if (m_ballPos.x + kBallRadius > kFieldWidth && m_ballVel.x > 0.0f) {
                m_ballPos.x = kFieldWidth - kBallRadius;
                m_ballVel.x = -m_ballVel.x;
                events.wallBounces++;
            }
            if (m_ballPos.y - kBallRadius < 0.0f && m_ballVel.y < 0.0f) {
                m_ballPos.y = kBallRadius;
                m_ballVel.y = -m_ballVel.y;
                events.wallBounces++;
            }

            // Paddle: the bounce angle depends on where the ball lands, not on the incoming angle
            glm::vec2 normal{0.0f};
            const Box paddle = paddleBox();
            if (m_ballVel.y > 0.0f && circleOverlapsBox(m_ballPos, kBallRadius, paddle, normal)) {
                const float offset =
                    std::clamp((m_ballPos.x - m_paddleX) / (kPaddleWidth * 0.5f), -1.0f, 1.0f);
                const float angle = offset * kMaxBounceAngle;
                m_ballVel = m_speed * glm::vec2(std::sin(angle), -std::cos(angle));
                m_ballPos.y = paddle.min.y - kBallRadius;
                events.paddleBounce = true;
            }

            // Bricks: at most one per sub-step (the first in row-major order, deterministic)
            for (std::size_t b = 0; b < m_bricks.size(); b++) {
                Brick& brick = m_bricks[b];
                if (!circleOverlapsBox(m_ballPos, kBallRadius, brick.box, normal)) continue;
                m_ballPos = pushOut(m_ballPos, kBallRadius, brick.box, normal);
                if (normal.x != 0.0f && m_ballVel.x * normal.x < 0.0f) m_ballVel.x = -m_ballVel.x;
                if (normal.y != 0.0f && m_ballVel.y * normal.y < 0.0f) m_ballVel.y = -m_ballVel.y;
                events.bricksHit++;
                if (--brick.hits <= 0) {
                    m_score += brickPoints(brick.row);
                    events.bricksBroken++;
                    m_bricks.erase(m_bricks.begin() + static_cast<std::ptrdiff_t>(b));
                    m_speed = std::min(m_speed + kBallSpeedUp, kBallMaxSpeed);
                    m_ballVel = glm::normalize(m_ballVel) * m_speed;
                }
                break;
            }

            // Fell below the paddle
            if (m_ballPos.y - kBallRadius > kFieldHeight) {
                events.lifeLost = true;
                if (--m_lives <= 0) {
                    m_state = GameState::Lost;
                    events.lost = true;
                    m_ballVel = {0.0f, 0.0f};
                } else {
                    serve();
                }
                return;
            }
        }
    }

    Input autopilot(const Breakout& game) {
        Input input;
        input.launch = game.state() == GameState::Serving;
        // Hit the ball off centre by an amount that changes with every broken brick, so the bounce
        // angle varies and the ball cannot settle into a loop that misses the remaining bricks
        const int phase = (game.bricksLeft() * 7 + game.score()) % 9 - 4; // -4..4
        const float target = game.ballPosition().x - static_cast<float>(phase) * kPaddleWidth * 0.09f;
        const float error = target - game.paddleX();
        input.move = std::clamp(error / 8.0f, -1.0f, 1.0f);
        return input;
    }
}

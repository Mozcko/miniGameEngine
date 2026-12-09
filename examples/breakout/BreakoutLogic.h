#pragma once
// Breakout rules (#234): headless and deterministic, no SDL/GPU. Coordinates are logical pixels with the
// origin at the top-left of the field and y pointing down. Step it on the fixed tick with an Input.
#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace breakout {
    inline constexpr float kFieldWidth = 480.0f;
    inline constexpr float kFieldHeight = 360.0f;
    inline constexpr int kBrickColumns = 10;
    inline constexpr int kBrickRows = 6;
    inline constexpr float kBrickWidth = 44.0f;
    inline constexpr float kBrickHeight = 14.0f;
    inline constexpr float kBrickGap = 4.0f;
    inline constexpr float kBrickTop = 40.0f;
    inline constexpr float kPaddleWidth = 64.0f;
    inline constexpr float kPaddleHeight = 8.0f;
    inline constexpr float kPaddleY = 336.0f; // Top edge
    inline constexpr float kPaddleSpeed = 360.0f;
    inline constexpr float kBallRadius = 4.0f;
    inline constexpr float kBallStartSpeed = 240.0f;
    inline constexpr float kBallMaxSpeed = 420.0f;
    inline constexpr float kBallSpeedUp = 4.0f;     // Added per broken brick
    inline constexpr float kMaxBounceAngle = 1.05f; // Radians from vertical at the paddle edge (~60 deg)
    inline constexpr int kStartLives = 3;

    struct Box {
        glm::vec2 min{0.0f};
        glm::vec2 max{0.0f};
        glm::vec2 size() const { return max - min; }
    };

    struct Brick {
        Box box;
        int row = 0;
        int hits = 1; // Hits left; the top row needs two
    };

    enum class GameState {
        Serving,
        Playing,
        Won,
        Lost
    };

    struct Input {
        float move = 0.0f; // -1 left .. +1 right
        bool launch = false;
        bool restart = false;
        bool pause = false; // Toggles
    };

    // What happened during one step (for sounds and effects)
    struct StepEvents {
        int wallBounces = 0;
        bool paddleBounce = false;
        int bricksHit = 0;
        int bricksBroken = 0;
        bool lifeLost = false;
        bool won = false;
        bool lost = false;
    };

    class Breakout {
    public:
        Breakout();

        void reset();
        StepEvents step(const Input& input, float dt);

        GameState state() const { return m_state; }
        bool paused() const { return m_paused; }
        int score() const { return m_score; }
        int lives() const { return m_lives; }
        float paddleX() const { return m_paddleX; } // Centre
        Box paddleBox() const;
        glm::vec2 ballPosition() const { return m_ballPos; }
        glm::vec2 ballVelocity() const { return m_ballVel; }
        const std::vector<Brick>& bricks() const { return m_bricks; }
        int bricksLeft() const { return static_cast<int>(m_bricks.size()); }

        // For tests: put the ball somewhere and launch it
        void setBall(const glm::vec2& position, const glm::vec2& velocity);

    private:
        void serve();
        void moveBall(float dt, StepEvents& events);

        std::vector<Brick> m_bricks;
        GameState m_state = GameState::Serving;
        bool m_paused = false;
        int m_score = 0;
        int m_lives = kStartLives;
        float m_paddleX = kFieldWidth * 0.5f;
        float m_speed = kBallStartSpeed;
        glm::vec2 m_ballPos{0.0f};
        glm::vec2 m_ballVel{0.0f};
    };

    // Points for breaking a brick of this row (top rows are worth more)
    int brickPoints(int row);

    // Simple autopilot (demo mode, tests): follows the ball and launches it
    Input autopilot(const Breakout& game);
}

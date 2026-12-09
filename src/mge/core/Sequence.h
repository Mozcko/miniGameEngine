#pragma once

#include <cstddef>
#include <functional>
#include <vector>

// Scripted sequences (#220): a C++17-friendly "coroutine" as a list of steps run one after another
// (cutscenes, tutorials, spawn waves, "flash, wait, explode"). Headless; advance it with dt.
//
//   mge::Sequence intro;
//   intro.call([&] { showText("Ready?"); })
//        .wait(1.0f)
//        .during(0.5f, [&](float t) { m_logoAlpha = t; })
//        .waitUntil([&] { return m_player.landed; })
//        .call([&] { startLevel(); });
//   ... intro.update(dt) each frame
//
// Leftover time carries over between timed steps, so a sequence does not drift with the frame rate.
// Callbacks must not modify the sequence they run in.
namespace mge {

    class Sequence {
    public:
        // Waits `seconds`
        Sequence& wait(float seconds);
        // Runs `fn` once (takes no time)
        Sequence& call(std::function<void()> fn);
        // Blocks until `condition` returns true (checked every update; takes no time once true)
        Sequence& waitUntil(std::function<bool()> condition);
        // Runs for `seconds`, calling fn(t) every update with t going 0..1 (always ends with fn(1))
        Sequence& during(float seconds, std::function<void(float t)> fn);
        // Custom step: called with the update's dt until it returns true
        Sequence& step(std::function<bool(float dt)> fn);

        // Starts again from the first step after the last one (until stop())
        Sequence& setLoop(bool loop) {
            m_loop = loop;
            return *this;
        }

        // Runs the due steps; returns true while the sequence is still running
        bool update(float dt);

        void restart();
        void stop() { m_index = m_steps.size(); }
        bool finished() const { return m_index >= m_steps.size(); }
        std::size_t currentStep() const { return m_index; }
        std::size_t stepCount() const { return m_steps.size(); }

    private:
        enum class Kind {
            Wait,
            Call,
            WaitUntil,
            During,
            Custom
        };
        struct Step {
            Kind kind = Kind::Call;
            float duration = 0.0f;
            std::function<void()> call;
            std::function<bool()> condition;
            std::function<void(float)> during;
            std::function<bool(float)> custom;
        };

        void next();

        std::vector<Step> m_steps;
        std::size_t m_index = 0;
        float m_stepTime = 0.0f;
        bool m_loop = false;
    };
}

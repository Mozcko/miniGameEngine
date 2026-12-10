#pragma once

#include <mge/core/dialogue/Dialogue.h>
#include <mge/ui/Ui.h>

#include <string>

// Dialogue box for mge::DialogueRunner (#221): the current line with a typewriter effect and the speaker's
// name, or the options as buttons (mouse, keyboard or gamepad). Confirm / click first completes the line,
// then advances. Commands (<<give_item …>>) are the game's: handle them while runner.step() == Command and
// call advance().
//
//     box.update(dt);
//     while (runner.step() == DialogueRunner::Step::Command) { handle(runner.command()); runner.advance(); }
//     box.draw(ui, runner);   // inside ui.begin / ui.end
namespace mge::ui {

    class DialogueBox {
    public:
        float charactersPerSecond = 45.0f; // <= 0: no typewriter
        float width = 640.0f;              // Logical pixels, anchored at the bottom of the safe area
        glm::vec4 speakerColor{1.0f, 0.82f, 0.35f, 1.0f};

        void update(float dt) { m_time += dt; }
        // Draws the box and handles input; returns true while the conversation is running
        bool draw(Context& ui, DialogueRunner& runner);
        // The current line is fully shown
        bool lineComplete() const { return m_complete; }
        void skipTypewriter() { m_time = 1e9f; }

    private:
        std::string m_lineKey; // Identifies the line being typed (resets the effect)
        float m_time = 0.0f;
        bool m_complete = true;
    };

} // namespace mge::ui

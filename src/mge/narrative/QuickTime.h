#pragma once

#include <mge/core/Input.h>
#include <mge/core/dialogue/Dialogue.h>
#include <mge/narrative/ActionPrompt.h>

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace mge::narrative {

    // One of the things to do: press, hold or mash a control within its time
    struct QteStep {
        PromptKind kind = PromptKind::Press;
        std::string action;   // Of the ActionMap. "QteLeft", "QteRight", "QteUp", "QteDown": a direction
        float seconds = 1.5f; // To do it. For a hold, all of it
        float hold = 1.0f;    // Seconds
        int count = 10;       // Presses
        float drain = 1.5f;   // Presses that are lost each second
        glm::vec2 direction() const; // {-1, 0}: left, {0, -1}: up. {0, 0}: it isn't one
    };

    // A quick time event (#548). In a file, such as a cutscene:
    //
    //   "qtes": {
    //     "jump":  {"press": "Jump", "seconds": 1.2},
    //     "push":  {"mash": "Use", "count": 12, "drain": 2, "seconds": 4, "text": "Push the door"},
    //     "grip":  {"hold": "Use", "for": 1.5, "seconds": 3},
    //     "duck":  {"push": "down"},
    //     "fight": {"steps": [{"push": "left"}, {"push": "right"}, {"press": "Use"}], "strict": true}
    //   }
    struct QteDef {
        std::vector<QteStep> steps; // In order: all of them have to be done
        int retries = 0;            // From the first one, after a moment
        bool strict = false;        // The control of another prompt is a failure
        std::string text{};         // What it's for
        glm::vec2 at{0.5f, 0.68f};  // On the screen: {0, 0} is the corner above on the left, {1, 1} the other
    };

    // How the player wants them: for the settings of the game
    struct QteSettings {
        float time = 1.0f; // 2: twice the time. 0: without a limit
        float mash = 1.0f; // 0.5: half the presses. What drains is less in the same way
        bool holdInsteadOfMash = false;
        bool pressInsteadOfHold = false; // Also of the ones above
        bool automatic = false;          // They are seen, and do themselves
    };

    // What the player does this step
    struct QteInput {
        bool pressed = false; // The control of the step has gone down now
        bool down = false;
        bool wrong = false; // That of another prompt has
    };

    // Plays one at a time. Headless and deterministic: what comes out depends on dt and the input.
    //
    //     QuickTime quick;
    //     QuickTime::bindDirections(platform->actions());
    //     quick.add("dodge", {{{PromptKind::Press, "QteLeft", 1.2f}}});
    //     quick.start("dodge");
    //     ... each frame, before the CutscenePlayer:
    //     quick.update(dt, platform->actions(), platform->input());
    //     if (quick.over()) quick.won() ? … : …
    //
    // From cutscenes: a "qte" track and CutscenePlayer::setQuickTime(). From dialogues: runQteCommand().
    // QteUi.h draws it.
    class QuickTime {
    public:
        QteSettings settings; // Those of the start of each step count

        void add(const std::string& name, QteDef def) { m_defs[name] = std::move(def); }
        const QteDef* find(std::string_view name) const;

        bool start(std::string_view name); // false: there is no such one
        void start(QteDef def, std::string name = {});
        void cancel(); // Neither won nor lost

        QteInput read(const ActionMap& actions, const InputState& input); // Once per frame
        // With the fingers: the UI has a control for the step. For the next update
        void touch(bool pressed, bool down);
        PromptOutcome update(float dt, const QteInput& input);
        PromptOutcome update(float dt, const ActionMap& actions, const InputState& input) {
            return update(dt, read(actions, input));
        }

        bool active() const { return m_state == State::Doing || m_state == State::Again; }
        bool retrying() const { return m_state == State::Again; } // A moment before another attempt
        bool over() const { return m_state == State::Won || m_state == State::Lost; }
        bool won() const { return m_state == State::Won; }

        const std::string& name() const { return m_name; }
        const QteDef& def() const { return m_def; }
        std::size_t stepIndex() const { return m_step; }
        const QteStep* step() const; // As it is done with these settings. Null: it isn't active
        bool timed() const { return m_timed; }
        float timeLeft() const;                                // Of the step, 1..0
        float progress() const { return m_prompt.progress(); } // Of the step: held, or presses
        float elapsed() const { return m_elapsed; }            // Of the step, in seconds
        int attempt() const { return m_attempt; }              // 1 for the first
        float sinceOver() const { return m_since; }            // Seconds
        std::uint64_t started() const { return m_started; }    // How many have, to know whose this is

        // "QteLeft", "QteRight", "QteUp" and "QteDown": arrows, WASD and D-pad. read() also takes the left
        // stick. They can be bound to something else instead
        static void bindDirections(ActionMap& actions);

    private:
        friend bool runQteCommand(QuickTime& quick, DialogueRunner& runner);
        enum class State : std::uint8_t {
            Idle,
            Doing,
            Again,
            Won,
            Lost
        };
        void begin(std::size_t step);
        void fail();

        std::map<std::string, QteDef, std::less<>> m_defs;
        std::string m_name;
        QteDef m_def;
        QteStep m_now;
        ActionPrompt m_prompt;
        State m_state = State::Idle;
        std::size_t m_step = 0;
        bool m_timed = true;
        bool m_automatic = false;
        float m_elapsed = 0.0f; // In this step, or since it failed
        float m_since = 0.0f;
        int m_attempt = 0;
        int m_left = 0;
        std::uint64_t m_started = 0;
        std::uint64_t m_command = 0; // The step of the dialogue that has started it
        std::uint8_t m_stick = 0;    // Where the sticks were
        QteInput m_touch;
    };

    // <<qte dodge>> in a dialogue, in the loop of the game over the commands of the runner. true: it is one
    // of these, so leave it; it is started, and when it's over $qte says if it was won, as $qte_dodge does
    // for later, and the dialogue goes on:
    //
    //     <<qte dodge>>
    //     <<if $qte>> … <<else>> … <<endif>>
    bool runQteCommand(QuickTime& quick, DialogueRunner& runner);
    // The same, already decided: for a dialogue that is skipped
    void answerQteCommand(DialogueRunner& runner, bool won);

} // namespace mge::narrative

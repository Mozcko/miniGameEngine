#pragma once

#include <mge/core/dialogue/Dialogue.h>
#include <mge/ui/Ui.h>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

// Dialogue box for mge::DialogueRunner (#221, #410): the current line with a typewriter effect and the
// speaker's name (plus an optional portrait), or the options as buttons (mouse, keyboard or gamepad). Confirm
// / click first completes the line, then advances. Commands (<<give_item …>>) are the game's: handle them
// while runner.step() == Command and call advance(); the last line stays on screen meanwhile.
//
//     box.update(dt);
//     while (runner.step() == DialogueRunner::Step::Command) { handle(runner.command()); runner.advance(); }
//     box.draw(ui, runner);   // inside ui.begin / ui.end
//
// Lines are rich text (Context::richLabel: {#rrggbb}, {b}, {/}, {{ for a literal brace) unless richText is
// false. The typewriter never cuts a tag in half, and {p=0.3} pauses it for 0.3 s at that point.
namespace mge::ui {

    // What a typewriter shows of `markup` after `elapsed` seconds at `charactersPerSecond` (<= 0:
    // everything). Tags are copied whole and take no time; {p=seconds} markers pause and are removed from the
    // text. With rich = false the text is plain (no tags, no pauses).
    struct TypewriterReveal {
        std::string text;      // The visible prefix, tags included
        std::size_t shown = 0; // Visible characters (a {{ counts as one)
        std::size_t total = 0; // Visible characters in the whole line
        bool complete = false; // Everything shown and every pause elapsed
        float duration = 0.0f; // Seconds the whole line takes
    };
    TypewriterReveal typewriterReveal(std::string_view markup, float elapsed, float charactersPerSecond,
                                      bool rich = true);

    // A line or chosen option, for backlog views
    struct TranscriptEntry {
        std::string speaker; // Empty for narration and choices
        std::string text;    // As shown (markup kept, pauses removed)
        std::string id;      // #line:id, if any
        std::string node;
        bool choice = false; // An option the player chose (or that a timeout chose)
    };

    class DialogueBox {
    public:
        float charactersPerSecond = 45.0f; // <= 0: no typewriter
        float width = 640.0f;              // Logical pixels, anchored at the bottom of the safe area
        glm::vec4 speakerColor{1.0f, 0.82f, 0.35f, 1.0f};
        bool richText = true;             // Lines go through Context::richLabel
        bool keepLineWithOptions = false; // Show the last line (muted) above the options

        // Speaker portrait: a texture for the speaker (nullptr = none), drawn left of the text at
        // portraitSize
        std::function<const void*(const std::string& speaker)> portrait;
        glm::vec2 portraitSize{64.0f, 64.0f};

        // Timed choices: > 0 shows a countdown bar and picks an option when it runs out. onChoiceTimeout
        // returns the option to choose; without it, the first available option tagged #timeout (or #silence)
        // is chosen, else the first available one. The script can say it, too, for one choice: with
        // `-> Say nothing. #timeout:6` that choice has 6 seconds, whatever this is.
        float choiceTimeoutSeconds = 0.0f;
        float choiceTimeScale = 1.0f; // For the settings of the game. 2: twice the time; 0: without a limit
        std::function<std::size_t(const std::vector<DialogueOption>& options)> onChoiceTimeout;

        // Lines and choices kept for backlogs (oldest dropped first); 0 keeps none
        std::size_t transcriptCapacity = 100;

        void update(float dt) { m_time += dt; }
        // Draws the box and handles input; returns true while the conversation is running
        bool draw(Context& ui, DialogueRunner& runner);
        // The current line is fully shown
        bool lineComplete() const { return m_complete; }
        void skipTypewriter() { m_time = 1e9f; }
        // Seconds left on the current timed choice (0 when none is running)
        float choiceTimeRemaining() const { return m_choiceRemaining; }

        const std::deque<TranscriptEntry>& transcript() const { return m_transcript; }
        void clearTranscript() { m_transcript.clear(); }

    private:
        void drawLine(Context& ui, const std::string& speaker, const std::string& markup);
        void record(TranscriptEntry entry);
        std::size_t timeoutChoice(const std::vector<DialogueOption>& options) const;
        float secondsFor(const std::vector<DialogueOption>& options) const; // 0: no limit

        std::uint64_t m_stepKey = ~std::uint64_t(0); // runner.stepCount() of the step on screen
        float m_time = 0.0f;
        bool m_complete = true;
        float m_choiceRemaining = 0.0f;
        std::string m_lastSpeaker, m_lastText; // Kept on screen while commands run
        bool m_hasLast = false;
        std::deque<TranscriptEntry> m_transcript;
    };

} // namespace mge::ui

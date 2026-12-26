#pragma once

#include <mge/core/dialogue/Dialogue.h>
#include <mge/ui/Ui.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Subtitles (#535): who says what, for as long as it takes to say or to read. From a dialogue, a voice line,
// or an .srt or .vtt file next to a video or a cutscene.
//
//     audio->playVoiceStream("vo/" + line.id + ".ogg");
//     subtitles.say(line, {audio->voiceStreamSeconds()});
//     subtitles.caption("Door creaks");              // A sound that matters
//     subtitles.update(dt);
//     subtitles.draw(ui);                            // Inside ui.begin / ui.end
//
// Texts are rich text, as in Context::richLabel.
namespace mge::ui {

    // Options for the player
    struct SubtitleSettings {
        bool enabled = true;
        bool captions = true; // Also sounds, [Door creaks]
        bool speakerNames = true;
        bool speakerColors = true;
        float textScale = 1.0f;   // On top of the scales of the UI
        float background = 0.75f; // How opaque the box behind the text is
        // How they are cut and how long they stay, from the guides for television
        float charactersPerSecond = 17.0f; // To read; only for lines without a length
        float minSeconds = 1.2f;
        float maxSeconds = 7.0f;
        int charactersPerLine = 42;
        int lines = 2; // Longer texts are shown in parts
    };

    struct SubtitleTiming {
        float seconds = 0.0f; // How long the voice speaks. 0: as long as it takes to read
        float delay = 0.0f;   // Seconds from now
        // Instead of `seconds`, when nobody knows them: the last part stays while this is true
        std::function<bool()> whileTrue = {};
    };

    // One that is shown
    struct SubtitleCue {
        std::string speaker;
        std::string text; // Rich text, at most `lines` lines
        bool caption = false;
        float start = 0.0f; // Seconds, in the time of update() or of the track
        float end = 0.0f;
    };

    // The cues of an .srt or .vtt file. <v Name> and "NAME: " in capitals tell the speaker, [brackets] are
    // captions
    struct SubtitleTrack {
        std::vector<SubtitleCue> cues; // By start
        static std::optional<SubtitleTrack> parse(std::string_view text, std::string* error = nullptr);
        // Relative to the asset root, also in packs. Nothing, and a log, if it can't be read
        static std::optional<SubtitleTrack> load(const std::string& path);
    };

    class Subtitles {
    public:
        SubtitleSettings settings;

        // Another line of the same speaker ends the one before; those of others are shown together
        void say(std::string_view speaker, std::string_view text, const SubtitleTiming& timing = {});
        void say(const DialogueLine& line, const SubtitleTiming& timing = {}) {
            say(line.speaker, line.text, timing);
        }
        void caption(std::string_view sound, const SubtitleTiming& timing = {});
        // What the track has at this second, instead of the last call. Each frame, with the time of the video
        // or cutscene, so that it follows jumps and pauses; nullptr takes it away. The track must outlive it.
        void follow(const SubtitleTrack* track, float seconds);

        void update(float dt);
        void clear(); // Skipped: also what is still to come

        // Oldest first, at most kMaxShown. Without captions if they are off; whatever `enabled` says
        std::vector<const SubtitleCue*> visible() const;
        static constexpr std::size_t kMaxShown = 3;

        // Without a colour of their own, speakers get one of a few that differ also for the colour-blind, in
        // the order in which they speak
        void setSpeakerColor(const std::string& speaker, const glm::vec4& color);
        glm::vec4 speakerColor(const std::string& speaker) const;

        // At the bottom, over the safe area; doesn't take clicks. bottom: pixels left free below, × the scale
        // of the UI
        void draw(Context& ui, float bottom = 40.0f) const;

    private:
        struct Queued {
            SubtitleCue cue;
            std::uint64_t line = 0; // Parts of a line have the same
            float lineStart = 0.0f;
            std::function<bool()> whileTrue; // Only the last part
            bool held = false;               // By it
        };
        void add(std::string_view speaker, std::string_view text, bool caption, const SubtitleTiming& timing);
        void interrupt();

        std::vector<Queued> m_queue;
        float m_time = 0.0f;
        std::uint64_t m_lines = 0;
        const SubtitleTrack* m_track = nullptr;
        float m_trackTime = 0.0f;
        std::unordered_map<std::string, glm::vec4> m_colors;
        std::vector<std::string> m_speakers; // In order
    };

    // `text` in parts of at most `lines` lines of `charactersPerLine`, cut at the end of a sentence if there
    // is one in the second half, or between words. Tags that are open go on in the next part.
    std::vector<std::string> splitSubtitle(std::string_view text, int charactersPerLine, int lines);

} // namespace mge::ui

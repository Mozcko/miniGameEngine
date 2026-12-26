#pragma once

#include <mge/core/Input.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

// Replays (#537): the input and the time of each frame go to a file, and played back the game does the same
// again. For bugs that are hard to repeat, tests of whole games, and ghosts. Any game: MGE_RECORD=<file>
// ./game, then `mge replay <file>` or MGE_REPLAY=<file> ./game. What makes it work is that the simulation is
// deterministic: seeds go through replay().value(), and the results of background jobs don't depend on when
// they arrive.
namespace mge {

    class Registry;

    // A number for the state of the game: the same state has the same one. For Replay::setStateHash.
    class StateHash {
    public:
        // Numbers, glm vectors… and structs without padding
        template <typename T> StateHash& add(const T& value) {
            static_assert(std::is_trivially_copyable_v<T>,
                          "add() takes plain values; add strings with addBytes");
            return addBytes(&value, sizeof(T));
        }
        StateHash& addBytes(const void* data, std::size_t size);
        std::uint64_t value() const { return m_value; }

    private:
        std::uint64_t m_value = 0xCBF29CE484222325ULL;
    };

    // What a file says of itself
    struct ReplayInfo {
        std::string application;
        std::string engine; // Version
        int width = 0;
        int height = 0;
        double tickRate = 60.0;
        std::uint64_t frames = 0;
        double seconds = 0.0;
        bool complete = false; // false: the game died while recording. What there is can be played.
        std::vector<std::pair<std::string, std::uint64_t>> values;
    };
    // False, with the reason, if it isn't a replay
    bool readReplayInfo(const std::filesystem::path& file, ReplayInfo& info, std::string* error = nullptr);

    // Of an Application: app.replay()
    class Replay {
    public:
        enum class Mode : std::uint8_t {
            Off,
            Recording,
            Playing
        };

        Replay();
        ~Replay();
        Replay(const Replay&) = delete;
        Replay& operator=(const Replay&) = delete;

        // Before the first frame: in the game's constructor or onInit. The file has what was recorded up to a
        // crash.
        bool record(const std::filesystem::path& file);
        // The application stops at its end. realTime: as fast as it was, to watch it; if not, as fast as it
        // can.
        bool play(const std::filesystem::path& file, bool realTime = false);
        Mode mode() const { return m_mode; }
        bool recording() const { return m_mode == Mode::Recording; }
        bool playing() const { return m_mode == Mode::Playing; }
        const std::string& error() const { return m_error; } // Of record() and play()

        // Something that is different each time: a seed, the date. Recording or without a replay this returns
        // `now`; playing, what it was then. Ask in the same order for the same name.
        std::uint64_t value(std::string_view name, std::uint64_t now);

        // The state is compared after the update of each frame. By default, the Transform of every entity. A
        // game that keeps its state elsewhere gives its own.
        void setStateHash(std::function<std::uint64_t()> hash) { m_hash = std::move(hash); }
        // Of the first frame that had another state (from 1), or 0
        std::uint64_t divergedAt() const { return m_divergedAt; }
        std::uint64_t divergedFrames() const { return m_divergedFrames; }
        std::uint64_t frame() const { return m_frame; }              // Recorded or played so far
        std::uint64_t frameCount() const { return m_frames.size(); } // Of the file that is played
        const ReplayInfo& info() const { return m_info; }

        // --- For Application and the modules ---

        // Where the game reads its input. PlatformModule sets its own; a game without it, the one that it
        // fills.
        void setInput(InputState* input) { m_input = input; }
        void setInfo(std::string application, int width, int height, double tickRate);
        // After the input of the frame is there: records it, or puts the recorded one and its time. False: no
        // more.
        bool beginFrame(double& frameSeconds);
        // After its update
        void endFrame(Registry& registry);
        // Closes the file, or says in the log how it went. False: it diverged.
        bool finish();

    private:
        struct Frame {
            double seconds = 0.0;
            std::uint32_t hash = 0;
            std::size_t input = 0; // Where it starts in m_data
        };
        std::uint32_t stateOf(Registry& registry) const;
        void flush();
        friend bool readReplayInfo(const std::filesystem::path& file, ReplayInfo& info, std::string* error);
        bool load(const std::filesystem::path& file);

        Mode m_mode = Mode::Off;
        ReplayInfo m_info;
        std::string m_error;
        std::filesystem::path m_file;
        std::ofstream m_out;
        std::vector<std::uint8_t> m_data;    // Read, or not written yet
        std::vector<std::uint8_t> m_pending; // The frame being recorded
        bool m_headerWritten = false;
        std::vector<Frame> m_frames;
        std::map<std::string, std::size_t, std::less<>>
            m_nextValue; // Playing: where to go on in m_info.values
        InputState* m_input = nullptr;
        std::unique_ptr<InputState> m_last; // As it was in the frame before
        std::function<std::uint64_t()> m_hash;
        std::uint64_t m_frame = 0;
        std::uint64_t m_divergedAt = 0;
        std::uint64_t m_divergedFrames = 0;
        double m_seconds = 0.0;
        double m_unflushed = 0.0;
        double m_startedAt = 0.0; // Playing in real time
        bool m_realTime = false;
    };

} // namespace mge

#include <mge/Version.h>
#include <mge/core/FrameLimiter.h>
#include <mge/core/Log.h>
#include <mge/core/Replay.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>

#include <algorithm>
#include <cstring>
#include <iterator>
#include <optional>

namespace mge {

    namespace {
        // The file: kMagic, version, and then records, each with its letter:
        //   H  application, engine, width, height, tick rate
        //   V  name, value
        //   F  seconds of the frame, hash of the state after it, changes of the input
        //   E  the end: it wasn't cut
        // Little endian, as all the platforms of the engine are; sizes and counts are LEB128.
        constexpr std::string_view kMagic = "MGEREPLAY";
        constexpr std::uint8_t kFormat = 1;

        enum InputPart : std::uint16_t { // Which parts of the input changed
            Keys = 1,
            Buttons = 2,
            MousePosition = 4,
            MouseMotion = 8, // Also the wheel
            Gamepads = 16,
            Text = 32,
            Device = 64,
            Edges = 128, // What was down before isn't what was down in the frame before
            Touches = 256
        };

        class Writer {
        public:
            explicit Writer(std::vector<std::uint8_t>& out) : m_out(out) {}
            template <typename T> void raw(const T& value) {
                static_assert(std::is_trivially_copyable_v<T>);
                const auto* bytes = reinterpret_cast<const std::uint8_t*>(&value);
                m_out.insert(m_out.end(), bytes, bytes + sizeof(T));
            }
            void count(std::uint64_t value) {
                while (value >= 128) {
                    raw(static_cast<std::uint8_t>(value | 128U));
                    value >>= 7U;
                }
                raw(static_cast<std::uint8_t>(value));
            }
            void text(std::string_view text) {
                count(text.size());
                m_out.insert(m_out.end(), text.begin(), text.end());
            }

        private:
            std::vector<std::uint8_t>& m_out;
        };

        // Past the end everything is 0 and ok() is false
        class Reader {
        public:
            Reader(const std::vector<std::uint8_t>& data, std::size_t at) : m_data(data), m_at(at) {}
            template <typename T> T raw() {
                T value{};
                if (m_at + sizeof(T) > m_data.size()) {
                    m_ok = false;
                    return value;
                }
                std::memcpy(&value, m_data.data() + m_at, sizeof(T));
                m_at += sizeof(T);
                return value;
            }
            std::uint64_t count() {
                std::uint64_t value = 0;
                for (unsigned shift = 0; shift < 64; shift += 7) {
                    const auto byte = raw<std::uint8_t>();
                    value |= std::uint64_t(byte & 127U) << shift;
                    if ((byte & 128U) == 0) return value;
                }
                m_ok = false;
                return 0;
            }
            std::string text() {
                const std::uint64_t size = count();
                if (!m_ok || size > m_data.size() - m_at) {
                    m_ok = false;
                    return {};
                }
                const auto start = m_data.begin() + static_cast<std::ptrdiff_t>(m_at);
                m_at += size;
                return {start, start + static_cast<std::ptrdiff_t>(size)};
            }
            bool ok() const { return m_ok; }
            std::size_t at() const { return m_at; }

        private:
            const std::vector<std::uint8_t>& m_data;
            std::size_t m_at;
            bool m_ok = true;
        };
    } // namespace

    // Reads and writes what is private in InputState
    struct InputCodec {
        // Those that aren't as before
        template <std::size_t N>
        static void writeChanges(Writer& out, const std::array<bool, N>& now,
                                 const std::array<bool, N>& before) {
            std::uint64_t changes = 0;
            for (std::size_t i = 0; i < N; i++) changes += now[i] != before[i] ? 1U : 0U;
            out.count(changes);
            for (std::size_t i = 0; i < N; i++)
                if (now[i] != before[i]) out.count(i);
        }
        template <std::size_t N> static bool readChanges(Reader& in, std::array<bool, N>& state) {
            for (std::uint64_t changes = in.count(); changes > 0 && in.ok(); changes--) {
                const std::uint64_t i = in.count();
                if (i >= N) return false;
                state[i] = !state[i];
            }
            return in.ok();
        }

        static bool sameEdges(const InputState& now, const InputState& last) {
            if (now.m_previousKeys != last.m_keys || now.m_previousButtons != last.m_buttons) return false;
            for (std::size_t i = 0; i < InputState::kMaxGamepads; i++)
                if (now.m_gamepads[i].previousButtons != last.m_gamepads[i].buttons) return false;
            return true;
        }

        static void write(Writer& out, const InputState& now, const InputState& last) {
            unsigned parts = 0;
            if (now.m_keys != last.m_keys) parts |= InputPart::Keys;
            if (now.m_buttons != last.m_buttons) parts |= InputPart::Buttons;
            const auto same = [](const Vec2f& a, const Vec2f& b) { return a.x == b.x && a.y == b.y; };
            if (!same(now.m_mousePosition, last.m_mousePosition)) parts |= InputPart::MousePosition;
            if (!same(now.m_mouseDelta, {}) || now.m_wheel != 0.0f) parts |= InputPart::MouseMotion;
            unsigned pads = 0;
            for (std::size_t i = 0; i < InputState::kMaxGamepads; i++) {
                const auto& a = now.m_gamepads[i];
                const auto& b = last.m_gamepads[i];
                if (a.connected != b.connected || a.name != b.name || a.buttons != b.buttons ||
                    a.axes != b.axes)
                    pads |= 1U << i;
            }
            if (pads != 0) parts |= InputPart::Gamepads;
            const TextComposition& composition = now.m_textComposition;
            const TextComposition& lastComposition = last.m_textComposition;
            if (!now.m_textInput.empty() || composition.text != lastComposition.text ||
                composition.cursor != lastComposition.cursor ||
                composition.selectionLength != lastComposition.selectionLength)
                parts |= InputPart::Text;
            if (now.m_lastDevice != last.m_lastDevice || now.m_lastGamepad != last.m_lastGamepad)
                parts |= InputPart::Device;
            if (!sameEdges(now, last)) parts |= InputPart::Edges;
            const auto& before = last.m_touches;
            if (!now.m_touches.empty() ||
                std::any_of(before.begin(), before.end(), [](const Touch& touch) { return !touch.ended; }))
                parts |= InputPart::Touches;

            out.count(parts);               // Room for more kinds of input
            if (parts & InputPart::Edges) { // Before the others: those are compared with what was down
                writeChanges(out, now.m_previousKeys, last.m_keys);
                writeChanges(out, now.m_previousButtons, last.m_buttons);
                for (std::size_t i = 0; i < InputState::kMaxGamepads; i++)
                    writeChanges(out, now.m_gamepads[i].previousButtons, last.m_gamepads[i].buttons);
            }
            if (parts & InputPart::Keys) writeChanges(out, now.m_keys, last.m_keys);
            if (parts & InputPart::Buttons) writeChanges(out, now.m_buttons, last.m_buttons);
            if (parts & InputPart::MousePosition) out.raw(now.m_mousePosition);
            if (parts & InputPart::MouseMotion) {
                out.raw(now.m_mouseDelta);
                out.raw(now.m_wheel);
            }
            if (parts & InputPart::Gamepads) {
                out.raw(static_cast<std::uint8_t>(pads));
                for (std::size_t i = 0; i < InputState::kMaxGamepads; i++) {
                    if ((pads & (1U << i)) == 0) continue;
                    const auto& pad = now.m_gamepads[i];
                    out.raw(static_cast<std::uint8_t>(pad.connected));
                    out.text(pad.name);
                    writeChanges(out, pad.buttons, last.m_gamepads[i].buttons);
                    for (const float axis : pad.axes) out.raw(axis);
                }
            }
            if (parts & InputPart::Text) {
                out.text(now.m_textInput);
                out.text(composition.text);
                out.raw(composition.cursor);
                out.raw(composition.selectionLength);
            }
            if (parts & InputPart::Device) {
                out.raw(static_cast<std::uint8_t>(now.m_lastDevice));
                out.raw(static_cast<std::uint8_t>(now.m_lastGamepad));
            }
            if (parts & InputPart::Touches) {
                out.count(now.m_touches.size());
                for (const Touch& touch : now.m_touches) {
                    out.count(touch.id);
                    out.raw(touch.position);
                    out.raw(touch.start);
                    out.raw(touch.delta);
                    out.raw(touch.pressure);
                    out.raw(static_cast<std::uint8_t>((touch.began ? 1 : 0) | (touch.ended ? 2 : 0) |
                                                      (touch.cancelled ? 4 : 0)));
                }
            }
        }

        // state: as it was in the frame before
        static bool read(Reader& in, InputState& state) {
            const std::uint64_t parts = in.count();
            state.beginFrame();
            bool ok = true;
            if (parts & InputPart::Edges) {
                ok = readChanges(in, state.m_previousKeys) && readChanges(in, state.m_previousButtons);
                for (auto& pad : state.m_gamepads) ok = ok && readChanges(in, pad.previousButtons);
            }
            if (parts & InputPart::Keys) ok = ok && readChanges(in, state.m_keys);
            if (parts & InputPart::Buttons) ok = ok && readChanges(in, state.m_buttons);
            if (parts & InputPart::MousePosition) state.m_mousePosition = in.raw<Vec2f>();
            if (parts & InputPart::MouseMotion) {
                state.m_mouseDelta = in.raw<Vec2f>();
                state.m_wheel = in.raw<float>();
            }
            if (parts & InputPart::Gamepads) {
                const unsigned pads = in.raw<std::uint8_t>();
                for (std::size_t i = 0; i < InputState::kMaxGamepads; i++) {
                    if ((pads & (1U << i)) == 0) continue;
                    auto& pad = state.m_gamepads[i];
                    pad.connected = in.raw<std::uint8_t>() != 0;
                    pad.name = in.text();
                    ok = ok && readChanges(in, pad.buttons);
                    for (float& axis : pad.axes) axis = in.raw<float>();
                }
            }
            if (parts & InputPart::Text) {
                state.m_textInput = in.text();
                state.m_textComposition.text = in.text();
                state.m_textComposition.cursor = in.raw<std::int32_t>();
                state.m_textComposition.selectionLength = in.raw<std::int32_t>();
            }
            if (parts & InputPart::Device) {
                const auto device = in.raw<std::uint8_t>();
                if (device > static_cast<std::uint8_t>(InputDevice::Touch)) return false;
                state.m_lastDevice = static_cast<InputDevice>(device);
                state.m_lastGamepad =
                    std::min<std::size_t>(in.raw<std::uint8_t>(), InputState::kMaxGamepads - 1);
            }
            if (parts & InputPart::Touches) {
                const std::uint64_t count = in.count();
                if (count > InputState::kMaxTouches) return false;
                state.m_touches.resize(count);
                for (Touch& touch : state.m_touches) {
                    touch.id = in.count();
                    touch.position = in.raw<Vec2f>();
                    touch.start = in.raw<Vec2f>();
                    touch.delta = in.raw<Vec2f>();
                    touch.pressure = in.raw<float>();
                    const auto flags = in.raw<std::uint8_t>();
                    touch.began = (flags & 1U) != 0;
                    touch.ended = (flags & 2U) != 0;
                    touch.cancelled = (flags & 4U) != 0;
                }
            }
            return ok && in.ok();
        }
    };

    StateHash& StateHash::addBytes(const void* data, std::size_t size) {
        // 8 bytes at a time; the multiplication and the shift spread every bit
        const auto mix = [this](std::uint64_t word) {
            m_value = (m_value ^ word) * 0x9E3779B97F4A7C15ULL;
            m_value ^= m_value >> 32U;
        };
        const auto* bytes = static_cast<const std::uint8_t*>(data);
        while (size >= sizeof(std::uint64_t)) {
            std::uint64_t word = 0;
            std::memcpy(&word, bytes, sizeof(word));
            mix(word);
            bytes += sizeof(word);
            size -= sizeof(word);
        }
        std::uint64_t rest = size; // So that "a" and "a\0" differ
        std::memcpy(reinterpret_cast<std::uint8_t*>(&rest) + 1, bytes, size);
        mix(rest);
        return *this;
    }

    Replay::Replay() : m_last(std::make_unique<InputState>()) {}
    Replay::~Replay() {
        if (m_mode == Mode::Recording) finish();
    }

    void Replay::setInfo(std::string application, int width, int height, double tickRate) {
        if (m_mode == Mode::Playing) return; // They are those of the file
        m_info.application = std::move(application);
        m_info.engine = kVersionString;
        m_info.width = width;
        m_info.height = height;
        m_info.tickRate = tickRate;
    }

    bool Replay::record(const std::filesystem::path& file) {
        if (m_mode != Mode::Off || m_frame > 0) {
            m_error = "a replay starts before the first frame, once";
            return false;
        }
        std::error_code error;
        if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), error);
        m_out.open(file, std::ios::binary | std::ios::trunc);
        if (!m_out) {
            m_error = "can't write " + file.string();
            return false;
        }
        m_file = file;
        m_mode = Mode::Recording;
        return true;
    }

    std::uint64_t Replay::value(std::string_view name, std::uint64_t now) {
        if (m_mode == Mode::Recording) {
            m_info.values.emplace_back(name, now);
            if (m_headerWritten) {
                Writer out(m_data);
                out.raw('V');
                out.text(name);
                out.raw(now);
            }
        }
        if (m_mode != Mode::Playing) return now;
        auto next = m_nextValue.find(name);
        if (next == m_nextValue.end()) next = m_nextValue.emplace(std::string(name), 0).first;
        while (next->second < m_info.values.size()) {
            const auto& [key, value] = m_info.values[next->second++];
            if (key == name) return value;
        }
        MGE_LOG_WARN("Replay", "The replay has no more values '", name, "': the game may do something else");
        return now;
    }

    std::uint32_t Replay::stateOf(Registry& registry) const {
        std::uint64_t value = 0;
        if (m_hash) {
            value = m_hash();
        } else {
            StateHash hash;
            registry.each<Transform>([&hash](Entity entity, Transform& t) {
                hash.add(entity).add(t.position).add(t.rotation).add(t.scale);
            });
            value = hash.value();
        }
        return static_cast<std::uint32_t>(value ^ (value >> 32U));
    }

    void Replay::flush() {
        m_out.write(reinterpret_cast<const char*>(m_data.data()),
                    static_cast<std::streamsize>(m_data.size()));
        m_out.flush();
        m_data.clear();
        m_unflushed = 0.0;
    }

    bool Replay::beginFrame(double& frameSeconds) {
        if (m_mode == Mode::Playing) {
            if (m_frame >= m_frames.size()) return false;
            const Frame& frame = m_frames[m_frame];
            Reader in(m_data, frame.input);
            InputCodec::read(in, *m_last); // load() saw that it can be read
            if (m_input) {
                const GamepadDeadzones deadzones = m_input->gamepadDeadzones(); // Settings of the game
                *m_input = *m_last;
                m_input->setGamepadDeadzones(deadzones);
            }
            frameSeconds = frame.seconds;
            m_seconds += frame.seconds;
            if (m_realTime) {
                if (m_frame == 0) m_startedAt = steadySeconds();
                waitUntil(m_startedAt + m_seconds);
            }
            return true;
        }
        if (m_mode != Mode::Recording) return true;
        if (!m_headerWritten) { // Now the game had its chance to ask for values and to set its size
            m_headerWritten = true;
            m_data.insert(m_data.end(), kMagic.begin(), kMagic.end());
            Writer out(m_data);
            out.raw(kFormat);
            out.raw('H');
            out.text(m_info.application);
            out.text(m_info.engine);
            out.raw(static_cast<std::int32_t>(m_info.width));
            out.raw(static_cast<std::int32_t>(m_info.height));
            out.raw(m_info.tickRate);
            for (const auto& [name, value] : m_info.values) {
                out.raw('V');
                out.text(name);
                out.raw(value);
            }
        }
        const InputState& input = m_input ? *m_input : *m_last;
        // Its values, if the game asks for some during the frame, go before it
        m_pending.clear();
        Writer out(m_pending);
        out.raw('F');
        out.raw(frameSeconds);
        out.raw(std::uint32_t(0)); // The hash: endFrame()
        InputCodec::write(out, input, *m_last);
        if (m_input) *m_last = *m_input;
        m_seconds += frameSeconds;
        m_unflushed += frameSeconds;
        return true;
    }

    void Replay::endFrame(Registry& registry) {
        if (m_mode == Mode::Off) return;
        const std::uint32_t hash = stateOf(registry);
        if (m_mode == Mode::Recording) {
            constexpr std::size_t kHashAt = 1 + sizeof(double);
            std::memcpy(m_pending.data() + kHashAt, &hash, sizeof(hash));
            m_data.insert(m_data.end(), m_pending.begin(), m_pending.end());
            m_frame++;
            if (m_unflushed >= 1.0) flush(); // Each second, for games that crash
            return;
        }
        const Frame& frame = m_frames[m_frame++];
        if (frame.hash == hash) return;
        m_divergedFrames++;
        if (m_divergedAt != 0) return;
        m_divergedAt = m_frame;
        MGE_LOG_ERROR("Replay", "Frame ", m_frame, " (", m_seconds,
                      " s) isn't as it was when it was recorded: something in the game isn't deterministic");
    }

    bool Replay::finish() {
        const Mode mode = m_mode;
        m_mode = Mode::Off;
        if (mode == Mode::Recording) {
            if (m_headerWritten) {
                Writer(m_data).raw('E');
                flush();
            }
            m_out.close();
            MGE_LOG_INFO("Replay", "Recorded ", m_frame, " frames (", m_seconds, " s): ", m_file.string());
        } else if (mode == Mode::Playing) {
            if (m_divergedAt != 0) {
                MGE_LOG_ERROR("Replay", "Played ", m_frame, " of ", m_frames.size(), " frames; ",
                              m_divergedFrames, " had another state, the first one was ", m_divergedAt);
            } else {
                MGE_LOG_INFO("Replay", "Played ", m_frame, " of ", m_frames.size(), " frames (", m_seconds,
                             " s), all with the same state");
            }
        }
        return m_divergedAt == 0;
    }

    bool Replay::load(const std::filesystem::path& file) {
        std::ifstream stream(file, std::ios::binary);
        if (!stream) {
            m_error = "can't read " + file.string();
            return false;
        }
        m_data.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
        if (m_data.size() <= kMagic.size() || !std::equal(kMagic.begin(), kMagic.end(), m_data.begin())) {
            m_error = file.string() + " isn't a replay";
            return false;
        }
        if (m_data[kMagic.size()] != kFormat) {
            m_error = file.string() + " is of another version of the engine (format " +
                      std::to_string(m_data[kMagic.size()]) + ", not " + std::to_string(kFormat) + ")";
            return false;
        }
        m_info = {};
        m_frames.clear();
        Reader in(m_data, kMagic.size() + 1);
        InputState scratch;
        bool header = false;
        // Up to its end, or to where a crash cut it
        while (in.ok() && !m_info.complete) {
            const char record = in.raw<char>();
            if (record == 'H') {
                m_info.application = in.text();
                m_info.engine = in.text();
                m_info.width = in.raw<std::int32_t>();
                m_info.height = in.raw<std::int32_t>();
                m_info.tickRate = in.raw<double>();
                header = in.ok();
            } else if (record == 'V') {
                std::string name = in.text();
                const auto value = in.raw<std::uint64_t>();
                if (in.ok()) m_info.values.emplace_back(std::move(name), value);
            } else if (record == 'F') {
                Frame frame;
                frame.seconds = in.raw<double>();
                frame.hash = in.raw<std::uint32_t>();
                frame.input = in.at();
                if (!InputCodec::read(in, scratch)) break;
                m_info.seconds += frame.seconds;
                m_frames.push_back(frame);
            } else if (record == 'E') {
                m_info.complete = true;
            } else {
                break;
            }
        }
        m_info.frames = m_frames.size();
        if (!header) {
            m_error = file.string() + " is damaged";
            return false;
        }
        return true;
    }

    bool Replay::play(const std::filesystem::path& file, bool realTime) {
        if (m_mode != Mode::Off || m_frame > 0) {
            m_error = "a replay starts before the first frame, once";
            return false;
        }
        if (!load(file)) return false;
        m_file = file;
        m_realTime = realTime;
        m_mode = Mode::Playing;
        MGE_LOG_INFO("Replay", "Playing ", file.string(), ": ", m_info.frames, " frames, ", m_info.seconds,
                     " s of ", m_info.application, m_info.complete ? "" : " (it ends where the game died)");
        if (m_info.engine != kVersionString)
            MGE_LOG_WARN("Replay", "It was recorded with miniGameEngine ", m_info.engine, ", and this is ",
                         kVersionString, ": the game may do something else");
        return true;
    }

    bool readReplayInfo(const std::filesystem::path& file, ReplayInfo& info, std::string* error) {
        Replay replay;
        const bool ok = replay.load(file);
        if (ok)
            info = replay.m_info;
        else if (error)
            *error = replay.m_error;
        return ok;
    }

} // namespace mge

#include <doctest/doctest.h>
#include <mge/core/Application.h>
#include <mge/core/Clock.h>
#include <mge/core/Replay.h>
#include <mge/core/ecs/Transform.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace mge;
namespace fs = std::filesystem;

namespace {
    struct TemporaryFile {
        fs::path path;
        explicit TemporaryFile(const char* name) : path(fs::temp_directory_path() / name) {
            fs::remove(path);
        }
        ~TemporaryFile() {
            std::error_code error;
            fs::remove(path, error);
        }
    };

    // Frames that aren't the same length, as with real time
    class UnevenClock : public Clock {
    public:
        double now() override {
            const double current = m_time;
            m_time += 0.004 + 0.0017 * double(m_calls++ % 13);
            return current;
        }

    private:
        double m_time = 0.0;
        int m_calls = 0;
    };

    // Everything that a game can ask of its input, on a line
    std::string describe(const InputState& input) {
        std::string text;
        for (int i = 0; i < int(Key::Count); i++) {
            const Key key = Key(i);
            text += input.isDown(key) ? 'x' : input.wasReleased(key) ? 'r' : '.';
            if (input.wasPressed(key)) text += 'p';
        }
        for (int i = 0; i < int(MouseButton::Count); i++)
            text += input.isDown(MouseButton(i)) ? (input.wasPressed(MouseButton(i)) ? "P" : "X") : ".";
        const auto number = [&text](float value) { text += " " + std::to_string(value); };
        number(input.mousePosition().x);
        number(input.mousePosition().y);
        number(input.mouseDelta().x);
        number(input.mouseDelta().y);
        number(input.wheel());
        for (std::size_t pad = 0; pad < InputState::kMaxGamepads; pad++) {
            text += "|" + input.gamepadName(pad);
            for (int i = 0; i < int(GamepadButton::Count); i++)
                text += input.isDown(GamepadButton(i), pad)
                            ? (input.wasPressed(GamepadButton(i), pad) ? "P" : "X")
                        : input.wasReleased(GamepadButton(i), pad) ? "r"
                                                                   : ".";
            for (int i = 0; i < int(GamepadAxis::Count); i++)
                number(input.gamepadAxisRaw(GamepadAxis(i), pad));
        }
        text += "|" + input.textInput() + "|" + input.textComposition().text +
                std::to_string(input.textComposition().cursor) + std::to_string(int(input.lastUsedDevice())) +
                std::to_string(input.lastUsedGamepad());
        for (const Touch& touch : input.touches()) {
            text += "|" + std::to_string(touch.id) + (touch.began ? "b" : "") + (touch.ended ? "e" : "") +
                    (touch.cancelled ? "c" : "");
            for (const float value : {touch.position.x, touch.position.y, touch.start.x, touch.start.y,
                                      touch.delta.x, touch.delta.y, touch.pressure})
                number(value);
        }
        return text;
    }

    // The device of the test: it moves things around, in another order for each seed
    void useDevices(InputState& input, int frame, bool rude) {
        input.beginFrame();
        if (rude) { // While a replay plays, the real devices don't count
            input.setKey(Key::Q, frame % 2 == 0);
            input.addMouseDelta(100.0f, 0.0f);
            return;
        }
        input.setKey(Key::W, frame % 7 < 3);
        input.setKey(Key::Space, frame % 11 == 5);
        input.setMouseButton(MouseButton::Right, frame % 5 == 0);
        if (frame % 3 == 0) {
            input.setMousePosition(float(frame) * 1.5f, 20.0f);
            input.addMouseDelta(1.5f, -0.25f);
        }
        if (frame == 9) input.addWheel(1.0f);
        if (frame == 12) input.setGamepadConnected(1, true, "Pad");
        if (frame > 12 && frame < 30) {
            input.setGamepadButton(1, GamepadButton::South, frame % 4 == 0);
            input.setGamepadAxis(1, GamepadAxis::LeftX, float(frame % 9) / 9.0f);
        }
        if (frame == 30) input.setGamepadConnected(1, false);
        if (frame == 20) input.addTextInput("añ");
        if (frame == 21) input.setTextComposition("か", 1, 0);
        if (frame >= 14 && frame < 24) input.setTouch(1ULL << 40U, float(frame), 7.0f, 0.5f);
        if (frame == 24) input.endTouch(1ULL << 40U);
        if (frame == 22 || frame == 23) input.setTouch(2, 1.0f, float(frame));
        if (frame == 25) input.clear();
        if (frame ==
            26) { // Pressed and seen before this frame began, as games do that inject input themselves
            input.setKey(Key::E, true);
            input.beginFrame();
        }
    }

    class Walk : public Application {
    public:
        struct Options {
            std::uint64_t frames = 40;
            std::uint64_t seed = 7;
            bool rude = false;
            std::uint64_t wrongFrom = 0; // The game does something else from this frame on
        };
        Walk(const Options& options) : Application(config()), m_options(options) {
            setClock(std::make_unique<UnevenClock>());
            replay().setInput(&m_input);
            addModule<Devices>(*this);
        }
        std::vector<std::string> seen;
        std::vector<float> path;
        std::uint64_t seed = 0;

        bool onInit() override {
            seed = replay().value("seed", m_options.seed);
            m_entity = world().registry().create();
            world().registry().add<Transform>(m_entity, Transform{});
            return true;
        }
        void onFixedUpdate(float dt) override {
            auto& transform = world().registry().get<Transform>(m_entity);
            if (m_input.isDown(Key::W)) transform.position.x += dt * float(seed);
            if (m_input.wasPressed(Key::Space)) transform.position.y += 1.0f;
        }
        void onUpdate(float dt) override {
            auto& transform = world().registry().get<Transform>(m_entity);
            transform.position.z += dt * m_input.gamepadAxis(GamepadAxis::LeftX, 1);
            if (m_options.wrongFrom != 0 && getFrameCount() + 1 >= m_options.wrongFrom)
                transform.position.z += 1e-6f;
            seen.push_back(describe(m_input));
            path.push_back(transform.position.x + transform.position.y + transform.position.z);
            if (getFrameCount() + 1 == m_options.frames) requestStop();
        }

    private:
        static ApplicationConfig config() {
            ApplicationConfig config;
            config.title = "Walk";
            config.width = 320;
            config.height = 200;
            return config;
        }
        struct Devices : Module {
            explicit Devices(Walk& w) : walk(w) {}
            const char* name() const override { return "Devices"; }
            void onFrameBegin(Application& app) override {
                useDevices(walk.m_input, int(app.getFrameCount()), walk.m_options.rude);
            }
            Walk& walk;
        };
        Options m_options;
        InputState m_input;
        Entity m_entity{};
    };
} // namespace

TEST_CASE("Replay: the same input, times and seed in every frame, whatever the devices do now (#537)") {
    const TemporaryFile file("mge-replay-same.replay");
    Walk recorded({40, 7});
    REQUIRE(recorded.replay().record(file.path));
    CHECK(recorded.run() == 0);
    REQUIRE(recorded.seen.size() == 40);

    ReplayInfo info;
    REQUIRE(readReplayInfo(file.path, info));
    CHECK(info.application == "Walk");
    CHECK(info.width == 320);
    CHECK(info.frames == 40);
    CHECK(info.complete);
    CHECK(info.values == std::vector<std::pair<std::string, std::uint64_t>>{{"seed", 7}});

    Walk played({1000, 99, true});
    REQUIRE(played.replay().play(file.path));
    CHECK(played.run() == 0);
    CHECK(played.seed == 7);
    CHECK(played.seen == recorded.seen);
    CHECK(played.path == recorded.path);
    CHECK(played.replay().divergedAt() == 0);
    CHECK(played.time().elapsed() == recorded.time().elapsed());
}

TEST_CASE("Replay: says in which frame the game did something else") {
    const TemporaryFile file("mge-replay-diverged.replay");
    Walk recorded({40, 7});
    REQUIRE(recorded.replay().record(file.path));
    CHECK(recorded.run() == 0);

    Walk played({1000, 7, true, 23});
    REQUIRE(played.replay().play(file.path));
    CHECK(played.run() == 1);
    CHECK(played.replay().divergedAt() == 23);
    CHECK(played.replay().divergedFrames() == 18);

    Walk own({1000, 7, true, 23}); // With a state that doesn't see it
    own.replay().setStateHash([] { return std::uint64_t(1); });
    REQUIRE(own.replay().play(file.path));
    CHECK(own.run() == 1);
    CHECK(own.replay().divergedAt() == 1);
}

TEST_CASE("Replay: what was recorded before a crash can be played, and damaged files are refused") {
    const TemporaryFile file("mge-replay-cut.replay");
    Walk recorded({400, 3});
    REQUIRE(recorded.replay().record(file.path));
    CHECK(recorded.run() == 0);
    std::ifstream in(file.path, std::ios::binary);
    const std::string all{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    in.close();
    CHECK(all.size() < 400 * 60); // It is small
    const auto write = [&file](const std::string& data) {
        std::ofstream(file.path, std::ios::binary | std::ios::trunc) << data;
    };

    write(all.substr(0, all.size() / 2 + 3));
    Walk played({1000, 3, true});
    REQUIRE(played.replay().play(file.path));
    CHECK(!played.replay().info().complete);
    CHECK(played.run() == 0);
    CHECK(played.path.size() > 150);
    CHECK(played.path.size() < 250);
    CHECK(!played.replay().play(file.path)); // Once

    std::string error;
    ReplayInfo info;
    write("something else, longer than the magic word");
    CHECK(!readReplayInfo(file.path, info, &error));
    CHECK(error.find("isn't a replay") != std::string::npos);
    std::string other = all;
    other[9] = 99;
    write(other);
    CHECK(!readReplayInfo(file.path, info, &error));
    CHECK(error.find("format 99") != std::string::npos);
    write(all.substr(0, 14));
    CHECK(!readReplayInfo(file.path, info, &error));
    CHECK(!readReplayInfo("no such file", info, &error));
    // Bytes that aren't as they should be: it stops there, and nothing breaks
    for (std::size_t i = 10; i < 400; i++) {
        std::string broken = all.substr(0, 400);
        broken[i] = char(broken[i] ^ 0x5A);
        write(broken);
        readReplayInfo(file.path, info, &error);
    }
}

TEST_CASE("StateHash: depends on every byte and on their order") {
    const auto of = [](const std::string& text) {
        return StateHash().addBytes(text.data(), text.size()).value();
    };
    CHECK(of("a sword") == of("a sword"));
    CHECK(of("a sword") != of("a sworD"));
    CHECK(of("") != of(std::string(1, '\0')));
    CHECK(of("12345678") != of(std::string("12345678\0", 9)));
    CHECK(StateHash().add(1).add(2).value() != StateHash().add(2).add(1).value());
}

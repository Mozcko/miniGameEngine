#include <doctest/doctest.h>

#include <mge/core/Application.h>
#include <mge/core/Clock.h>
#include <mge/core/Inspect.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/serial/Reflection.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace mge;

namespace {
    namespace fs = std::filesystem;

    struct ScopedEnv {
        std::string name;
        ScopedEnv(const char* n, const std::string& value) : name(n) { setenv(n, value.c_str(), 1); }
        ~ScopedEnv() { unsetenv(name.c_str()); }
    };

    struct Score {
        int points = 0;
    };

    // Headless app: three entities, a game system, a custom reflected component and an extra section
    class InspectedApp : public Application {
    public:
        explicit InspectedApp(std::uint64_t maxFrames, const Reflection* reflection = nullptr)
            : Application(makeConfig(maxFrames)) {
            setClock(std::make_unique<ManualClock>(1.0 / 60.0));
            setReflection(reflection);
        }
        int frameSeenBySection = -1;

    protected:
        bool onInit() override {
            Registry& registry = world().registry();
            for (int i = 0; i < 3; ++i) {
                const Entity e = registry.create();
                registry.add<Transform>(e).position = {float(i), 0.0f, 0.0f};
                if (i == 0) registry.add<Score>(e).points = 42;
            }
            world().addSystem(SystemPhase::Update, "spin", [](World&, float) {});
            addInspectSection("game", [this] {
                frameSeenBySection = int(getFrameCount());
                json::Value::Object game;
                game["level"] = "intro";
                return json::Value(std::move(game));
            });
            return true;
        }

    private:
        static ApplicationConfig makeConfig(std::uint64_t maxFrames) {
            ApplicationConfig config;
            config.headless = true;
            config.maxFrames = maxFrames;
            return config;
        }
    };

    json::Value readJson(const fs::path& file) {
        std::ifstream in(file, std::ios::binary);
        REQUIRE(in);
        std::stringstream text;
        text << in.rdbuf();
        json::ParseResult parsed = json::parse(text.str());
        REQUIRE(parsed);
        return std::move(*parsed.value);
    }

    fs::path tempFile(const char* name) {
        return fs::temp_directory_path() /
               (std::string(name) +
                std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".json");
    }
} // namespace

TEST_CASE("parseInspectRequest: <frame>:<file> (#360)") {
    auto request = parseInspectRequest("120:out/inspect.json");
    REQUIRE(request);
    CHECK(request->frame == 120);
    CHECK(request->file == fs::path("out/inspect.json"));
    request = parseInspectRequest("0:C:\\tmp\\x.json"); // Drive letters keep their colon
    REQUIRE(request);
    CHECK(request->frame == 0);
    CHECK(request->file == fs::path("C:\\tmp\\x.json"));
    CHECK_FALSE(parseInspectRequest(""));
    CHECK_FALSE(parseInspectRequest("120"));
    CHECK_FALSE(parseInspectRequest(":file.json"));
    CHECK_FALSE(parseInspectRequest("12:"));
    CHECK_FALSE(parseInspectRequest("1x:file.json"));
}

TEST_CASE("MGE_INSPECT writes world, profiler, modules and sections after the frame (#360)") {
    const fs::path file = tempFile("mge_inspect_");
    ScopedEnv env("MGE_INSPECT", "5:" + file.string());
    Reflection reflection;
    registerCoreComponents(reflection);
    MGE_REFLECT(reflection, Score, points);
    InspectedApp app(20, &reflection);
    REQUIRE(app.run() == 0);
    CHECK(app.frameSeenBySection == 5); // Written after frame 5, not at the end

    const json::Value root = readJson(file);
    CHECK(root["format"].asString() == "mge-inspect");
    CHECK(root["version"].asInt() == 1);
    CHECK(root["frame"].asInt() == 5);
    CHECK(root["time"]["fixedDelta"].asNumber() > 0.0);
    CHECK(root["world"]["entityCount"].asInt() == 3);
    CHECK(root["world"]["componentCounts"]["Transform"].asInt() == 3);
    CHECK(root["world"]["componentCounts"]["Score"].asInt() == 1); // The game's reflection
    CHECK(root["modules"].isArray());
    CHECK(root["modules"].size() == 0);
    CHECK(root["sections"]["game"]["level"].asString() == "intro");
    bool frameScope = false, systemScope = false;
    for (std::size_t i = 0; i < root["profiler"].size(); ++i) {
        const json::Value& scope = root["profiler"][i];
        CHECK(scope["meanMs"].isNumber());
        CHECK(scope["maxMs"].isNumber());
        CHECK(scope["calls"].isNumber());
        CHECK(scope.contains("allocations") == countsAllocations()); // #494
        frameScope |= scope["name"].asString() == "frame";
        systemScope |= scope["name"].asString() == "spin";
    }
    CHECK(frameScope);
    CHECK(systemScope);
    CHECK(root.contains("frameAllocations") == countsAllocations());
    if (countsAllocations()) CHECK(root["frameAllocations"]["bytes"].isNumber());
    fs::remove(file);
}

TEST_CASE("MGE_INSPECT frame 0, or past the end of the run, writes the last state (#360)") {
    for (const char* frame : {"0", "500"}) {
        CAPTURE(frame);
        const fs::path file = tempFile("mge_inspect_end_");
        ScopedEnv env("MGE_INSPECT", std::string(frame) + ":" + file.string());
        InspectedApp app(8);
        REQUIRE(app.run() == 0);
        const json::Value root = readJson(file);
        CHECK(root["frame"].asInt() == 8);
        // Without a game reflection the core components are still named
        CHECK(root["world"]["componentCounts"]["Transform"].asInt() == 3);
        CHECK_FALSE(root["world"]["componentCounts"].contains("Score"));
        fs::remove(file);
    }
}

TEST_CASE("An invalid MGE_INSPECT is ignored (#360)") {
    ScopedEnv env("MGE_INSPECT", "soon");
    InspectedApp app(2);
    CHECK(app.run() == 0);
    CHECK(app.frameSeenBySection == -1);
}

TEST_CASE("parseCaptureRequest: <frame>[,<frame>...]:<dir> (#357)") {
    auto request = parseCaptureRequest("120,60,120:out/shots");
    REQUIRE(request);
    CHECK(request->frames == std::vector<std::uint64_t>{60, 120}); // Sorted, unique
    CHECK(request->dir == fs::path("out/shots"));
    request = parseCaptureRequest("5:C:\\shots");
    REQUIRE(request);
    CHECK(request->frames == std::vector<std::uint64_t>{5});
    CHECK_FALSE(parseCaptureRequest("0:dir")); // Frames are 1-based
    CHECK_FALSE(parseCaptureRequest("1,,2:dir"));
    CHECK_FALSE(parseCaptureRequest("1,:dir"));
    CHECK_FALSE(parseCaptureRequest(":dir"));
    CHECK_FALSE(parseCaptureRequest("10"));
    CHECK_FALSE(parseCaptureRequest("10:"));
    CHECK_FALSE(parseCaptureRequest("ten:dir"));
}

namespace {
    class ClockProbe : public Application {
    public:
        ClockProbe() : Application(makeConfig()) {}
        double elapsedAtEnd = 0.0;

    protected:
        void onShutdown() override { elapsedAtEnd = time().elapsed(); }

    private:
        static ApplicationConfig makeConfig() {
            ApplicationConfig config;
            config.headless = true;
            config.maxFrames = 30;
            return config;
        }
    };
} // namespace

TEST_CASE("MGE_DETERMINISTIC=1 advances exactly 1/60 s per frame (#357)") {
    ScopedEnv env("MGE_DETERMINISTIC", "1");
    ClockProbe app;
    REQUIRE(app.run() == 0);
    CHECK(app.elapsedAtEnd == doctest::Approx(30.0 / 60.0).epsilon(1e-9));
    CHECK(envFlag("MGE_DETERMINISTIC"));
}

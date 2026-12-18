#include "Snapshot.h"

#include <doctest/doctest.h>
#include <mge/procgen/Image.h>

#include <filesystem>
#include <string>

using namespace mge;
using namespace mge::cli;

namespace {
    std::vector<SnapshotSpec> parse(const std::string& text, std::string& error) {
        std::vector<SnapshotSpec> specs;
        const json::ParseResult parsed = json::parse(text);
        REQUIRE(parsed);
        parseSnapshotSpecs(*parsed.value, specs, error);
        return specs;
    }

    Image checker(std::uint32_t size, const glm::vec4& color) {
        Image image(size, size, {0, 0, 0, 1});
        for (std::uint32_t y = 0; y < size; y++)
            for (std::uint32_t x = 0; x < size; x++)
                if ((x / 4 + y / 4) % 2 == 0) image.set(int(x), int(y), color);
        return image;
    }

    const json::Value& entry(const json::Value& report, const std::string& name) {
        for (const json::Value& snapshot : report["snapshots"].asArray())
            if (snapshot.string("name") == name) return snapshot;
        FAIL("no snapshot " << name);
        return report;
    }
}

TEST_CASE("mge snapshot: spec parsing with defaults and errors") {
    std::string error;
    std::vector<SnapshotSpec> specs =
        parse(R"([{"name": "title", "frame": 60}, {"name": "boss-1", "frame": 120, "tolerance": 4,
                  "maxDifferentFraction": 0.01}])",
              error);
    REQUIRE(specs.size() == 2);
    CHECK(specs[0].name == "title");
    CHECK(specs[0].frame == 60);
    CHECK(specs[0].tolerance == 2);
    CHECK(specs[0].maxDifferentFraction == doctest::Approx(0.001));
    CHECK(specs[1].tolerance == 4);
    CHECK(specs[1].maxDifferentFraction == doctest::Approx(0.01));
    CHECK(specs[1].env.empty());
    specs = parse(R"([{"name": "play", "frame": 5, "env": {"GAME_START": "play", "LEVEL": "2"}}])", error);
    REQUIRE(specs.size() == 1);
    CHECK(specs[0].env.size() == 2);
    CHECK(specs[0].env.at("GAME_START") == "play");

    const std::pair<const char*, const char*> bad[] = {
        {R"({"name": "x"})", "must be an array"},
        {R"([])", "no snapshots"},
        {R"([{"frame": 3}])", "\"name\""},
        {R"([{"name": "../up", "frame": 3}])", "\"name\""},
        {R"([{"name": "a", "frame": 0}])", "\"frame\""},
        {R"([{"name": "a", "frame": 1.5}])", "\"frame\""},
        {R"([{"name": "a", "frame": 2, "tolerance": 300}])", "\"tolerance\""},
        {R"([{"name": "a", "frame": 2, "maxDifferentFraction": 2}])", "\"maxDifferentFraction\""},
        {R"([{"name": "a", "frame": 2}, {"name": "a", "frame": 3}])", "duplicate"},
        {R"([{"name": "a", "frame": 2, "env": {"X": 1}}])", "\"env\""},
        {R"([{"name": "a", "frame": 2, "env": "X=1"}])", "\"env\""},
    };
    for (const auto& entry : bad) {
        const char* text = entry.first;
        const char* message = entry.second;
        error.clear();
        CHECK_MESSAGE(parse(text, error).empty(), text);
        CHECK_MESSAGE(error.find(message) != std::string::npos, text << " -> " << error);
    }
}

TEST_CASE("mge snapshot: compare, update, missing goldens and diff images") {
    const std::filesystem::path root = std::filesystem::temp_directory_path() / "mge_test_snapshot";
    std::filesystem::remove_all(root);
    const std::filesystem::path capture = root / "capture", goldens = root / "snapshots", out = root / "out";
    std::filesystem::create_directories(capture);
    REQUIRE(writePng(checker(32, {1, 0, 0, 1}), capture / "frame_10.png"));
    REQUIRE(writePng(checker(32, {1, 0, 0, 1}), capture / "frame_20.png"));
    const std::vector<SnapshotSpec> specs = {{"title", 10, 2, 0.0, {}}, {"level", 20, 2, 0.0, {}}};

    // No goldens yet: both missing, nothing passes
    json::Value report = compareSnapshots(specs, capture, goldens, out, false);
    CHECK_FALSE(report.boolean("passed"));
    CHECK(entry(report, "title").string("status") == "missing-golden");

    // --update writes them (compressed) and passes
    report = compareSnapshots(specs, capture, goldens, out, true);
    CHECK(report.boolean("passed"));
    CHECK(report.boolean("updated"));
    CHECK(entry(report, "level").string("status") == "updated");
    REQUIRE(readPng(goldens / "title.png"));
    CHECK(readPng(goldens / "title.png")->pixels() == checker(32, {1, 0, 0, 1}).pixels());

    // Same frames: pass, with stats and a diff image
    report = compareSnapshots(specs, capture, goldens, out, false);
    CHECK(report.boolean("passed"));
    CHECK(entry(report, "title").number("differentPixels", -1) == 0);
    CHECK(std::filesystem::exists(out / "title.diff.png"));
    CHECK(std::filesystem::exists(out / "title.png"));

    // A changed colour fails that snapshot only; the diff marks the changed pixels in red
    REQUIRE(writePng(checker(32, {0.8f, 0, 0, 1}), capture / "frame_20.png"));
    report = compareSnapshots(specs, capture, goldens, out, false);
    CHECK_FALSE(report.boolean("passed"));
    CHECK(entry(report, "title").string("status") == "passed");
    const json::Value level = entry(report, "level");
    CHECK(level.string("status") == "failed");
    CHECK(level.number("differentPixels") == 32 * 32 / 2);
    CHECK(level.integer("maxChannelDelta") == 51);
    const std::optional<Image> diff = readPng(out / "level.diff.png");
    REQUIRE(diff);
    CHECK(diff->get(0, 0).r > 0.1f);
    CHECK(diff->get(0, 0).g == 0.0f);

    // Within tolerance it passes again
    report = compareSnapshots({{"level", 20, 60, 0.0, {}}}, capture, goldens, out, false);
    CHECK(report.boolean("passed"));

    // Size mismatch and missing capture
    REQUIRE(writePng(checker(16, {1, 0, 0, 1}), capture / "frame_20.png"));
    report =
        compareSnapshots({{"level", 20, 2, 0.0, {}}, {"late", 99, 2, 0.0, {}}}, capture, goldens, out, false);
    CHECK_FALSE(report.boolean("passed"));
    CHECK(entry(report, "level").string("status") == "size-mismatch");
    CHECK(entry(report, "late").string("status") == "missing-capture");
    std::filesystem::remove_all(root);
}

// Chapter manifests, story saves across revisions and the playtest trace (#415)
#include <doctest/doctest.h>

#include <mge/narrative/ChapterManifest.h>
#include <mge/narrative/NarrativeTrace.h>
#include <mge/narrative/StorySave.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>

using namespace mge;
using namespace mge::narrative;
namespace fs = std::filesystem;

namespace {
    ChapterManifest chapter(const char* text) {
        const json::ParseResult parsed = json::parse(text);
        REQUIRE(parsed);
        std::vector<std::string> errors;
        std::optional<ChapterManifest> m = parseChapterManifest(*parsed.value, &errors);
        for (const std::string& e : errors) MESSAGE(e);
        REQUIRE(m);
        return *m;
    }

    const char* kCh1 = R"({"format": "mge-chapter", "chapterId": "ch1", "order": 1, "protagonistId": "david",
        "exitProvides": ["met_rivas", "has_ticket"], "canonicalDefaults": {"cash": 20},
        "beats": ["apartment", "office"], "yarnPath": "dialogue/ch1.yarn"})";
    const char* kCh2 = R"({"format": "mge-chapter", "chapterId": "ch2", "order": 2, "protagonistId": "rivas",
        "entryRequires": ["met_rivas"], "exitProvides": ["found_badge"],
        "canonicalDefaults": {"met_rivas": true, "trust": 1}, "beats": ["precinct", "alley"]})";
    const char* kCh3 = R"({"format": "mge-chapter", "chapterId": "ch3", "order": 3,
        "entryRequires": ["has_ticket", "found_badge", "knows_address"]})";

    struct TempDir {
        // A folder each: CTest runs the cases of this file as programs at the same time.
        fs::path path =
            fs::temp_directory_path() /
            ("mge_story_save_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        TempDir() { fs::create_directories(path); }
        ~TempDir() { fs::remove_all(path); }
    };
} // namespace

TEST_CASE("ChapterManifest: parsing, round trip and continuity across chapters (#415)") {
    const ChapterManifest ch1 = chapter(kCh1), ch2 = chapter(kCh2), ch3 = chapter(kCh3);
    CHECK(ch1.beats.size() == 2);
    CHECK(ch2.entryRequires == std::vector<std::string>{"met_rivas"});
    CHECK(ch2.canonicalDefaults.at("trust").asInt() == 1);
    const ChapterManifest again = *parseChapterManifest(chapterManifestToJson(ch2));
    CHECK(again.chapterId == "ch2");
    CHECK(again.exitProvides == ch2.exitProvides);

    CHECK(checkContinuity({ch2, ch1}).empty()); // Order comes from "order", not from the list
    // ch3 needs a flag nobody provides; flags from ch1 still count in ch3
    const std::vector<ContinuityError> errors = checkContinuity({ch1, ch2, ch3});
    REQUIRE(errors.size() == 1);
    CHECK(errors[0].chapterId == "ch3");
    CHECK(errors[0].flag == "knows_address");

    ChapterManifest duplicate = ch2;
    duplicate.order = 1;
    const std::vector<ContinuityError> sameOrder = checkContinuity({ch1, duplicate});
    REQUIRE(sameOrder.size() == 1);
    CHECK(sameOrder[0].message.find("same order") != std::string::npos);

    std::vector<std::string> parseErrors;
    const json::ParseResult bad =
        json::parse(R"({"format": "mge-chapter", "entryRequires": [1], "order": "x"})");
    CHECK_FALSE(parseChapterManifest(*bad.value, &parseErrors));
    CHECK(parseErrors.size() == 3);
}

TEST_CASE("StorySave: old checkpoints load after new flags and migrations (#415)") {
    TempDir dir;
    const fs::path slot = dir.path / "slot1.sav";
    StorySave saves;
    ChapterState state;
    state.chapterId = "ch2";
    state.beat = "precinct";
    state.flags["met_rivas"] = true;
    state.extra = json::Value::Object{{"journal", json::Value::Array{"ashtray"}}};
    REQUIRE(saves.writeCheckpoint(slot, state));

    // A later build adds "trust" to ch2's defaults: the old save gains it, keeps its own values
    ChapterManifest ch2 = chapter(kCh2);
    ch2.canonicalDefaults["met_rivas"] = false;
    StoryLoadResult r = saves.load(slot, {chapter(kCh1), ch2});
    REQUIRE(r);
    CHECK(r.backfilled == 1);
    CHECK(r.state->flags.at("trust").asInt() == 1);
    CHECK(r.state->flags.at("met_rivas").asBool() == true);
    CHECK(r.state->protagonistId == "rivas");
    CHECK(r.state->beat == "precinct");
    CHECK(r.state->extra["journal"][0].asString() == "ashtray");
    CHECK_FALSE(r.fromQuickSave);

    // A later save layout (version 2) renames a beat through a SaveMigration; the version-1 file upgrades
    REQUIRE(saves.writeCheckpoint(slot, state));
    const SaveReadResult migrated = readSaveFile(slot, 2, {{1, [](json::Value& v) {
                                                                v.object()["checkpoint"].object()["beat"] =
                                                                    "lobby";
                                                                return true;
                                                            }}});
    REQUIRE(migrated);
    CHECK(migrated.migrated);
    CHECK((*migrated.data)["checkpoint"].string("beat") == "lobby");

    // Corrupt files are errors, not crashes
    std::ofstream(slot, std::ios::binary | std::ios::trunc) << "garbage";
    r = saves.load(slot, {});
    CHECK_FALSE(r);
    CHECK_FALSE(r.error.empty());
}

TEST_CASE("StorySave: a quicksave falls back to its beat when the scripts change (#415)") {
    TempDir dir;
    const fs::path slot = dir.path / "quick.sav";
    const std::string scriptV1 = "title: Start\n---\nDavid: Rain again. #line:a1\n===\n";
    const std::string scriptV2 = "title: Start\n---\nDavid: Rain, again. #line:a1\n===\n";
    CHECK(contentHash({scriptV1}) != contentHash({scriptV2}));
    CHECK(contentHash({"ab", "c"}) != contentHash({"a", "bc"}));
    CHECK(contentHash({scriptV1}).size() == 16);

    QuickSave quick;
    quick.checkpoint.chapterId = "ch1";
    quick.checkpoint.beat = "office";
    quick.contentHash = contentHash({scriptV1});
    quick.dialogue = json::Value::Object{{"node", "Start"}, {"pc", 3}};
    quick.scene = json::Value::Object{{"format", "mge-scene"}};
    StorySave saves;
    REQUIRE(saves.writeQuickSave(slot, quick));

    StoryLoadResult same = saves.load(slot, {chapter(kCh1)}, contentHash({scriptV1}));
    REQUIRE(same);
    CHECK(same.fromQuickSave);
    CHECK_FALSE(same.fellBack);
    CHECK(same.dialogue.integer("pc") == 3);
    CHECK(same.state->flags.at("cash").asInt() == 20);

    StoryLoadResult changed = saves.load(slot, {chapter(kCh1)}, contentHash({scriptV2}));
    REQUIRE(changed);
    CHECK_FALSE(changed.fromQuickSave);
    CHECK(changed.fellBack);
    CHECK(changed.dialogue.isNull());
    CHECK(changed.state->beat == "office");
}

TEST_CASE("NarrativeTrace: bounded ring of JSON records for bug reports (#415)") {
    NarrativeTrace trace(3);
    trace.yarnVariable(0.5, "trust", 2);
    trace.cameraCut(1.0, "hallway");
    trace.hotspotRejected(1.5, "safe", "occluded");
    trace.audioCue(2.0, "rain");
    CHECK(trace.size() == 3);
    CHECK(trace.dropped() == 1);
    const std::vector<NarrativeTrace::Entry> entries = trace.entries();
    REQUIRE(entries.size() == 3);
    CHECK(entries[0].kind == "camera.cut");
    CHECK(entries[2].kind == "audio.cue");

    const std::string lines = trace.toJsonLines();
    CHECK(std::count(lines.begin(), lines.end(), '\n') == 3);
    const json::ParseResult first = json::parse(lines.substr(0, lines.find('\n')));
    REQUIRE(first);
    CHECK(first.value->number("t") == 1.0);
    CHECK(first.value->string("level") == "trace");
    CHECK(first.value->string("category") == "Narrative");
    CHECK((*first.value)["data"].string("zone") == "hallway");

    TempDir dir;
    CHECK(trace.writeFile(dir.path / "trace.jsonl"));
    trace.clear();
    CHECK(trace.size() == 0);
}

// Tracks of visemes and the mouths that follow them (#542)
#include <doctest/doctest.h>

#include <mge/core/AssetManager.h>
#include <mge/core/anim/LipSync.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/World.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <numeric>
#include <string>
#include <thread>
#include <vector>

using namespace mge;
using V = Viseme;

namespace {
    std::vector<V> shapes(const VisemeTrack& track) {
        std::vector<V> out;
        for (const VisemeKey& key : track.keys) out.push_back(key.viseme);
        return out;
    }
    float sum(const VisemeWeights& weights) {
        return std::accumulate(weights.amount.begin(), weights.amount.end(), 0.0f);
    }
    const MorphPlay* morph(const AnimationOverlay& overlay, const std::string& target) {
        for (const MorphPlay& play : overlay.morphs)
            if (play.target == target) return &play;
        return nullptr;
    }
} // namespace

TEST_CASE("lip sync: the names of the visemes") {
    for (std::size_t i = 0; i < kVisemeCount; ++i)
        CHECK(findViseme(visemeName(static_cast<V>(i))) == static_cast<V>(i));
    CHECK_FALSE(findViseme("Aa").has_value());
    CHECK(visemeOpening(V::Aa) == doctest::Approx(1.0f));
    CHECK(visemeOpening(V::Pp) == 0.0f);
}

TEST_CASE("lip sync: the formats of the tracks") {
    std::string error;
    const auto own = VisemeTrack::parse(
        R"({"format": "mge-visemes", "duration": 1.5, "visemes": [[0.5, "aa", 0.8], [0, "sil"], [1, "PP"]]})",
        &error);
    REQUIRE_MESSAGE(own, error);
    CHECK(shapes(*own) == std::vector<V>{V::Silence, V::Aa, V::Pp}); // By time
    CHECK(own->keys[1].weight == doctest::Approx(0.8f));
    CHECK(own->duration == 1.5f);
    const auto again = VisemeTrack::parse(json::write(own->toJson()), &error);
    REQUIRE_MESSAGE(again, error);
    CHECK(shapes(*again) == shapes(*own));
    CHECK(again->keys[1].time == own->keys[1].time);
    CHECK(again->keys[1].weight == own->keys[1].weight);

    const auto rhubarb = VisemeTrack::parse(R"({"metadata": {"duration": 0.9}, "mouthCues": [
        {"start": 0, "end": 0.1, "value": "X"}, {"start": 0.1, "end": 0.3, "value": "D"},
        {"start": 0.3, "end": 0.4, "value": "A"}, {"start": 0.4, "end": 0.9, "value": "F"}]})",
                                            &error);
    REQUIRE_MESSAGE(rhubarb, error);
    CHECK(shapes(*rhubarb) == std::vector<V>{V::Silence, V::Aa, V::Pp, V::Ou});
    CHECK(rhubarb->duration == doctest::Approx(0.9f));

    const auto polly = VisemeTrack::parse("{\"time\":0,\"type\":\"word\",\"value\":\"map\"}\n"
                                          "{\"time\":125,\"type\":\"viseme\",\"value\":\"p\"}\n"
                                          "{\"time\":250,\"type\":\"viseme\",\"value\":\"a\"}\n"
                                          "{\"time\":400,\"type\":\"viseme\",\"value\":\"sil\"}\n",
                                          &error);
    REQUIRE_MESSAGE(polly, error);
    CHECK(shapes(*polly) == std::vector<V>{V::Pp, V::Aa, V::Silence});
    CHECK(polly->keys[1].time == doctest::Approx(0.25f));

    for (const char* const wrong : {"", "[", "{}", R"({"format": "mge-visemes"})",
                                    R"({"format": "mge-visemes", "visemes": [[0, "ooh"]]})",
                                    R"({"format": "mge-visemes", "visemes": [["aa", 0]]})",
                                    R"({"format": "mge-visemes", "visemes": [[-1, "aa"]]})",
                                    R"({"mouthCues": [{"start": 0, "value": "Z"}]})",
                                    R"({"type": "viseme", "time": 0, "value": "?"})"}) {
        error.clear();
        CHECK_FALSE_MESSAGE(VisemeTrack::parse(wrong, &error).has_value(), wrong);
        CHECK_FALSE_MESSAGE(error.empty(), wrong);
    }
    CHECK_FALSE(VisemeTrack::load("no/such.visemes.json").has_value());
}

TEST_CASE("lip sync: shapes run into each other, and lips always close") {
    VisemeTrack track;
    track.keys = {{0.2f, V::Aa}, {0.5f, V::Pp}, {0.54f, V::Oh, 0.5f}};
    track.duration = 0.9f;
    CHECK(track.sample(-1.0f)[V::Silence] == 1.0f);
    CHECK(track.sample(0.35f)[V::Aa] > 0.99f);
    CHECK(track.sample(0.52f)[V::Pp] > 0.75f); // 40 ms are enough
    CHECK(track.sample(0.75f)[V::Oh] == doctest::Approx(0.5f).epsilon(0.02));
    CHECK(track.sample(0.75f)[V::Silence] == doctest::Approx(0.5f).epsilon(0.02)); // It's said quietly
    CHECK(track.sample(2.0f)[V::Silence] == 1.0f);
    // Without steps
    VisemeWeights last = track.sample(0.0f);
    for (float t = 0.0f; t < 1.2f; t += 1.0f / 240.0f) {
        const VisemeWeights now = track.sample(t);
        CHECK(sum(now) == doctest::Approx(1.0f));
        for (std::size_t i = 0; i < kVisemeCount; ++i) {
            CHECK(now.amount[i] >= 0.0f);
            CHECK(std::abs(now.amount[i] - last.amount[i]) < 0.2f);
        }
        last = now;
    }
    CHECK(VisemeTrack().sample(0.0f)[V::Silence] == 1.0f);
}

TEST_CASE("lip sync: from the letters") {
    CHECK(shapes(visemesFromText("The map")) == std::vector<V>{V::Th, V::E, V::Pp, V::Aa, V::Pp});
    CHECK(shapes(visemesFromText("Came")) == std::vector<V>{V::Kk, V::Aa, V::Pp}); // The last e isn't said
    CHECK(shapes(visemesFromText("Niño, qué hay", 0.0f, "es")) ==
          std::vector<V>{V::Nn, V::Ih, V::Nn, V::Oh, V::Silence, V::Kk, V::E, V::Aa, V::Ih});
    CHECK(shapes(visemesFromText("ÁREA", 0.0f, "es")) == std::vector<V>{V::Aa, V::Rr, V::E, V::Aa});
    CHECK(shapes(visemesFromText("{b}No{/}{p=0.5}!")) == std::vector<V>{V::Nn, V::Oh});

    const VisemeTrack natural = visemesFromText("Maybe we should talk about the last train.");
    CHECK(natural.duration > 1.4f);
    CHECK(natural.duration < 3.5f);
    const VisemeTrack fitted = visemesFromText("Maybe we should talk about the last train.", 5.0f);
    CHECK(fitted.duration == doctest::Approx(5.0f));
    CHECK(shapes(fitted) == shapes(natural));
    CHECK(visemesFromText("").keys.empty());
    CHECK(visemesFromText("...", 2.0f).duration == 2.0f);
    CHECK(visemesFromText("{never closed").duration >= 0.0f);
    CHECK_FALSE(visemesFromText("007").keys.empty());
}

TEST_CASE("lip sync: what each viseme does to a face") {
    CHECK(VisemeSet::forTargets({"smile", "viseme_PP", "viseme_aa"}).shapes.size() == kVisemeCount - 1);
    CHECK(VisemeSet::forTargets({"PP", "aa"}).shapes.front().target == "PP");
    CHECK(VisemeSet::forTargets({"jawOpen", "mouthFunnel"}).shapes.size() ==
          VisemeSet::arkit().shapes.size());
    CHECK(VisemeSet::forTargets({"smile"}).empty());

    AnimationOverlay overlay;
    VisemeSet set = VisemeSet::jawJoint("jaw", 20.0f);
    set.set("open", {{V::Aa, 1.0f}, {V::Oh, 0.5f}});
    VisemeWeights weights;
    weights[V::Aa] = 0.25f;
    weights[V::Pp] = 0.25f;
    weights[V::Silence] = 0.5f;
    applyVisemes(set, weights, 1.0f, overlay);
    REQUIRE(overlay.morphs.size() == 1);
    // Half of the time spoken is open; and half of what there is below shows
    CHECK(overlay.morphs[0].value == doctest::Approx(0.5f));
    CHECK(overlay.morphs[0].weight == doctest::Approx(0.5f));
    REQUIRE(overlay.turns.size() == 1);
    CHECK(glm::degrees(glm::angle(overlay.turns[0].turn)) == doctest::Approx(10.0f));
    applyVisemes(set, VisemeWeights(), 1.0f, overlay); // The same entries, again
    CHECK(overlay.morphs.size() == 1);
    CHECK(overlay.turns.size() == 1);
}

TEST_CASE("lip sync: a character says a track, follows the audio, or only opens the mouth") {
    World world;
    Registry& registry = world.registry();
    const Entity ana = registry.create();
    registry.add<LipSync>(ana).shapes = VisemeSet::oculus();
    addLipSyncSystem(world);
    const auto lips = [&]() -> LipSync& { return registry.get<LipSync>(ana); };

    VisemeTrack track;
    track.keys = {{0.0f, V::Aa}, {0.5f, V::Ou}};
    track.duration = 1.0f;
    lips().speak(track);
    CHECK(lips().speaking());
    world.run(SystemPhase::Update, 0.25f);
    const AnimationOverlay& overlay = registry.get<AnimationOverlay>(ana);
    REQUIRE(morph(overlay, "viseme_aa"));
    CHECK(morph(overlay, "viseme_aa")->value > 0.95f);
    CHECK(morph(overlay, "viseme_aa")->source == OverlaySource::Speech);
    world.run(SystemPhase::Update, 0.5f);
    CHECK(morph(overlay, "viseme_U")->value > 0.95f);
    CHECK(morph(overlay, "viseme_aa")->value < 0.05f);
    world.run(SystemPhase::Update, 0.5f);
    CHECK_FALSE(lips().speaking());
    CHECK(lips().track() == nullptr);
    CHECK(morph(overlay, "viseme_U")->weight < 0.01f);

    lips().speak(track, 0.5f);
    lips().follow(0.25f); // The audio is there
    world.run(SystemPhase::Update, 0.25f);
    CHECK(lips().time() == 0.25f);
    CHECK(lips().weights()[V::Aa] > 0.95f);
    lips().stop();

    lips().setLevel(0.5f);
    for (int i = 0; i < 30; ++i) world.run(SystemPhase::Update, 1.0f / 60.0f);
    CHECK(lips().weights()[V::Aa] > 0.9f);
    lips().setLevel(0.0f);
    for (int i = 0; i < 60; ++i) world.run(SystemPhase::Update, 1.0f / 60.0f);
    CHECK(lips().weights()[V::Aa] < 0.01f);
}

TEST_CASE("lip sync: a track that is still loading") {
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "mge_lip_sync.visemes.json";
    std::ofstream(file) << R"({"format": "mge-visemes", "duration": 5, "visemes": [[0, "aa"]]})";
    AssetManager assets;
    registerVisemeLoader(assets);
    LipSync lips;
    lips.speak(assets.load<VisemeTrack>(file.string()));
    lips.update(0.1f);
    assets.finishAll();
    lips.update(0.1f);
    CHECK(lips.speaking());
    CHECK(lips.time() == doctest::Approx(0.2f)); // The time that it took has passed, too
    std::filesystem::remove(file);
}

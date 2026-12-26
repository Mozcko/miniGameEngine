// The code for Steam against an imitation of its SDK (#538)
#include <doctest/doctest.h>
#include <mge/services/PlatformServices.h>

#include <steam/steam_api.h>

using namespace mge;
using Kind = ServiceEvent::Kind;

namespace {
    std::unique_ptr<PlatformServices> start() {
        fakeSteam() = {};
        fakeSteam().players = {{7, "Ana"}, {8, "Eva"}, {9, "Leo"}, {10, "A stranger"}};
        fakeSteam().achievements = {{"first_win", false}, {"rich", false}};
        fakeSteam().wholeStats = {{"coins", 0}};
        fakeSteam().floatStats = {{"time", 0.0f}};
        PlatformServicesDesc desc;
        desc.steamAppId = 480;
        AchievementDesc win;
        win.id = "first_win";
        AchievementDesc rich;
        rich.id = "rich";
        rich.stat = "coins";
        rich.goal = 10.0;
        AchievementDesc forgotten;
        forgotten.id = "not_in_steam";
        desc.achievements = {win, rich, forgotten};
        return createPlatformServices(desc);
    }

    ServiceEvent waitFor(PlatformServices& services, std::uint32_t request) {
        for (int i = 0; i < 5; ++i) {
            services.update(0.01f);
            for (const ServiceEvent& event : services.events())
                if (event.request == request) return event;
        }
        FAIL("no answer");
        return {};
    }
} // namespace

TEST_CASE("Steam: player, achievements and statistics (#538)") {
    const auto services = start();
    REQUIRE(services->backend() == "steam");
    CHECK(services->hasOverlay());
    CHECK(services->playerId() == "7");
    CHECK(services->playerName() == "Ana");
    CHECK(services->language() == "es-419");

    CHECK(services->unlock("first_win"));
    CHECK(fakeSteam().achievements["first_win"]);
    CHECK(services->unlocked("first_win"));
    CHECK(!services->unlock("not_in_steam"));
    services->update(0.01f);
    REQUIRE(services->events().size() == 1);
    CHECK(services->events()[0].name == "first_win");
    CHECK(fakeSteam().stores == 1);

    // As they are declared there: whole numbers or floats
    CHECK(services->setStat("coins", 9.4));
    CHECK(fakeSteam().wholeStats["coins"] == 9);
    CHECK(services->setStat("time", 1.5));
    CHECK(services->stat("time") == 1.5);
    CHECK(!services->setStat("missing", 1.0));
    services->update(0.01f);
    CHECK(fakeSteam().stores == 1); // Not in every frame
    services->update(10.0f);
    CHECK(fakeSteam().stores == 2);
    services->update(10.0f);
    CHECK(fakeSteam().stores == 2); // Nothing new
    CHECK(services->addToStat("coins", 1.0));
    CHECK(fakeSteam().achievements["rich"]);
    CHECK(services->setStat("coins", 1e12));
    CHECK(fakeSteam().wholeStats["coins"] == 2147483647);
    services->resetProgress();
    CHECK(!services->unlocked("rich"));
}

TEST_CASE("Steam: leaderboards (#538)") {
    const auto services = start();
    fakeSteam().boards["race"].scores = {{8, 900}, {9, 300}, {10, 700}};
    ServiceEvent event = waitFor(*services, services->submitScore("race", 500));
    CHECK((event.kind == Kind::ScoreSubmitted && event.ok && event.rank == 3 && event.name == "race"));

    event = waitFor(*services, services->requestScores("race", ScoreView::Top, 2));
    CHECK((event.kind == Kind::ScoresReceived && event.ok));
    REQUIRE(event.scores.size() == 2);
    CHECK((event.scores[0].player == "Eva" && event.scores[0].score == 900 && event.scores[0].rank == 1));
    event = waitFor(*services, services->requestScores("race", ScoreView::AroundPlayer, 3));
    REQUIRE(event.scores.size() == 3);
    CHECK((event.scores[1].self && event.scores[1].player == "Ana" && event.scores[0].rank == 2));
    event = waitFor(*services, services->requestScores("race", ScoreView::Friends, 2));
    REQUIRE(event.scores.size() == 2);
    CHECK((event.scores[0].player == "Eva" && event.scores[1].player == "Ana" && event.scores[1].rank == 3));

    event = waitFor(*services, services->submitScore("lap", 80, ScoreOrder::LowerIsBetter));
    CHECK((event.ok && fakeSteam().boards["lap"].lowerIsBetter));
    CHECK(!waitFor(*services, services->requestScores("missing")).ok);
    fakeSteam().online = false;
    CHECK(!waitFor(*services, services->submitScore("race", 1000)).ok);

    // Several at once, and going away with some on their way
    fakeSteam().online = true;
    const std::uint32_t a = services->requestScores("race");
    const std::uint32_t b = services->requestScores("lap");
    services->update(0.01f);
    services->update(0.01f);
    REQUIRE(services->events().size() == 2);
    CHECK((services->events()[0].request == a && services->events()[1].request == b));
    services->submitScore("race", 1);
}

TEST_CASE("Steam: cloud, presence and overlay (#538)") {
    auto services = start();
    const std::vector<std::uint8_t> data = {1, 0, 2};
    CHECK(services->writeFile("saves/a.sav", data));
    CHECK(services->writeFile("b.sav", {}));
    CHECK(services->files() == std::vector<std::string>{"b.sav", "saves/a.sav"});
    CHECK(services->readFile("saves/a.sav") == data);
    CHECK(services->readFile("b.sav") == std::vector<std::uint8_t>{});
    CHECK(!services->readFile("c.sav"));
    CHECK(!services->writeFile("../c.sav", data));
    CHECK(services->deleteFile("b.sav"));

    services->setPresence("status", "In the cave");
    CHECK(fakeSteam().presence["status"] == "In the cave");
    services->setPresence("status", "");
    CHECK(fakeSteam().presence.empty());

    CHECK(services->openOverlay(OverlayPage::Achievements));
    CHECK(fakeSteam().overlay == "achievements");
    CHECK(services->openUrl("https://example.com"));
    CHECK(fakeSteam().overlay == "https://example.com");
    fakeSteam().overlayNews = 1;
    services->update(0.01f);
    REQUIRE(services->events().size() == 1);
    CHECK(services->events()[0].kind == Kind::OverlayShown);
    fakeSteam().overlayNews = 0;
    services->update(0.01f);
    REQUIRE(services->events().size() == 1);
    CHECK(services->events()[0].kind == Kind::OverlayHidden);

    // One at a time; and local ones if Steam isn't there
    PlatformServicesDesc desc;
    desc.steamAppId = 480;
    std::string error;
    CHECK(createSteamServices(desc, &error) == nullptr);
    CHECK(error == "it is already in use");
    services = nullptr;
    CHECK(!fakeSteam().initialized);
    CHECK(createSteamServices(desc) != nullptr);
    fakeSteam().client = false;
    CHECK(createSteamServices(desc, &error) == nullptr);
    CHECK(error == "no client");
    CHECK(createPlatformServices(desc)->backend() == "local");
    CHECK(!restartThroughSteam(480));
    CHECK(restartThroughSteam(481));
}

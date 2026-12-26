#include <doctest/doctest.h>
#include <mge/core/Json.h>
#include <mge/services/PlatformServices.h>

#include <chrono>
#include <fstream>
#include <sstream>

using namespace mge;
namespace fs = std::filesystem;
using Kind = ServiceEvent::Kind;

namespace {
    struct Folder {
        fs::path path;
        Folder() {
            static int number = 0;
            const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
            path = fs::temp_directory_path() /
                   ("mge-services-" + std::to_string(now) + "-" + std::to_string(++number));
        }
        ~Folder() {
            std::error_code ec;
            fs::remove_all(path, ec);
        }
    };

    PlatformServicesDesc descOf(const fs::path& directory) {
        PlatformServicesDesc desc;
        desc.directory = directory;
        desc.playerName = "Ana";
        AchievementDesc win;
        win.id = "first_win";
        win.title = "The first of many";
        AchievementDesc rich;
        rich.id = "rich";
        rich.stat = "coins";
        rich.goal = 100.0;
        desc.achievements = {win, rich};
        return desc;
    }

    std::string readText(const fs::path& path) {
        std::ifstream in(path, std::ios::binary);
        std::ostringstream text;
        text << in.rdbuf();
        return text.str();
    }

    ServiceEvent only(PlatformServices& services) {
        services.update(0.0f);
        REQUIRE(services.events().size() == 1);
        return services.events().front();
    }
} // namespace

TEST_CASE("Local services: achievements and statistics are kept in a JSON file (#538)") {
    const Folder folder;
    {
        const auto services = createLocalServices(descOf(folder.path));
        CHECK(services->backend() == "local");
        CHECK(!services->hasOverlay());
        CHECK(services->playerName() == "Ana");
        CHECK(services->language() == "en");
        CHECK(!services->unlocked("first_win"));
        CHECK(services->findAchievement("first_win")->title == "The first of many");
        CHECK(!services->unlock("missing"));

        CHECK(services->unlock("first_win"));
        CHECK(services->unlock("first_win")); // It already is: no second event
        CHECK(services->events().empty());    // Not before the next update
        const ServiceEvent event = only(*services);
        CHECK(event.kind == Kind::AchievementUnlocked);
        CHECK(event.name == "first_win");
        CHECK(fs::exists(folder.path / "services.json")); // At once
        services->update(0.0f);
        CHECK(services->events().empty());

        CHECK(services->addToStat("coins", 60.0));
        CHECK(!services->unlocked("rich"));
        services->update(1.0f);
        CHECK(readText(folder.path / "services.json").find("coins") == std::string::npos); // In a moment
        services->update(10.0f);
        CHECK(readText(folder.path / "services.json").find("coins") != std::string::npos);
        CHECK(services->addToStat("coins", 40.0)); // The goal of an achievement
        CHECK(only(*services).name == "rich");
        CHECK(services->setStat("time", 12.5));
        CHECK(!services->setStat("time", std::numeric_limits<double>::infinity()));
        CHECK(!services->setStat("", 1.0));
    } // What was missing, at the end

    const auto services = createLocalServices(descOf(folder.path));
    CHECK(services->unlocked("first_win"));
    CHECK(services->unlocked("rich"));
    CHECK(services->stat("coins") == 100.0);
    CHECK(services->stat("time") == 12.5);
    CHECK(services->stat("deaths") == 0.0);
    services->resetProgress();
    CHECK(!services->unlocked("rich"));
    CHECK(services->stat("coins") == 0.0);
}

TEST_CASE("Local services: a table of scores for those who play on this machine (#538)") {
    const Folder folder;
    auto services = createLocalServices(descOf(folder.path));
    const std::uint32_t first = services->submitScore("race", 500);
    ServiceEvent event = only(*services);
    CHECK(event.kind == Kind::ScoreSubmitted);
    CHECK((event.request == first && event.ok && event.name == "race" && event.rank == 1));
    for (int i = 0; i < 6; ++i) {
        services->setPlayerName("Player " + std::to_string(i));
        services->submitScore("race", 100 * i + 50);
    }
    services->setPlayerName("Ana");
    services->submitScore("race", 300); // Her best stays
    services->update(0.0f);
    REQUIRE(services->events().size() == 7);
    CHECK(services->events().back().rank == 2);

    const std::uint32_t top = services->requestScores("race", ScoreView::Top, 3);
    CHECK(top != first);
    event = only(*services);
    CHECK((event.kind == Kind::ScoresReceived && event.request == top && event.ok));
    REQUIRE(event.scores.size() == 3);
    CHECK(
        (event.scores[0].player == "Player 5" && event.scores[0].score == 550 && event.scores[0].rank == 1));
    CHECK((event.scores[1].player == "Ana" && event.scores[1].score == 500 && event.scores[1].self));
    CHECK(!event.scores[2].self);

    services->setPlayerName("Player 0"); // The last one: the three at the end
    services->requestScores("race", ScoreView::AroundPlayer, 3);
    event = only(*services);
    REQUIRE(event.scores.size() == 3);
    CHECK((event.scores[2].player == "Player 0" && event.scores[2].rank == 7 && event.scores[0].rank == 5));

    // Times: the shortest is the best. The first of two that are the same goes before
    services->submitScore("lap", 90, ScoreOrder::LowerIsBetter);
    services->setPlayerName("Ana");
    services->submitScore("lap", 80, ScoreOrder::LowerIsBetter);
    services->setPlayerName("Eva");
    services->submitScore("lap", 80, ScoreOrder::LowerIsBetter);
    services = nullptr;
    services = createLocalServices(descOf(folder.path));
    services->requestScores("lap");
    event = only(*services);
    REQUIRE(event.scores.size() == 3);
    CHECK(
        (event.scores[0].player == "Ana" && event.scores[1].player == "Eva" && event.scores[2].score == 90));
    services->submitScore("lap", 95, ScoreOrder::LowerIsBetter);
    CHECK(only(*services).rank == 1);

    services->requestScores("missing");
    CHECK(!only(*services).ok);
    services->requestScores("race", ScoreView::Top, -1);
    CHECK(only(*services).scores.empty());
}

TEST_CASE("Local services: files of the player, only inside of their folder (#538)") {
    const Folder folder;
    for (const bool onDisk : {true, false}) {
        CAPTURE(onDisk);
        const auto services = createLocalServices(descOf(onDisk ? folder.path : fs::path()));
        const std::vector<std::uint8_t> data = {0, 1, 255, 10, 13};
        CHECK(services->files().empty());
        CHECK(services->writeFile("saves/slot1.sav", data));
        CHECK(services->writeFile("options.json", {}));
        CHECK(services->files() == std::vector<std::string>{"options.json", "saves/slot1.sav"});
        CHECK(services->readFile("saves/slot1.sav") == data);
        CHECK(services->readFile("options.json") == std::vector<std::uint8_t>{});
        CHECK(services->writeFile("options.json", data));
        CHECK(services->readFile("options.json") == data);
        CHECK(!services->readFile("saves"));
        CHECK(!services->readFile("missing"));
        CHECK(services->deleteFile("options.json"));
        CHECK(!services->deleteFile("options.json"));
        for (const char* bad :
             {"", "/etc/x", "../x", "a/../../x", "a//b", "a/", "C:x", "a\\b", "x\n", "x.", ".", ".."}) {
            CAPTURE(bad);
            CHECK(!services->writeFile(bad, data));
            CHECK(!services->readFile(bad));
            CHECK(!services->deleteFile(bad));
        }
    }
    CHECK(!fs::exists(folder.path.parent_path() / "x"));
}

TEST_CASE("Local services: a broken file is put aside, and without a folder nothing is written (#538)") {
    const Folder folder;
    fs::create_directories(folder.path);
    for (const char* text : {"{\"format\":", "{\"format\": \"other\", \"version\": 1}", "[]"}) {
        std::ofstream(folder.path / "services.json") << text;
        const auto services = createLocalServices(descOf(folder.path));
        CHECK(readText(folder.path / "services.json.bad") == text);
        CHECK(services->unlock("first_win"));
        CHECK(services->sync());
        CHECK(json::parse(readText(folder.path / "services.json")));
    }
    // Parts of another type are as if they weren't there
    std::ofstream(folder.path / "services.json")
        << R"({"format": "mge-services", "version": 1, "stats": [1], "achievements": {"rich": "yes"},
               "scores": {"a": 3, "b": {"entries": [7, {"player": 1}]}}})";
    const auto odd = createLocalServices(descOf(folder.path));
    odd->requestScores("b");
    CHECK(only(*odd).scores.size() == 2);

    const auto services = createLocalServices(descOf({}));
    CHECK(services->unlock("first_win"));
    CHECK(services->sync());
    CHECK(services->unlocked("first_win"));

    // Every id is good if the game declares none
    CHECK(createLocalServices({})->unlock("anything"));
    CHECK(!createLocalServices({})->openOverlay(OverlayPage::Friends));
}

TEST_CASE("Platform services: local ones without the SDK of Steam (#538)") {
#ifndef MGE_TEST_STEAMWORKS
    std::string error;
    PlatformServicesDesc desc;
    desc.steamAppId = 480;
    CHECK(createSteamServices(desc, &error) == nullptr);
    CHECK(error.find("MGE_STEAMWORKS_SDK") != std::string::npos);
    CHECK(createPlatformServices(desc)->backend() == "local");
    CHECK(!restartThroughSteam(480));
#endif
}

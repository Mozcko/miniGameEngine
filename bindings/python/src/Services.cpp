// Platform services for Python (#538), like the C API's Services.cpp
#include "Base.h"

#include <mge/services/PlatformServices.h>

#include <nanobind/stl/optional.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/vector.h>

namespace mge::python {

    namespace nb = nanobind;

    namespace {
        struct PyServices {
            std::unique_ptr<mge::PlatformServices> services;

            mge::PlatformServices& get() const {
                if (!services) throw EngineError("PlatformServices: closed");
                return *services;
            }
        };

        void require(bool found, const char* what, const std::string& name) {
            if (!found) throw nb::key_error((std::string("there is no ") + what + " '" + name + "'").c_str());
        }
    } // namespace

    void initServices(nb::module_& m) {
        nb::enum_<mge::ScoreOrder>(m, "ScoreOrder")
            .value("HIGHER_IS_BETTER", mge::ScoreOrder::HigherIsBetter)
            .value("LOWER_IS_BETTER", mge::ScoreOrder::LowerIsBetter);
        nb::enum_<mge::ScoreView>(m, "ScoreView")
            .value("TOP", mge::ScoreView::Top)
            .value("AROUND_PLAYER", mge::ScoreView::AroundPlayer)
            .value("FRIENDS", mge::ScoreView::Friends);
        nb::enum_<mge::OverlayPage>(m, "OverlayPage")
            .value("FRIENDS", mge::OverlayPage::Friends)
            .value("ACHIEVEMENTS", mge::OverlayPage::Achievements)
            .value("COMMUNITY", mge::OverlayPage::Community)
            .value("SETTINGS", mge::OverlayPage::Settings);
        using Kind = mge::ServiceEvent::Kind;
        nb::enum_<Kind>(m, "ServiceEventKind")
            .value("ACHIEVEMENT_UNLOCKED", Kind::AchievementUnlocked)
            .value("SCORE_SUBMITTED", Kind::ScoreSubmitted)
            .value("SCORES_RECEIVED", Kind::ScoresReceived)
            .value("OVERLAY_SHOWN", Kind::OverlayShown)
            .value("OVERLAY_HIDDEN", Kind::OverlayHidden);

        nb::class_<mge::AchievementDesc>(m, "Achievement", "For PlatformServices.")
            .def(
                "__init__",
                [](mge::AchievementDesc* self, const std::string& id, const std::string& title,
                   const std::string& description, const std::string& stat,
                   double goal) { new (self) mge::AchievementDesc{id, title, description, stat, goal}; },
                nb::arg("id"), nb::arg("title") = "", nb::arg("description") = "", nb::arg("stat") = "",
                nb::arg("goal") = 0.0,
                "id: as in the store. stat: it unlocks by itself when this statistic reaches the goal.")
            .def_rw("id", &mge::AchievementDesc::id)
            .def_rw("title", &mge::AchievementDesc::title)
            .def_rw("description", &mge::AchievementDesc::description)
            .def_rw("stat", &mge::AchievementDesc::stat)
            .def_rw("goal", &mge::AchievementDesc::goal);
        nb::class_<mge::ScoreEntry>(m, "ScoreEntry", "A line of a leaderboard. rank: from 1.")
            .def_ro("rank", &mge::ScoreEntry::rank)
            .def_ro("score", &mge::ScoreEntry::score)
            .def_ro("player", &mge::ScoreEntry::player)
            .def_ro("is_self", &mge::ScoreEntry::self);
        nb::class_<mge::ServiceEvent>(
            m, "ServiceEvent",
            "What PlatformServices tells. name: the achievement or the board; request: "
            "what submit_score or request_scores returned; ok: False if it failed; rank: "
            "that of the player now, 0 = unknown.")
            .def_ro("kind", &mge::ServiceEvent::kind)
            .def_ro("name", &mge::ServiceEvent::name)
            .def_ro("request", &mge::ServiceEvent::request)
            .def_ro("ok", &mge::ServiceEvent::ok)
            .def_ro("rank", &mge::ServiceEvent::rank)
            .def_ro("scores", &mge::ServiceEvent::scores);

        nb::class_<PyServices>(
            m, "PlatformServices",
            "What a store gives a game: achievements, statistics, leaderboards, files in the "
            "cloud, presence and overlay. Behind them is Steam, if the engine was built with its "
            "SDK and it is running, or a folder of this machine.")
            .def(
                "__init__",
                [](PyServices* self, const std::string& directory,
                   const std::vector<mge::AchievementDesc>& achievements, const std::string& playerName,
                   const std::string& language, std::uint32_t steamAppId) {
                    mge::PlatformServicesDesc desc;
                    desc.directory = std::filesystem::u8path(directory);
                    desc.achievements = achievements;
                    desc.playerName = playerName;
                    desc.language = language;
                    desc.steamAppId = steamAppId;
                    new (self) PyServices{mge::createPlatformServices(desc)};
                },
                nb::arg("directory") = "", nb::arg("achievements") = std::vector<mge::AchievementDesc>{},
                nb::arg("player_name") = "Player", nb::arg("language") = "en", nb::arg("steam_app_id") = 0,
                "directory: for the local ones, usually in user_data_path; empty: nothing is kept. "
                "achievements: those of the game; none: every id is taken as good. steam_app_id: 0 = Steam "
                "isn't tried.")
            .def(
                "close", [](PyServices& self) { self.services.reset(); }, "Saves what is missing.")
            .def_prop_ro(
                "backend", [](const PyServices& self) { return std::string(self.get().backend()); },
                "'local' or 'steam'.")
            .def_prop_ro(
                "has_overlay", [](const PyServices& self) { return self.get().hasOverlay(); },
                "It shows its own messages, such as those of achievements; otherwise that is for the game.")
            .def(
                "update", [](PyServices& self, float dt) { self.get().update(dt); }, nb::arg("dt"),
                "Each frame. Collects what has happened and saves what has changed.")
            .def_prop_ro(
                "events", [](const PyServices& self) { return self.get().events(); }, "Of the last update.")
            .def_prop_ro("player_id", [](const PyServices& self) { return self.get().playerId(); })
            .def_prop_rw(
                "player_name", [](const PyServices& self) { return self.get().playerName(); },
                [](PyServices& self, const std::string& name) { self.get().setPlayerName(name); },
                "Only the local ones can be told.")
            .def_prop_ro(
                "language", [](const PyServices& self) { return self.get().language(); },
                "'en', 'es', 'pt-BR'...")
            .def(
                "unlock",
                [](PyServices& self, const std::string& id) {
                    require(self.get().unlock(id), "achievement", id);
                },
                nb::arg("achievement"), "Raises KeyError.")
            .def(
                "unlocked",
                [](const PyServices& self, const std::string& id) { return self.get().unlocked(id); },
                nb::arg("achievement"))
            .def(
                "reset_progress", [](PyServices& self) { self.get().resetProgress(); },
                "Locks the achievements again and puts the statistics at 0.")
            .def(
                "stat", [](const PyServices& self, const std::string& name) { return self.get().stat(name); },
                nb::arg("name"), "0 if it was never set.")
            .def(
                "set_stat",
                [](PyServices& self, const std::string& name, double value) {
                    require(self.get().setStat(name, value), "statistic", name);
                },
                nb::arg("name"), nb::arg("value"), "Raises KeyError.")
            .def(
                "add_to_stat",
                [](PyServices& self, const std::string& name, double by) {
                    require(self.get().addToStat(name, by), "statistic", name);
                },
                nb::arg("name"), nb::arg("by") = 1.0, "Raises KeyError.")
            .def(
                "submit_score",
                [](PyServices& self, const std::string& board, int score, mge::ScoreOrder order) {
                    return self.get().submitScore(board, score, order);
                },
                nb::arg("board"), nb::arg("score"), nb::arg("order") = mge::ScoreOrder::HigherIsBetter,
                "Each player has one entry, the best. The number of an event that comes later.")
            .def(
                "request_scores",
                [](PyServices& self, const std::string& board, mge::ScoreView view, int count) {
                    return self.get().requestScores(board, view, count);
                },
                nb::arg("board"), nb::arg("view") = mge::ScoreView::Top, nb::arg("count") = 10,
                "The number of an event that comes later.")
            .def(
                "write_file",
                [](PyServices& self, const std::string& name, const nb::bytes& data) {
                    const auto* bytes = reinterpret_cast<const std::uint8_t*>(data.c_str());
                    if (!self.get().writeFile(name, std::vector<std::uint8_t>(bytes, bytes + data.size())))
                        throw EngineError("Can't write " + name);
                },
                nb::arg("name"), nb::arg("data"),
                "Small files that follow the player to other machines, like 'saves/slot1.sav'. Raises "
                "EngineError.")
            .def(
                "read_file",
                [](const PyServices& self, const std::string& name) -> std::optional<nb::bytes> {
                    const auto data = self.get().readFile(name);
                    if (!data) return std::nullopt;
                    return nb::bytes(reinterpret_cast<const char*>(data->data()), data->size());
                },
                nb::arg("name"))
            .def(
                "delete_file",
                [](PyServices& self, const std::string& name) { return self.get().deleteFile(name); },
                nb::arg("name"), "False if there is none.")
            .def_prop_ro("files", [](const PyServices& self) { return self.get().files(); })
            .def(
                "set_presence",
                [](PyServices& self, const std::string& key, const std::string& value) {
                    self.get().setPresence(key, value);
                },
                nb::arg("key"), nb::arg("value"),
                "What friends see, by the keys of the store; empty: no more.")
            .def(
                "open_overlay",
                [](PyServices& self, mge::OverlayPage page) { return self.get().openOverlay(page); },
                nb::arg("page"), "False if there is none.")
            .def(
                "open_url", [](PyServices& self, const std::string& url) { return self.get().openUrl(url); },
                nb::arg("url"), "In the overlay; False if there is none.")
            .def(
                "sync", [](PyServices& self) { return self.get().sync(); },
                "Saves now; update does it, too, in a moment. False if it couldn't.");

        m.def("restart_through_steam", &mge::restartThroughSteam, nb::arg("app_id"),
              "At the start of the program: True = Steam is starting it again, quit.");
    }

} // namespace mge::python

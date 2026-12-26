#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// What a store gives a game (#538): achievements, statistics, leaderboards, files in the cloud, presence and
// overlay. The game uses one interface; behind it is Steam, or a folder of this machine with JSON files.
//
//     m_services = mge::createPlatformServices(desc);       // Steam if it's there; otherwise, the folder
//     m_services->addToStat("coins", 1);
//     m_services->unlock("first_win");
//     m_services->update(dt);                               // Each frame
//     for (const mge::ServiceEvent& event : m_services->events()) ...
//
// Main thread only.
namespace mge {

    struct AchievementDesc {
        std::string id; // As in the store
        std::string title;
        std::string description;
        // Unlocks by itself when this statistic reaches the goal. Empty: only with unlock()
        std::string stat;
        double goal = 0.0;
    };

    struct PlatformServicesDesc {
        // For the local ones. Usually userDataPath("Studio", "Game") / "services"; empty: nothing is kept
        std::filesystem::path directory;
        // Those of the game. Without any, every id is taken as good
        std::vector<AchievementDesc> achievements;
        std::string playerName = "Player"; // For the local ones
        std::string language = "en";
        std::uint32_t steamAppId = 0; // 0: Steam isn't tried
    };

    enum class ScoreOrder {
        HigherIsBetter,
        LowerIsBetter
    };
    enum class ScoreView {
        Top,
        AroundPlayer,
        Friends
    };

    struct ScoreEntry {
        int rank = 0; // From 1
        int score = 0;
        std::string player;
        bool self = false;
    };

    struct ServiceEvent {
        enum class Kind {
            AchievementUnlocked, // `name`
            ScoreSubmitted,      // Of `request`: `name` is the board, `rank` the player's one now
            ScoresReceived,      // Of `request`: `name` is the board, `scores`
            OverlayShown,        // A good moment for a pause
            OverlayHidden,
        };
        Kind kind = Kind::AchievementUnlocked;
        std::string name;
        std::uint32_t request = 0;
        bool ok = true; // false: the request failed (no connection, no such board...)
        int rank = 0;   // 0: unknown
        std::vector<ScoreEntry> scores;
    };

    enum class OverlayPage {
        Friends,
        Achievements,
        Community,
        Settings
    };

    class PlatformServices {
    public:
        virtual ~PlatformServices() = default;
        PlatformServices(const PlatformServices&) = delete;
        PlatformServices& operator=(const PlatformServices&) = delete;

        virtual std::string_view backend() const = 0; // "local" or "steam"
        // Shows its own messages, such as those of achievements. Without one, that's for the game
        virtual bool hasOverlay() const { return false; }

        // Each frame. Collects what has happened since the last one and saves what has changed
        void update(float dt);
        const std::vector<ServiceEvent>& events() const { return m_events; } // Of the last update

        virtual std::string playerId() const = 0;
        virtual std::string playerName() const = 0;
        virtual void setPlayerName(std::string_view /*name*/) {} // Only the local ones: who plays now
        virtual std::string language() const = 0;                // "en", "es", "pt-BR"...

        const std::vector<AchievementDesc>& achievements() const { return m_achievements; }
        const AchievementDesc* findAchievement(std::string_view id) const;
        // false: there is no such one, or the store refuses it. One that is already unlocked is fine
        bool unlock(std::string_view id);
        virtual bool unlocked(std::string_view id) const = 0;
        // For tests and for the options of a game: locks them again and puts the statistics at 0
        virtual void resetProgress() = 0;

        virtual double stat(std::string_view name) const = 0; // 0 if it was never set
        // Steam has integers and floats of 32 bits, as they are declared there. false: there is no such one
        bool setStat(std::string_view name, double value);
        bool addToStat(std::string_view name, double by) { return setStat(name, stat(name) + by); }

        // One entry for each player, the best. They take a while: an event with the number that this returns
        virtual std::uint32_t submitScore(std::string_view board, int score,
                                          ScoreOrder order = ScoreOrder::HigherIsBetter) = 0;
        virtual std::uint32_t requestScores(std::string_view board, ScoreView view = ScoreView::Top,
                                            int count = 10) = 0;

        // Small files that follow the player to other machines, such as saves. Names like "slot1.sav" or
        // "saves/slot1.sav"
        bool writeFile(std::string_view name, const std::vector<std::uint8_t>& data);
        std::optional<std::vector<std::uint8_t>> readFile(std::string_view name) const;
        bool deleteFile(std::string_view name);
        virtual std::vector<std::string> files() const = 0; // Sorted

        // What friends see, by the keys of the store (Steam: "steam_display", "status"...); empty: no more
        virtual void setPresence(std::string_view key, std::string_view value) = 0;

        // false: there is none
        virtual bool openOverlay(OverlayPage /*page*/) { return false; }
        virtual bool openUrl(const std::string& /*url*/) { return false; }

        // Saves now what has changed; update() does it, too, after a moment. false: it couldn't
        bool sync();

    protected:
        explicit PlatformServices(std::vector<AchievementDesc> achievements)
            : m_achievements(std::move(achievements)) {}

        virtual void onUpdate(float /*dt*/) {}
        virtual bool doUnlock(const std::string& id) = 0;
        virtual bool doSetStat(const std::string& name, double value) = 0;
        virtual bool doWriteFile(const std::string& name, const std::vector<std::uint8_t>& data) = 0;
        virtual std::optional<std::vector<std::uint8_t>> doReadFile(const std::string& name) const = 0;
        virtual bool doDeleteFile(const std::string& name) = 0;
        virtual bool doSync() = 0;

        void tell(ServiceEvent event) { m_pending.push_back(std::move(event)); }
        std::uint32_t nextRequest() { return ++m_lastRequest; }
        void setChanged() { m_changed = true; }

    private:
        std::vector<AchievementDesc> m_achievements;
        std::vector<ServiceEvent> m_events;
        std::vector<ServiceEvent> m_pending;
        std::uint32_t m_lastRequest = 0;
        bool m_changed = false;
        bool m_urgent = false; // Something that nobody wants to lose: an achievement
        float m_sinceSync = 0.0f;
    };

    // JSON and files in desc.directory. Never null
    std::unique_ptr<PlatformServices> createLocalServices(const PlatformServicesDesc& desc);
    // Null if the engine was built without the SDK of Steamworks (docs/BUILDING.md), or Steam isn't running
    std::unique_ptr<PlatformServices> createSteamServices(const PlatformServicesDesc& desc,
                                                          std::string* error = nullptr);
    // Steam with a steamAppId and if it's there; otherwise the local ones. Never null
    std::unique_ptr<PlatformServices> createPlatformServices(const PlatformServicesDesc& desc);

    // At the start of main(), for games of Steam: true if it was started without it, and Steam is starting it
    // again: quit. Always false without the SDK, and with a steam_appid.txt next to the program
    bool restartThroughSteam(std::uint32_t appId);

} // namespace mge

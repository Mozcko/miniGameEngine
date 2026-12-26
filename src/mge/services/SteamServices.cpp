// The services of Steam (#538), with the SDK of Steamworks (1.61 or newer): only built with
// -DMGE_STEAMWORKS_SDK=<folder>
#include <mge/services/PlatformServices.h>

#include <mge/core/Log.h>

#include <steam/steam_api.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace mge {

    namespace {
        // The API of Steam is one for the whole process
        bool steamInUse = false;

        std::string languageOf(const std::string& steam) {
            static const std::map<std::string, const char*> kCodes = {
                {"arabic", "ar"},       {"bulgarian", "bg"},  {"schinese", "zh-CN"}, {"tchinese", "zh-TW"},
                {"czech", "cs"},        {"danish", "da"},     {"dutch", "nl"},       {"english", "en"},
                {"finnish", "fi"},      {"french", "fr"},     {"german", "de"},      {"greek", "el"},
                {"hungarian", "hu"},    {"indonesian", "id"}, {"italian", "it"},     {"japanese", "ja"},
                {"koreana", "ko"},      {"norwegian", "no"},  {"polish", "pl"},      {"portuguese", "pt"},
                {"brazilian", "pt-BR"}, {"romanian", "ro"},   {"russian", "ru"},     {"spanish", "es"},
                {"latam", "es-419"},    {"swedish", "sv"},    {"thai", "th"},        {"turkish", "tr"},
                {"ukrainian", "uk"},    {"vietnamese", "vi"},
            };
            const auto found = kCodes.find(steam);
            return found == kCodes.end() ? "en" : found->second;
        }

        class SteamServices final : public PlatformServices {
        public:
            explicit SteamServices(const PlatformServicesDesc& desc)
                : PlatformServices(desc.achievements), m_overlay(this, &SteamServices::onOverlay) {
                if (SteamUtils()->GetAppID() != desc.steamAppId)
                    MGE_LOG_WARN("Services", "Steam runs this as app ", SteamUtils()->GetAppID(), ", not ",
                                 desc.steamAppId, " (steam_appid.txt?)");
            }
            ~SteamServices() override {
                sync();
                m_requests.clear();
                m_overlay.Unregister();
                SteamAPI_Shutdown();
                steamInUse = false;
            }

            std::string_view backend() const override { return "steam"; }
            bool hasOverlay() const override { return true; }
            std::string playerId() const override {
                return std::to_string(SteamUser()->GetSteamID().ConvertToUint64());
            }
            std::string playerName() const override { return SteamFriends()->GetPersonaName(); }
            std::string language() const override {
                return languageOf(SteamApps()->GetCurrentGameLanguage());
            }

            bool unlocked(std::string_view id) const override {
                bool achieved = false;
                return SteamUserStats()->GetAchievement(std::string(id).c_str(), &achieved) && achieved;
            }
            void resetProgress() override {
                SteamUserStats()->ResetAllStats(true);
                setChanged();
            }
            double stat(std::string_view name) const override {
                const std::string id(name);
                int32 whole = 0;
                if (SteamUserStats()->GetStat(id.c_str(), &whole)) return whole;
                float value = 0.0f;
                return SteamUserStats()->GetStat(id.c_str(), &value) ? static_cast<double>(value) : 0.0;
            }

            std::uint32_t submitScore(std::string_view board, int score, ScoreOrder order) override {
                Request& request = add(ServiceEvent::Kind::ScoreSubmitted, board);
                request.score = score;
                const auto method = order == ScoreOrder::LowerIsBetter ? k_ELeaderboardSortMethodAscending
                                                                       : k_ELeaderboardSortMethodDescending;
                request.find(SteamUserStats()->FindOrCreateLeaderboard(request.event.name.c_str(), method,
                                                                       k_ELeaderboardDisplayTypeNumeric));
                return request.event.request;
            }
            std::uint32_t requestScores(std::string_view board, ScoreView view, int count) override {
                Request& request = add(ServiceEvent::Kind::ScoresReceived, board);
                request.view = view;
                request.count = std::clamp(count, 1, 100); // What Steam gives at once
                request.find(SteamUserStats()->FindLeaderboard(request.event.name.c_str()));
                return request.event.request;
            }

            std::vector<std::string> files() const override {
                std::vector<std::string> names;
                const int32 count = SteamRemoteStorage()->GetFileCount();
                for (int32 i = 0; i < count; ++i) {
                    int32 size = 0;
                    names.emplace_back(SteamRemoteStorage()->GetFileNameAndSize(i, &size));
                }
                std::sort(names.begin(), names.end());
                return names;
            }

            void setPresence(std::string_view key, std::string_view value) override {
                SteamFriends()->SetRichPresence(std::string(key).c_str(), std::string(value).c_str());
            }
            bool openOverlay(OverlayPage page) override {
                const char* name = "friends";
                if (page == OverlayPage::Achievements) name = "achievements";
                if (page == OverlayPage::Community) name = "community";
                if (page == OverlayPage::Settings) name = "settings";
                if (!SteamUtils()->IsOverlayEnabled()) return false;
                SteamFriends()->ActivateGameOverlay(name);
                return true;
            }
            bool openUrl(const std::string& url) override {
                if (!SteamUtils()->IsOverlayEnabled()) return false;
                SteamFriends()->ActivateGameOverlayToWebPage(url.c_str());
                return true;
            }

        protected:
            void onUpdate(float /*dt*/) override {
                SteamAPI_RunCallbacks();
                for (const auto& request : m_requests)
                    if (request->done) tell(std::move(request->event));
                m_requests.erase(std::remove_if(m_requests.begin(), m_requests.end(),
                                                [](const auto& request) { return request->done; }),
                                 m_requests.end());
            }
            bool doUnlock(const std::string& id) override {
                return SteamUserStats()->SetAchievement(id.c_str());
            }
            bool doSetStat(const std::string& name, double value) override {
                int32 whole = 0;
                if (SteamUserStats()->GetStat(name.c_str(), &whole)) {
                    constexpr double kLowest = std::numeric_limits<int32>::min();
                    constexpr double kHighest = std::numeric_limits<int32>::max();
                    const double rounded = std::round(std::clamp(value, kLowest, kHighest));
                    return SteamUserStats()->SetStat(name.c_str(), static_cast<int32>(rounded));
                }
                return SteamUserStats()->SetStat(name.c_str(), static_cast<float>(value));
            }
            bool doWriteFile(const std::string& name, const std::vector<std::uint8_t>& data) override {
                if (data.size() > k_unMaxCloudFileChunkSize) return false;
                return SteamRemoteStorage()->FileWrite(name.c_str(), data.data(),
                                                       static_cast<int32>(data.size()));
            }
            std::optional<std::vector<std::uint8_t>> doReadFile(const std::string& name) const override {
                if (!SteamRemoteStorage()->FileExists(name.c_str())) return std::nullopt;
                const int32 size = std::max(SteamRemoteStorage()->GetFileSize(name.c_str()), 0);
                std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
                if (size > 0 && SteamRemoteStorage()->FileRead(name.c_str(), data.data(), size) != size)
                    return std::nullopt;
                return data;
            }
            bool doDeleteFile(const std::string& name) override {
                return SteamRemoteStorage()->FileDelete(name.c_str());
            }
            bool doSync() override { return SteamUserStats()->StoreStats(); }

        private:
            // First its board, then what was asked of it. Each answer comes in SteamAPI_RunCallbacks()
            struct Request {
                ServiceEvent event;
                int score = 0;
                int count = 0;
                ScoreView view = ScoreView::Top;
                bool done = false;
                CCallResult<Request, LeaderboardFindResult_t> found;
                CCallResult<Request, LeaderboardScoreUploaded_t> uploaded;
                CCallResult<Request, LeaderboardScoresDownloaded_t> downloaded;

                void fail() {
                    event.ok = false;
                    done = true;
                }
                void find(SteamAPICall_t call) {
                    if (call == k_uAPICallInvalid)
                        fail();
                    else
                        found.Set(call, this, &Request::onFound);
                }
                void onFound(LeaderboardFindResult_t* result, bool failed) {
                    if (failed || !result->m_bLeaderboardFound) return fail();
                    const SteamLeaderboard_t board = result->m_hSteamLeaderboard;
                    if (event.kind == ServiceEvent::Kind::ScoreSubmitted) {
                        const SteamAPICall_t call = SteamUserStats()->UploadLeaderboardScore(
                            board, k_ELeaderboardUploadScoreMethodKeepBest, score, nullptr, 0);
                        if (call == k_uAPICallInvalid) return fail();
                        uploaded.Set(call, this, &Request::onUploaded);
                        return;
                    }
                    auto wanted = k_ELeaderboardDataRequestGlobal;
                    int first = 1;
                    if (view == ScoreView::Friends) wanted = k_ELeaderboardDataRequestFriends;
                    if (view == ScoreView::AroundPlayer) {
                        wanted = k_ELeaderboardDataRequestGlobalAroundUser;
                        first = -(count / 2);
                    }
                    const SteamAPICall_t call =
                        SteamUserStats()->DownloadLeaderboardEntries(board, wanted, first, first + count - 1);
                    if (call == k_uAPICallInvalid) return fail();
                    downloaded.Set(call, this, &Request::onDownloaded);
                }
                void onUploaded(LeaderboardScoreUploaded_t* result, bool failed) {
                    if (failed || !result->m_bSuccess) return fail();
                    event.rank = result->m_nGlobalRankNew; // 0 if the old one was better: Steam doesn't say
                    done = true;
                }
                void onDownloaded(LeaderboardScoresDownloaded_t* result, bool failed) {
                    if (failed) return fail();
                    const CSteamID self = SteamUser()->GetSteamID();
                    // All the friends come, whatever was asked
                    const int entries = std::min(result->m_cEntryCount, count);
                    for (int i = 0; i < entries; ++i) {
                        LeaderboardEntry_t entry;
                        if (!SteamUserStats()->GetDownloadedLeaderboardEntry(
                                result->m_hSteamLeaderboardEntries, i, &entry, nullptr, 0))
                            continue;
                        ScoreEntry out;
                        out.rank = entry.m_nGlobalRank;
                        out.score = entry.m_nScore;
                        out.player = SteamFriends()->GetFriendPersonaName(entry.m_steamIDUser);
                        out.self = entry.m_steamIDUser == self;
                        event.scores.push_back(std::move(out));
                    }
                    done = true;
                }
            };

            Request& add(ServiceEvent::Kind kind, std::string_view board) {
                m_requests.push_back(std::make_unique<Request>());
                Request& request = *m_requests.back();
                request.event.kind = kind;
                request.event.name = board;
                request.event.request = nextRequest();
                return request;
            }
            void onOverlay(GameOverlayActivated_t* now) {
                ServiceEvent event;
                event.kind =
                    now->m_bActive ? ServiceEvent::Kind::OverlayShown : ServiceEvent::Kind::OverlayHidden;
                tell(std::move(event));
            }

            CCallback<SteamServices, GameOverlayActivated_t> m_overlay;
            std::vector<std::unique_ptr<Request>> m_requests; // Steam keeps pointers to them
        };
    } // namespace

    std::unique_ptr<PlatformServices> createSteamServices(const PlatformServicesDesc& desc,
                                                          std::string* error) {
        std::string why;
        if (steamInUse) {
            why = "it is already in use";
        } else {
            SteamErrMsg message = {};
            if (SteamAPI_InitEx(&message) == k_ESteamAPIInitResult_OK) {
                steamInUse = true;
                return std::make_unique<SteamServices>(desc);
            }
            why = message;
        }
        if (error) *error = why;
        return nullptr;
    }

    bool restartThroughSteam(std::uint32_t appId) {
        return SteamAPI_RestartAppIfNecessary(appId);
    }

} // namespace mge

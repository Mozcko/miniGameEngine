#include "steam/steam_api.h"

#include <algorithm>
#include <cstring>
#include <iterator>

FakeSteam& fakeSteam() {
    static FakeSteam steam;
    return steam;
}

namespace {
    template <typename Map> bool known(const Map& map, const char* key) {
        return map.find(key) != map.end();
    }
    SteamAPICall_t nextCall() {
        FakeSteam& steam = fakeSteam();
        ++steam.lastCall;
        steam.answers[steam.lastCall] = {};
        return steam.lastCall;
    }
    FakeSteam::Answer& answerOf(SteamAPICall_t call) {
        return fakeSteam().answers[call];
    }
    // Boards are known by their place in the list, from 1
    FakeSteam::Board& boardOf(SteamLeaderboard_t handle) {
        return std::next(fakeSteam().boards.begin(), static_cast<std::ptrdiff_t>(handle) - 1)->second;
    }
    std::vector<LeaderboardEntry_t> sorted(const FakeSteam::Board& board) {
        std::vector<LeaderboardEntry_t> entries;
        for (const auto& [player, score] : board.scores) entries.push_back({CSteamID(player), 0, score});
        std::stable_sort(entries.begin(), entries.end(), [&](const auto& a, const auto& b) {
            return board.lowerIsBetter ? a.m_nScore < b.m_nScore : a.m_nScore > b.m_nScore;
        });
        for (std::size_t i = 0; i < entries.size(); ++i) entries[i].m_nGlobalRank = static_cast<int32>(i) + 1;
        return entries;
    }
    int rankOf(const std::vector<LeaderboardEntry_t>& entries, CSteamID player) {
        for (const LeaderboardEntry_t& entry : entries)
            if (entry.m_steamIDUser == player) return entry.m_nGlobalRank;
        return 0;
    }
} // namespace

bool ISteamUserStats::GetStat(const char* name, int32* value) {
    if (!known(fakeSteam().wholeStats, name)) return false;
    *value = fakeSteam().wholeStats[name];
    return true;
}
bool ISteamUserStats::GetStat(const char* name, float* value) {
    if (!known(fakeSteam().floatStats, name)) return false;
    *value = fakeSteam().floatStats[name];
    return true;
}
bool ISteamUserStats::SetStat(const char* name, int32 value) {
    if (!known(fakeSteam().wholeStats, name)) return false;
    fakeSteam().wholeStats[name] = value;
    return true;
}
bool ISteamUserStats::SetStat(const char* name, float value) {
    if (!known(fakeSteam().floatStats, name)) return false;
    fakeSteam().floatStats[name] = value;
    return true;
}
bool ISteamUserStats::GetAchievement(const char* name, bool* achieved) {
    if (!known(fakeSteam().achievements, name)) return false;
    *achieved = fakeSteam().achievements[name];
    return true;
}
bool ISteamUserStats::SetAchievement(const char* name) {
    if (!known(fakeSteam().achievements, name)) return false;
    fakeSteam().achievements[name] = true;
    return true;
}
bool ISteamUserStats::StoreStats() {
    ++fakeSteam().stores;
    return true;
}
bool ISteamUserStats::ResetAllStats(bool achievementsToo) {
    for (auto& [name, value] : fakeSteam().wholeStats) value = 0;
    for (auto& [name, value] : fakeSteam().floatStats) value = 0.0f;
    if (achievementsToo)
        for (auto& [name, achieved] : fakeSteam().achievements) achieved = false;
    return true;
}

SteamAPICall_t ISteamUserStats::FindOrCreateLeaderboard(const char* name, ELeaderboardSortMethod sort,
                                                        ELeaderboardDisplayType /*display*/) {
    if (!known(fakeSteam().boards, name))
        fakeSteam().boards[name].lowerIsBetter = sort == k_ELeaderboardSortMethodAscending;
    return FindLeaderboard(name);
}
SteamAPICall_t ISteamUserStats::FindLeaderboard(const char* name) {
    const SteamAPICall_t call = nextCall();
    FakeSteam::Answer& answer = answerOf(call);
    const auto board = fakeSteam().boards.find(name);
    if (board != fakeSteam().boards.end()) {
        answer.found.m_bLeaderboardFound = 1;
        answer.found.m_hSteamLeaderboard =
            static_cast<SteamLeaderboard_t>(std::distance(fakeSteam().boards.begin(), board)) + 1;
    }
    return call;
}
SteamAPICall_t ISteamUserStats::UploadLeaderboardScore(SteamLeaderboard_t board,
                                                       ELeaderboardUploadScoreMethod /*method*/, int32 score,
                                                       const int32* /*details*/, int /*detailCount*/) {
    FakeSteam::Board& found = boardOf(board);
    const uint64 self = SteamUser()->GetSteamID().ConvertToUint64();
    const auto old = found.scores.find(self);
    if (old == found.scores.end() || (found.lowerIsBetter ? score < old->second : score > old->second))
        found.scores[self] = score;
    const SteamAPICall_t call = nextCall();
    FakeSteam::Answer& answer = answerOf(call);
    answer.uploaded.m_bSuccess = 1;
    answer.uploaded.m_nGlobalRankNew = rankOf(sorted(found), CSteamID(self));
    answer.kind = FakeSteam::Answer::Kind::Uploaded;
    return call;
}
SteamAPICall_t ISteamUserStats::DownloadLeaderboardEntries(SteamLeaderboard_t board,
                                                           ELeaderboardDataRequest request, int first,
                                                           int last) {
    const std::vector<LeaderboardEntry_t> all = sorted(boardOf(board));
    if (request == k_ELeaderboardDataRequestGlobalAroundUser) {
        const int self = rankOf(all, SteamUser()->GetSteamID());
        first += self;
        last += self;
    }
    std::vector<LeaderboardEntry_t> wanted;
    for (const LeaderboardEntry_t& entry : all) {
        const bool isFriend = entry.m_steamIDUser.ConvertToUint64() != fakeSteam().players.rbegin()->first;
        if (request == k_ELeaderboardDataRequestFriends
                ? isFriend
                : entry.m_nGlobalRank >= first && entry.m_nGlobalRank <= last)
            wanted.push_back(entry);
    }
    const SteamAPICall_t call = nextCall();
    FakeSteam::Answer& answer = answerOf(call);
    answer.downloaded.m_cEntryCount = static_cast<int>(wanted.size());
    answer.downloaded.m_hSteamLeaderboardEntries = fakeSteam().downloads.size();
    answer.kind = FakeSteam::Answer::Kind::Downloaded;
    fakeSteam().downloads.push_back(std::move(wanted));
    return call;
}
bool ISteamUserStats::GetDownloadedLeaderboardEntry(SteamLeaderboardEntries_t entries, int index,
                                                    LeaderboardEntry_t* entry, int32* /*details*/,
                                                    int /*maxDetails*/) {
    *entry = fakeSteam().downloads[entries][static_cast<std::size_t>(index)];
    return true;
}

const char* ISteamFriends::GetPersonaName() {
    return fakeSteam().players.begin()->second.c_str();
}
const char* ISteamFriends::GetFriendPersonaName(CSteamID player) {
    return fakeSteam().players[player.ConvertToUint64()].c_str();
}
bool ISteamFriends::SetRichPresence(const char* key, const char* value) {
    if (*value)
        fakeSteam().presence[key] = value;
    else
        fakeSteam().presence.erase(key);
    return true;
}
void ISteamFriends::ActivateGameOverlay(const char* page) {
    fakeSteam().overlay = page;
}
void ISteamFriends::ActivateGameOverlayToWebPage(const char* url) {
    fakeSteam().overlay = url;
}
CSteamID ISteamUser::GetSteamID() {
    return CSteamID(fakeSteam().players.begin()->first);
}
uint32 ISteamUtils::GetAppID() {
    return fakeSteam().app;
}
bool ISteamUtils::IsOverlayEnabled() {
    return true;
}
const char* ISteamApps::GetCurrentGameLanguage() {
    return fakeSteam().language.c_str();
}

bool ISteamRemoteStorage::FileWrite(const char* name, const void* data, int32 size) {
    fakeSteam().files[name].assign(static_cast<const char*>(data), static_cast<std::size_t>(size));
    return true;
}
int32 ISteamRemoteStorage::FileRead(const char* name, void* data, int32 size) {
    const std::string& file = fakeSteam().files[name];
    const std::size_t bytes = std::min(file.size(), static_cast<std::size_t>(size));
    std::memcpy(data, file.data(), bytes);
    return static_cast<int32>(bytes);
}
bool ISteamRemoteStorage::FileDelete(const char* name) {
    return fakeSteam().files.erase(name) != 0;
}
bool ISteamRemoteStorage::FileExists(const char* name) {
    return known(fakeSteam().files, name);
}
int32 ISteamRemoteStorage::GetFileSize(const char* name) {
    return FileExists(name) ? static_cast<int32>(fakeSteam().files[name].size()) : 0;
}
int32 ISteamRemoteStorage::GetFileCount() {
    return static_cast<int32>(fakeSteam().files.size());
}
const char* ISteamRemoteStorage::GetFileNameAndSize(int index, int32* size) {
    const auto file = std::next(fakeSteam().files.begin(), index);
    *size = static_cast<int32>(file->second.size());
    return file->first.c_str();
}

#define FAKE_INTERFACE(type)                                                                                 \
    I##type* type() {                                                                                        \
        static I##type instance;                                                                             \
        return fakeSteam().initialized ? &instance : nullptr;                                                \
    }
FAKE_INTERFACE(SteamUserStats)
FAKE_INTERFACE(SteamFriends)
FAKE_INTERFACE(SteamUser)
FAKE_INTERFACE(SteamUtils)
FAKE_INTERFACE(SteamApps)
FAKE_INTERFACE(SteamRemoteStorage)

ESteamAPIInitResult SteamAPI_InitEx(SteamErrMsg* message) {
    if (!fakeSteam().client) {
        std::strcpy(*message, "no client");
        return k_ESteamAPIInitResult_NoSteamClient;
    }
    fakeSteam().initialized = true;
    return k_ESteamAPIInitResult_OK;
}
void SteamAPI_Shutdown() {
    fakeSteam().initialized = false;
}
void SteamAPI_RunCallbacks() {
    FakeSteam& steam = fakeSteam();
    if (steam.overlayNews >= 0 && steam.overlayListener) {
        GameOverlayActivated_t now{static_cast<uint8>(steam.overlayNews)};
        steam.overlayNews = -1;
        steam.tellOverlay(steam.overlayListener, &now);
    }
    // Those of the calls that are made meanwhile are for the next time
    std::vector<SteamAPICall_t> ready;
    for (const auto& [call, answer] : steam.answers) ready.push_back(call);
    for (const SteamAPICall_t call : ready) {
        FakeSteam::Answer answer = steam.answers[call];
        steam.answers.erase(call);
        void* result = &answer.found;
        if (answer.kind == FakeSteam::Answer::Kind::Uploaded) result = &answer.uploaded;
        if (answer.kind == FakeSteam::Answer::Kind::Downloaded) result = &answer.downloaded;
        if (answer.deliver) answer.deliver(answer.object, result, !steam.online);
    }
}
bool SteamAPI_RestartAppIfNecessary(uint32 app) {
    return app != fakeSteam().app;
}

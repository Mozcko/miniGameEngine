#pragma once

// An imitation of the part of the SDK of Steamworks that SteamServices.cpp uses (#538), written for these
// tests: the same names and arguments, and answers that arrive only in SteamAPI_RunCallbacks(), as in the
// real one. What Steam "has" is in fakeSteam()
// NOLINTBEGIN(readability-identifier-naming): the names of the SDK
#include <cstdint>
#include <map>
#include <string>
#include <vector>

using int32 = std::int32_t;
using uint8 = std::uint8_t;
using uint32 = std::uint32_t;
using uint64 = std::uint64_t;
using SteamAPICall_t = uint64;
using SteamLeaderboard_t = uint64;
using SteamLeaderboardEntries_t = uint64;
using SteamErrMsg = char[1024];

constexpr SteamAPICall_t k_uAPICallInvalid = 0;
constexpr uint32 k_unMaxCloudFileChunkSize = 100 * 1024 * 1024;

enum ESteamAPIInitResult {
    k_ESteamAPIInitResult_OK = 0,
    k_ESteamAPIInitResult_NoSteamClient = 2
};
enum ELeaderboardSortMethod {
    k_ELeaderboardSortMethodAscending = 1,
    k_ELeaderboardSortMethodDescending = 2
};
enum ELeaderboardDisplayType {
    k_ELeaderboardDisplayTypeNumeric = 1
};
enum ELeaderboardUploadScoreMethod {
    k_ELeaderboardUploadScoreMethodKeepBest = 1
};
enum ELeaderboardDataRequest {
    k_ELeaderboardDataRequestGlobal = 0,
    k_ELeaderboardDataRequestGlobalAroundUser = 1,
    k_ELeaderboardDataRequestFriends = 2,
};

class CSteamID {
public:
    CSteamID() = default;
    explicit CSteamID(uint64 id) : m_id(id) {}
    uint64 ConvertToUint64() const { return m_id; }
    bool operator==(const CSteamID& other) const { return m_id == other.m_id; }

private:
    uint64 m_id = 0;
};

struct LeaderboardEntry_t {
    CSteamID m_steamIDUser;
    int32 m_nGlobalRank;
    int32 m_nScore;
};
struct LeaderboardFindResult_t {
    SteamLeaderboard_t m_hSteamLeaderboard;
    uint8 m_bLeaderboardFound;
};
struct LeaderboardScoreUploaded_t {
    uint8 m_bSuccess;
    int m_nGlobalRankNew;
};
struct LeaderboardScoresDownloaded_t {
    SteamLeaderboardEntries_t m_hSteamLeaderboardEntries;
    int m_cEntryCount;
};
struct GameOverlayActivated_t {
    uint8 m_bActive;
};

struct FakeSteam {
    struct Board {
        bool lowerIsBetter = false;
        std::map<uint64, int32> scores; // By player
    };
    bool client = true;
    bool initialized = false;
    bool online = true; // Otherwise answers arrive as failed
    uint32 app = 480;
    std::string language = "latam";
    std::map<uint64, std::string> players; // The first is the one who plays; all are friends but the last
    std::map<std::string, bool> achievements;
    std::map<std::string, int32> wholeStats;
    std::map<std::string, float> floatStats;
    int stores = 0; // Calls to StoreStats
    std::map<std::string, Board> boards;
    std::map<std::string, std::string> files;
    std::map<std::string, std::string> presence;
    std::string overlay;  // The last page that was opened
    int overlayNews = -1; // 0 or 1: to tell in the next SteamAPI_RunCallbacks

    // Behind the calls
    struct Answer {
        enum class Kind {
            Found,
            Uploaded,
            Downloaded
        };
        Kind kind = Kind::Found;
        void* object = nullptr;
        void (*deliver)(void* object, void* result, bool failed) = nullptr;
        LeaderboardFindResult_t found{};
        LeaderboardScoreUploaded_t uploaded{};
        LeaderboardScoresDownloaded_t downloaded{};
    };
    std::map<SteamAPICall_t, Answer> answers;
    SteamAPICall_t lastCall = 0;
    std::vector<std::vector<LeaderboardEntry_t>> downloads;
    void* overlayListener = nullptr;
    void (*tellOverlay)(void* listener, GameOverlayActivated_t* now) = nullptr;
};
FakeSteam& fakeSteam();

template <class T, class P> class CCallResult {
public:
    using func_t = void (T::*)(P*, bool);
    CCallResult() = default;
    CCallResult(const CCallResult&) = delete;
    CCallResult& operator=(const CCallResult&) = delete;
    ~CCallResult() { fakeSteam().answers.erase(m_call); }
    void Set(SteamAPICall_t call, T* object, func_t function) {
        m_call = call;
        m_object = object;
        m_function = function;
        FakeSteam::Answer& answer = fakeSteam().answers[call];
        answer.object = this;
        answer.deliver = [](void* self, void* result, bool failed) {
            auto* call_result = static_cast<CCallResult*>(self);
            (call_result->m_object->*call_result->m_function)(static_cast<P*>(result), failed);
        };
    }

private:
    SteamAPICall_t m_call = 0;
    T* m_object = nullptr;
    func_t m_function = nullptr;
};

template <class T, class P> class CCallback {
public:
    using func_t = void (T::*)(P*);
    CCallback(T* object, func_t function) : m_object(object), m_function(function) {
        fakeSteam().overlayListener = this;
        fakeSteam().tellOverlay = [](void* self, GameOverlayActivated_t* now) {
            auto* callback = static_cast<CCallback*>(self);
            (callback->m_object->*callback->m_function)(now);
        };
    }
    void Unregister() { fakeSteam().overlayListener = nullptr; }

private:
    T* m_object;
    func_t m_function;
};

struct ISteamUserStats {
    bool GetStat(const char* name, int32* value);
    bool GetStat(const char* name, float* value);
    bool SetStat(const char* name, int32 value);
    bool SetStat(const char* name, float value);
    bool GetAchievement(const char* name, bool* achieved);
    bool SetAchievement(const char* name);
    bool StoreStats();
    bool ResetAllStats(bool achievementsToo);
    SteamAPICall_t FindOrCreateLeaderboard(const char* name, ELeaderboardSortMethod sort,
                                           ELeaderboardDisplayType display);
    SteamAPICall_t FindLeaderboard(const char* name);
    SteamAPICall_t UploadLeaderboardScore(SteamLeaderboard_t board, ELeaderboardUploadScoreMethod method,
                                          int32 score, const int32* details, int detailCount);
    SteamAPICall_t DownloadLeaderboardEntries(SteamLeaderboard_t board, ELeaderboardDataRequest request,
                                              int first, int last);
    bool GetDownloadedLeaderboardEntry(SteamLeaderboardEntries_t entries, int index,
                                       LeaderboardEntry_t* entry, int32* details, int maxDetails);
};
struct ISteamFriends {
    const char* GetPersonaName();
    const char* GetFriendPersonaName(CSteamID player);
    bool SetRichPresence(const char* key, const char* value);
    void ActivateGameOverlay(const char* page);
    void ActivateGameOverlayToWebPage(const char* url);
};
struct ISteamUser {
    CSteamID GetSteamID();
};
struct ISteamUtils {
    uint32 GetAppID();
    bool IsOverlayEnabled();
};
struct ISteamApps {
    const char* GetCurrentGameLanguage();
};
struct ISteamRemoteStorage {
    bool FileWrite(const char* name, const void* data, int32 size);
    int32 FileRead(const char* name, void* data, int32 size);
    bool FileDelete(const char* name);
    bool FileExists(const char* name);
    int32 GetFileSize(const char* name);
    int32 GetFileCount();
    const char* GetFileNameAndSize(int index, int32* size);
};

ISteamUserStats* SteamUserStats();
ISteamFriends* SteamFriends();
ISteamUser* SteamUser();
ISteamUtils* SteamUtils();
ISteamApps* SteamApps();
ISteamRemoteStorage* SteamRemoteStorage();

ESteamAPIInitResult SteamAPI_InitEx(SteamErrMsg* message);
void SteamAPI_Shutdown();
void SteamAPI_RunCallbacks();
bool SteamAPI_RestartAppIfNecessary(uint32 app);
// NOLINTEND(readability-identifier-naming)

// What a store gives a game (#538): achievements, statistics, leaderboards, files in the cloud, presence and overlay.
using System.Runtime.InteropServices;
using Mge.Interop;

namespace Mge;

/// <summary>Id: as in the store. Stat: it unlocks by itself when this statistic reaches the goal.</summary>
public sealed record Achievement(string Id, string Title = "", string Description = "", string Stat = "", double Goal = 0);

public enum ScoreOrder { HigherIsBetter = 0, LowerIsBetter = 1 }
public enum ScoreView { Top = 0, AroundPlayer = 1, Friends = 2 }
public enum OverlayPage { Friends = 0, Achievements = 1, Community = 2, Settings = 3 }

public enum ServiceEventKind
{
    AchievementUnlocked = 0,
    ScoreSubmitted = 1,
    ScoresReceived = 2,
    /// <summary>A good moment for a pause.</summary>
    OverlayShown = 3,
    OverlayHidden = 4,
}

/// <summary>Rank: from 1.</summary>
public readonly record struct ScoreEntry(int Rank, int Score, string Player, bool Self);

/// <summary>Name: the achievement or the board. Request: what SubmitScore or RequestScores returned. Ok: false if it
/// failed. Rank: that of the player now, 0 = unknown.</summary>
public sealed record ServiceEvent(ServiceEventKind Kind, string Name, uint Request, bool Ok, int Rank,
    IReadOnlyList<ScoreEntry> Scores);

/// <summary>Behind them is Steam, if the engine was built with its SDK and it is running, or a folder of this machine.
/// They don't need an App; main thread only. Dispose saves what is missing.</summary>
public sealed unsafe class PlatformServices : SafeHandle
{
    /// <summary>directory: for the local ones, usually in App.UserDataPath; null: nothing is kept. achievements: those of
    /// the game; none: every id is taken as good. steamAppId: 0, Steam isn't tried.</summary>
    public PlatformServices(string? directory = null, IReadOnlyList<Achievement>? achievements = null,
        string playerName = "Player", string language = "en", uint steamAppId = 0) : base(0, true)
    {
        var strings = new List<nint>();
        nint Text(string? text)
        {
            strings.Add(Marshal.StringToCoTaskMemUTF8(text));
            return strings[^1];
        }
        try
        {
            var native = new NativeAchievement[achievements?.Count ?? 0];
            for (var i = 0; i < native.Length; i++)
            {
                var a = achievements![i];
                native[i] = new NativeAchievement
                {
                    Id = Text(a.Id),
                    Title = Text(a.Title),
                    Description = Text(a.Description),
                    Stat = Text(a.Stat),
                    Goal = a.Goal,
                };
            }
            fixed (NativeAchievement* list = native)
            {
                NativeServicesParams parameters;
                Native.ServicesParamsDefault(&parameters);
                parameters.Directory = Text(directory);
                parameters.Achievements = list;
                parameters.AchievementCount = native.Length;
                parameters.PlayerName = Text(playerName);
                parameters.Language = Text(language);
                parameters.SteamAppId = steamAppId;
                SetHandle(Native.ServicesCreate(&parameters));
            }
        }
        finally
        {
            foreach (var text in strings) Marshal.FreeCoTaskMem(text);
        }
        if (IsInvalid) throw App.LastError(-2);
    }
    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.ServicesDestroy(handle);
        return true;
    }
    private static string Text(nint raw) => Marshal.PtrToStringUTF8(raw) ?? "";

    /// <summary>At the start of Main: true = Steam is starting the game again, quit.</summary>
    public static bool RestartThroughSteam(uint appId) => Native.RestartThroughSteam(appId);

    /// <summary>"local" or "steam".</summary>
    public string Backend => Text(Native.ServicesBackend(handle));
    /// <summary>It shows its own messages, such as those of achievements; otherwise that is for the game.</summary>
    public bool HasOverlay => Native.ServicesHasOverlay(handle);

    /// <summary>Each frame: what has happened since the last one. Also saves what has changed.</summary>
    public ServiceEvent[] Update(float dt)
    {
        Native.ServicesUpdate(handle, dt);
        var events = new ServiceEvent[Native.ServicesEventCount(handle)];
        for (var i = 0; i < events.Length; i++)
        {
            NativeServiceEvent e;
            Native.ServicesGetEvent(handle, i, &e);
            var scores = new ScoreEntry[e.ScoreCount];
            for (var j = 0; j < scores.Length; j++)
            {
                NativeScoreEntry s;
                Native.ServicesGetScore(handle, i, j, &s);
                scores[j] = new ScoreEntry(s.Rank, s.Score, Text(s.Player), s.Self != 0);
            }
            events[i] = new ServiceEvent((ServiceEventKind)e.Kind, Text(e.Name), e.Request, e.Ok != 0, e.Rank, scores);
        }
        return events;
    }

    public string PlayerId => Text(Native.ServicesPlayerId(handle));
    /// <summary>Only the local ones can be told.</summary>
    public string PlayerName
    {
        get => Text(Native.ServicesPlayerName(handle));
        set => Native.ServicesSetPlayerName(handle, value);
    }
    /// <summary>"en", "es", "pt-BR"...</summary>
    public string Language => Text(Native.ServicesLanguage(handle));

    /// <summary>Throws if there is no such one.</summary>
    public void Unlock(string achievement) => App.Check(Native.ServicesUnlock(handle, achievement));
    public bool Unlocked(string achievement) => Native.ServicesUnlocked(handle, achievement);
    /// <summary>Locks the achievements again and puts the statistics at 0.</summary>
    public void ResetProgress() => Native.ServicesResetProgress(handle);
    /// <summary>0 if it was never set.</summary>
    public double Stat(string name) => Native.ServicesStat(handle, name);
    public void SetStat(string name, double value) => App.Check(Native.ServicesSetStat(handle, name, value));
    public void AddToStat(string name, double by = 1) => App.Check(Native.ServicesAddToStat(handle, name, by));

    /// <summary>Each player has one entry, the best. The number of an event that comes later; 0 without a board.</summary>
    public uint SubmitScore(string board, int score, ScoreOrder order = ScoreOrder.HigherIsBetter) =>
        Native.ServicesSubmitScore(handle, board, score, (int)order);
    /// <summary>The number of an event that comes later; 0 without a board.</summary>
    public uint RequestScores(string board, ScoreView view = ScoreView.Top, int count = 10) =>
        Native.ServicesRequestScores(handle, board, (int)view, count);

    /// <summary>Small files that follow the player to other machines: "saves/slot1.sav".</summary>
    public void WriteFile(string name, ReadOnlySpan<byte> data)
    {
        fixed (byte* bytes = data) App.Check(Native.ServicesWriteFile(handle, name, bytes, (nuint)data.Length));
    }
    /// <summary>null: there is none.</summary>
    public byte[]? ReadFile(string name)
    {
        var data = Native.ServicesReadFile(handle, name, out var size);
        return data is null ? null : new ReadOnlySpan<byte>(data, (int)size).ToArray();
    }
    /// <summary>false: there is none.</summary>
    public bool DeleteFile(string name) => Native.ServicesDeleteFile(handle, name) == 0;
    public string[] Files
    {
        get
        {
            var files = new string[Native.ServicesFileCount(handle)];
            for (var i = 0; i < files.Length; i++) files[i] = Text(Native.ServicesFileName(handle, i));
            return files;
        }
    }

    /// <summary>What friends see, by the keys of the store; null: no more.</summary>
    public void SetPresence(string key, string? value) => Native.ServicesSetPresence(handle, key, value);
    /// <summary>false: there is none.</summary>
    public bool OpenOverlay(OverlayPage page) => Native.ServicesOpenOverlay(handle, (int)page);
    /// <summary>In the overlay; false: there is none.</summary>
    public bool OpenUrl(string url) => Native.ServicesOpenUrl(handle, url);
    /// <summary>Saves now; Update does it, too, in a moment.</summary>
    public void Sync() => App.Check(Native.ServicesSync(handle));
}

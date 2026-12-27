// C declarations of platform services (#538); see Services.cs
using System.Runtime.InteropServices;

namespace Mge.Interop;

[StructLayout(LayoutKind.Sequential)]
public struct NativeAchievement
{
    public nint Id, Title, Description, Stat;
    public double Goal;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeServicesParams
{
    public nuint StructSize;
    public nint Directory;
    public NativeAchievement* Achievements;
    public int AchievementCount;
    public nint PlayerName, Language;
    public uint SteamAppId;
}

[StructLayout(LayoutKind.Sequential)]
public struct NativeServiceEvent
{
    public int Kind;
    public nint Name;
    public uint Request;
    public byte Ok; // C bool
    public int Rank, ScoreCount;
}

[StructLayout(LayoutKind.Sequential)]
public struct NativeScoreEntry
{
    public int Rank, Score;
    public nint Player;
    public byte Self; // C bool
}

public static unsafe partial class Native
{
    [LibraryImport(Library, EntryPoint = "mge_services_params_default")] public static partial void ServicesParamsDefault(NativeServicesParams* parameters);
    [LibraryImport(Library, EntryPoint = "mge_services_create")] public static partial nint ServicesCreate(NativeServicesParams* parameters);
    [LibraryImport(Library, EntryPoint = "mge_services_destroy")] public static partial void ServicesDestroy(nint services);
    [LibraryImport(Library, EntryPoint = "mge_services_backend")] public static partial nint ServicesBackend(nint services);
    [LibraryImport(Library, EntryPoint = "mge_services_has_overlay")][return: MarshalAs(UnmanagedType.U1)] public static partial bool ServicesHasOverlay(nint services);
    [LibraryImport(Library, EntryPoint = "mge_services_update")] public static partial void ServicesUpdate(nint services, float dt);
    [LibraryImport(Library, EntryPoint = "mge_services_event_count")] public static partial int ServicesEventCount(nint services);
    [LibraryImport(Library, EntryPoint = "mge_services_get_event")][return: MarshalAs(UnmanagedType.U1)] public static partial bool ServicesGetEvent(nint services, int index, NativeServiceEvent* value);
    [LibraryImport(Library, EntryPoint = "mge_services_get_score")][return: MarshalAs(UnmanagedType.U1)] public static partial bool ServicesGetScore(nint services, int eventIndex, int index, NativeScoreEntry* value);
    [LibraryImport(Library, EntryPoint = "mge_services_player_id")] public static partial nint ServicesPlayerId(nint services);
    [LibraryImport(Library, EntryPoint = "mge_services_player_name")] public static partial nint ServicesPlayerName(nint services);
    [LibraryImport(Library, EntryPoint = "mge_services_language")] public static partial nint ServicesLanguage(nint services);
    [LibraryImport(Library, EntryPoint = "mge_services_set_player_name", StringMarshalling = StringMarshalling.Utf8)] public static partial void ServicesSetPlayerName(nint services, string name);
    [LibraryImport(Library, EntryPoint = "mge_services_unlock", StringMarshalling = StringMarshalling.Utf8)] public static partial int ServicesUnlock(nint services, string achievement);
    [LibraryImport(Library, EntryPoint = "mge_services_unlocked", StringMarshalling = StringMarshalling.Utf8)][return: MarshalAs(UnmanagedType.U1)] public static partial bool ServicesUnlocked(nint services, string achievement);
    [LibraryImport(Library, EntryPoint = "mge_services_reset_progress")] public static partial void ServicesResetProgress(nint services);
    [LibraryImport(Library, EntryPoint = "mge_services_stat", StringMarshalling = StringMarshalling.Utf8)] public static partial double ServicesStat(nint services, string name);
    [LibraryImport(Library, EntryPoint = "mge_services_set_stat", StringMarshalling = StringMarshalling.Utf8)] public static partial int ServicesSetStat(nint services, string name, double value);
    [LibraryImport(Library, EntryPoint = "mge_services_add_to_stat", StringMarshalling = StringMarshalling.Utf8)] public static partial int ServicesAddToStat(nint services, string name, double by);
    [LibraryImport(Library, EntryPoint = "mge_services_submit_score", StringMarshalling = StringMarshalling.Utf8)] public static partial uint ServicesSubmitScore(nint services, string board, int score, int order);
    [LibraryImport(Library, EntryPoint = "mge_services_request_scores", StringMarshalling = StringMarshalling.Utf8)] public static partial uint ServicesRequestScores(nint services, string board, int view, int count);
    [LibraryImport(Library, EntryPoint = "mge_services_write_file", StringMarshalling = StringMarshalling.Utf8)] public static partial int ServicesWriteFile(nint services, string name, byte* data, nuint size);
    [LibraryImport(Library, EntryPoint = "mge_services_read_file", StringMarshalling = StringMarshalling.Utf8)] public static partial byte* ServicesReadFile(nint services, string name, out nuint size);
    [LibraryImport(Library, EntryPoint = "mge_services_delete_file", StringMarshalling = StringMarshalling.Utf8)] public static partial int ServicesDeleteFile(nint services, string name);
    [LibraryImport(Library, EntryPoint = "mge_services_file_count")] public static partial int ServicesFileCount(nint services);
    [LibraryImport(Library, EntryPoint = "mge_services_file_name")] public static partial nint ServicesFileName(nint services, int index);
    [LibraryImport(Library, EntryPoint = "mge_services_set_presence", StringMarshalling = StringMarshalling.Utf8)] public static partial void ServicesSetPresence(nint services, string key, string? value);
    [LibraryImport(Library, EntryPoint = "mge_services_open_overlay")][return: MarshalAs(UnmanagedType.U1)] public static partial bool ServicesOpenOverlay(nint services, int page);
    [LibraryImport(Library, EntryPoint = "mge_services_open_url", StringMarshalling = StringMarshalling.Utf8)][return: MarshalAs(UnmanagedType.U1)] public static partial bool ServicesOpenUrl(nint services, string url);
    [LibraryImport(Library, EntryPoint = "mge_services_sync")] public static partial int ServicesSync(nint services);
    [LibraryImport(Library, EntryPoint = "mge_restart_through_steam")][return: MarshalAs(UnmanagedType.U1)] public static partial bool RestartThroughSteam(uint appId);
}

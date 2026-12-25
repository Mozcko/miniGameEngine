// Raw P/Invoke declarations for quests in mge_c.h (#516). Use the safe API in Quests.cs.
using System.Runtime.InteropServices;

namespace Mge.Interop;

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeQuestInfo
{
    public nuint StructSize;
    public byte* Title;
    public byte* Description;
    public byte* Data;
    public int State;
    public int ObjectiveCount;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeQuestObjective
{
    public nuint StructSize;
    public byte* Name;
    public byte* Title;
    public byte* Description;
    public byte* Data;
    public int State;
    public int Count;
    public int Times;
    public float Left;
    public byte Optional;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeQuestEvent
{
    public int Kind;
    public byte* Quest;
    public byte* Objective;
    public int Count;
    public int Times;
}

public static unsafe partial class Native
{
    [LibraryImport(Library, EntryPoint = "mge_quests_load", StringMarshalling = StringMarshalling.Utf8)] public static partial int QuestsLoad(nint app, string path);
    [LibraryImport(Library, EntryPoint = "mge_quests_add", StringMarshalling = StringMarshalling.Utf8)] public static partial int QuestsAdd(nint app, string json);
    [LibraryImport(Library, EntryPoint = "mge_quest_can_start", StringMarshalling = StringMarshalling.Utf8)] [return: MarshalAs(UnmanagedType.U1)] public static partial bool QuestCanStart(nint app, string quest);
    [LibraryImport(Library, EntryPoint = "mge_quest_start", StringMarshalling = StringMarshalling.Utf8)] [return: MarshalAs(UnmanagedType.U1)] public static partial bool QuestStart(nint app, string quest);
    [LibraryImport(Library, EntryPoint = "mge_quest_complete", StringMarshalling = StringMarshalling.Utf8)] [return: MarshalAs(UnmanagedType.U1)] public static partial bool QuestComplete(nint app, string quest, string? objective);
    [LibraryImport(Library, EntryPoint = "mge_quest_fail", StringMarshalling = StringMarshalling.Utf8)] [return: MarshalAs(UnmanagedType.U1)] public static partial bool QuestFail(nint app, string quest, string? objective);
    [LibraryImport(Library, EntryPoint = "mge_quest_reset", StringMarshalling = StringMarshalling.Utf8)] [return: MarshalAs(UnmanagedType.U1)] public static partial bool QuestReset(nint app, string quest);
    [LibraryImport(Library, EntryPoint = "mge_quests_report", StringMarshalling = StringMarshalling.Utf8)] public static partial int QuestsReport(nint app, string happened, string? subject, int times);
    [LibraryImport(Library, EntryPoint = "mge_quests_set_number", StringMarshalling = StringMarshalling.Utf8)] public static partial void QuestsSetNumber(nint app, string variable, double value);
    [LibraryImport(Library, EntryPoint = "mge_quests_set_bool", StringMarshalling = StringMarshalling.Utf8)] public static partial void QuestsSetBool(nint app, string variable, [MarshalAs(UnmanagedType.U1)] bool value);
    [LibraryImport(Library, EntryPoint = "mge_quests_set_string", StringMarshalling = StringMarshalling.Utf8)] public static partial void QuestsSetString(nint app, string variable, string value);
    [LibraryImport(Library, EntryPoint = "mge_quests_get_number", StringMarshalling = StringMarshalling.Utf8)] public static partial double QuestsGetNumber(nint app, string variable);
    [LibraryImport(Library, EntryPoint = "mge_quests_get_bool", StringMarshalling = StringMarshalling.Utf8)] [return: MarshalAs(UnmanagedType.U1)] public static partial bool QuestsGetBool(nint app, string variable);
    [LibraryImport(Library, EntryPoint = "mge_quests_get_string", StringMarshalling = StringMarshalling.Utf8)] public static partial byte* QuestsGetString(nint app, string variable);
    [LibraryImport(Library, EntryPoint = "mge_quest_get_state", StringMarshalling = StringMarshalling.Utf8)] public static partial int QuestGetState(nint app, string quest, string? objective);
    [LibraryImport(Library, EntryPoint = "mge_quests_count")] public static partial int QuestsCount(nint app);
    [LibraryImport(Library, EntryPoint = "mge_quests_name")] public static partial byte* QuestsName(nint app, int index);
    [LibraryImport(Library, EntryPoint = "mge_quest_get_info", StringMarshalling = StringMarshalling.Utf8)] public static partial int QuestGetInfo(nint app, string quest, NativeQuestInfo* info);
    [LibraryImport(Library, EntryPoint = "mge_quest_get_objective", StringMarshalling = StringMarshalling.Utf8)] public static partial int QuestGetObjective(nint app, string quest, int index, NativeQuestObjective* info);
    [LibraryImport(Library, EntryPoint = "mge_quests_save")] public static partial byte* QuestsSave(nint app);
    [LibraryImport(Library, EntryPoint = "mge_quests_restore", StringMarshalling = StringMarshalling.Utf8)] [return: MarshalAs(UnmanagedType.U1)] public static partial bool QuestsRestore(nint app, string json);
    [LibraryImport(Library, EntryPoint = "mge_quests_on_event")] public static partial ulong QuestsOnEvent(nint app, delegate* unmanaged<NativeQuestEvent*, nint, void> fn, nint user);
    [LibraryImport(Library, EntryPoint = "mge_quests_share_with_dialogue")] public static partial void QuestsShareWithDialogue(nint app, nint dialogue);
    [LibraryImport(Library, EntryPoint = "mge_quests_run_command")] [return: MarshalAs(UnmanagedType.U1)] public static partial bool QuestsRunCommand(nint app, nint dialogue);
}

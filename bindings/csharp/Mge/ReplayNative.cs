// C declarations of replays (#537); see Replay.cs
using System.Runtime.InteropServices;

namespace Mge.Interop;

public static unsafe partial class Native
{
    [LibraryImport(Library, EntryPoint = "mge_replay_record", StringMarshalling = StringMarshalling.Utf8)] public static partial int ReplayRecord(nint app, string path);
    [LibraryImport(Library, EntryPoint = "mge_replay_play", StringMarshalling = StringMarshalling.Utf8)] public static partial int ReplayPlay(nint app, string path, [MarshalAs(UnmanagedType.U1)] bool realTime);
    [LibraryImport(Library, EntryPoint = "mge_replay_get_mode")] public static partial int ReplayGetMode(nint app);
    [LibraryImport(Library, EntryPoint = "mge_replay_value", StringMarshalling = StringMarshalling.Utf8)] public static partial ulong ReplayValue(nint app, string name, ulong now);
    [LibraryImport(Library, EntryPoint = "mge_replay_add_state")] public static partial void ReplayAddState(nint app, void* data, nuint size);
    [LibraryImport(Library, EntryPoint = "mge_replay_frame")] public static partial ulong ReplayFrame(nint app);
    [LibraryImport(Library, EntryPoint = "mge_replay_frame_count")] public static partial ulong ReplayFrameCount(nint app);
    [LibraryImport(Library, EntryPoint = "mge_replay_diverged_at")] public static partial ulong ReplayDivergedAt(nint app);
}

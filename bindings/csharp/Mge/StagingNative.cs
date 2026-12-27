// C declarations of the characters that go to their marks (#546); see Staging.cs
using System.Runtime.InteropServices;

namespace Mge.Interop;

public static unsafe partial class Native
{
    [LibraryImport(Library, EntryPoint = "mge_stage_create")] public static partial nint StageCreate();
    [LibraryImport(Library, EntryPoint = "mge_stage_destroy")] public static partial void StageDestroy(nint stage);
    [LibraryImport(Library, EntryPoint = "mge_stage_set_mark", StringMarshalling = StringMarshalling.Utf8)] public static partial int StageSetMark(nint stage, string name, float* position, float yaw, string? pose);
    [LibraryImport(Library, EntryPoint = "mge_stage_set_floor")] public static partial int StageSetFloor(nint stage, nint floor);
    [LibraryImport(Library, EntryPoint = "mge_staging_setup", StringMarshalling = StringMarshalling.Utf8)] public static partial int StagingSetup(nint app, ulong entity, string? idle, string? root);
    [LibraryImport(Library, EntryPoint = "mge_staging_set_gait", StringMarshalling = StringMarshalling.Utf8)] public static partial int StagingSetGait(nint app, ulong entity, string name, string? clip, float speed);
    [LibraryImport(Library, EntryPoint = "mge_staging_set_pose", StringMarshalling = StringMarshalling.Utf8)] public static partial int StagingSetPose(nint app, ulong entity, string name, string? enter, string? loop, string? exit, float approach);
    [LibraryImport(Library, EntryPoint = "mge_staging_walk", StringMarshalling = StringMarshalling.Utf8)] public static partial int StagingWalk(nint app, ulong entity, nint stage, string mark, string? gait, float seconds);
    [LibraryImport(Library, EntryPoint = "mge_staging_walk_to", StringMarshalling = StringMarshalling.Utf8)] public static partial int StagingWalkTo(nint app, ulong entity, nint stage, float* point, float* yaw, float shortOf, string? gait, float seconds);
    [LibraryImport(Library, EntryPoint = "mge_staging_turn")] public static partial int StagingTurn(nint app, ulong entity, float* point, float seconds);
    [LibraryImport(Library, EntryPoint = "mge_staging_stand")] public static partial int StagingStand(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_staging_place", StringMarshalling = StringMarshalling.Utf8)] public static partial int StagingPlace(nint app, ulong entity, nint stage, string mark);
    [LibraryImport(Library, EntryPoint = "mge_staging_finish")] public static partial void StagingFinish(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_staging_stop")] public static partial void StagingStop(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_staging_seconds_left")] public static partial float StagingSecondsLeft(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_staging_pose")] public static partial nint StagingPose(nint app, ulong entity);
}

// C declarations of 2D characters on skeletons (#534); see Rigs.cs
using System.Runtime.InteropServices;

namespace Mge.Interop;

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeRigPlay
{
    public nuint StructSize;
    public int Layer;
    public float Fade, Speed;
    public int Loop;
    public nint Joint;
    public byte Restart; // C bool
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeRigGoal
{
    public nuint StructSize;
    public fixed float Target[2];
    public byte TwoBones, BendPositive; // C bool
    public float Weight, Facing, MaxTurn;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeRigPlace
{
    public nuint StructSize;
    public fixed float Position[2];
    public float Rotation;
    public fixed float Scale[2];
    public fixed float Tint[4];
    public byte Nearest; // C bool
    public nint NormalMap;
}

public static unsafe partial class Native
{
    [LibraryImport(Library, EntryPoint = "mge_rig_load", StringMarshalling = StringMarshalling.Utf8)] public static partial nint RigLoad(string path, string? armature);
    [LibraryImport(Library, EntryPoint = "mge_rig_parse", StringMarshalling = StringMarshalling.Utf8)] public static partial nint RigParse(string skeleton, string? atlas, string? armature);
    [LibraryImport(Library, EntryPoint = "mge_rig_destroy")] public static partial void RigDestroy(nint rig);
    [LibraryImport(Library, EntryPoint = "mge_rig_texture")] public static partial nint RigTexture(nint rig);
    [LibraryImport(Library, EntryPoint = "mge_rig_clip_count")] public static partial int RigClipCount(nint rig);
    [LibraryImport(Library, EntryPoint = "mge_rig_clip_name")] public static partial nint RigClipName(nint rig, int clip);
    [LibraryImport(Library, EntryPoint = "mge_rig_clip_duration")] public static partial float RigClipDuration(nint rig, int clip);
    [LibraryImport(Library, EntryPoint = "mge_rig_skin_count")] public static partial int RigSkinCount(nint rig);
    [LibraryImport(Library, EntryPoint = "mge_rig_skin_name")] public static partial nint RigSkinName(nint rig, int skin);
    [LibraryImport(Library, EntryPoint = "mge_rig_play_params_default")] public static partial void RigPlayParamsDefault(NativeRigPlay* parameters);
    [LibraryImport(Library, EntryPoint = "mge_rig_goal_default")] public static partial void RigGoalDefault(NativeRigGoal* goal);
    [LibraryImport(Library, EntryPoint = "mge_rig_place_default")] public static partial void RigPlaceDefault(NativeRigPlace* place);
    [LibraryImport(Library, EntryPoint = "mge_rig_player_create")] public static partial nint RigPlayerCreate(nint rig);
    [LibraryImport(Library, EntryPoint = "mge_rig_player_destroy")] public static partial void RigPlayerDestroy(nint player);
    [LibraryImport(Library, EntryPoint = "mge_rig_player_update")] public static partial void RigPlayerUpdate(nint player, float dt);
    [LibraryImport(Library, EntryPoint = "mge_rig_player_play", StringMarshalling = StringMarshalling.Utf8)] public static partial int RigPlayerPlay(nint player, string clip, NativeRigPlay* parameters);
    [LibraryImport(Library, EntryPoint = "mge_rig_player_stop")] public static partial void RigPlayerStop(nint player, int layer, float fade);
    [LibraryImport(Library, EntryPoint = "mge_rig_player_set_speed")] public static partial void RigPlayerSetSpeed(nint player, float speed, int layer);
    [LibraryImport(Library, EntryPoint = "mge_rig_player_set_time")] public static partial void RigPlayerSetTime(nint player, float seconds, int layer);
    [LibraryImport(Library, EntryPoint = "mge_rig_player_clip")] public static partial nint RigPlayerClip(nint player, int layer);
    [LibraryImport(Library, EntryPoint = "mge_rig_player_time")] public static partial float RigPlayerTime(nint player, int layer);
    [LibraryImport(Library, EntryPoint = "mge_rig_player_finished")][return: MarshalAs(UnmanagedType.U1)] public static partial bool RigPlayerFinished(nint player, int layer);
    [LibraryImport(Library, EntryPoint = "mge_rig_player_set_skin", StringMarshalling = StringMarshalling.Utf8)] public static partial int RigPlayerSetSkin(nint player, string skin);
    [LibraryImport(Library, EntryPoint = "mge_rig_player_set_piece", StringMarshalling = StringMarshalling.Utf8)] public static partial int RigPlayerSetPiece(nint player, string slot, string? piece);
    [LibraryImport(Library, EntryPoint = "mge_rig_player_set_color", StringMarshalling = StringMarshalling.Utf8)] public static partial int RigPlayerSetColor(nint player, string slot, float* color);
    [LibraryImport(Library, EntryPoint = "mge_rig_player_set_goal", StringMarshalling = StringMarshalling.Utf8)] public static partial int RigPlayerSetGoal(nint player, string joint, NativeRigGoal* goal);
    [LibraryImport(Library, EntryPoint = "mge_rig_player_event_count")] public static partial int RigPlayerEventCount(nint player);
    [LibraryImport(Library, EntryPoint = "mge_rig_player_event")] public static partial nint RigPlayerEvent(nint player, int index);
    [LibraryImport(Library, EntryPoint = "mge_rig_player_fired", StringMarshalling = StringMarshalling.Utf8)][return: MarshalAs(UnmanagedType.U1)] public static partial bool RigPlayerFired(nint player, string name);
    [LibraryImport(Library, EntryPoint = "mge_rig_player_joint", StringMarshalling = StringMarshalling.Utf8)][return: MarshalAs(UnmanagedType.U1)] public static partial bool RigPlayerJoint(nint player, string joint, NativeRigPlace* place, float* position, float* tip);
    [LibraryImport(Library, EntryPoint = "mge_rig_to_local")] public static partial void RigToLocal(NativeRigPlace* place, float x, float y, out float outX, out float outY);
    [LibraryImport(Library, EntryPoint = "mge_ui_rig")] public static partial int UiRig(nint app, nint texture, nint player, NativeRigPlace* place);
}

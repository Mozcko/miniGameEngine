// Raw P/Invoke declarations for the strategy toolkit in mge_c.h (#517). Use the safe API in Strategy.cs.
using System.Runtime.InteropServices;

namespace Mge.Interop;

[StructLayout(LayoutKind.Sequential)]
public struct NativeSelectable
{
    public float Radius;
    public int Team;
    public int Kind;
    public int Priority;
    public byte Selected; // C bool
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeScreenView
{
    public fixed float ViewProjection[16];
    public float Width, Height;
}

[StructLayout(LayoutKind.Sequential)]
public struct NativeNavAgent
{
    public float MaxSpeed;
    public float MaxAccel;
    public float Radius;
    public float Separation;
    public float VelocityX, VelocityZ;
}

[StructLayout(LayoutKind.Sequential)]
public struct NativeMoveOptions
{
    public nuint StructSize;
    public int Formation;
    public float Spacing;
    public float FacingX, FacingZ;
    public byte Queue;
    public byte KeepTogether;
}

public static unsafe partial class Native
{
    [LibraryImport(Library, EntryPoint = "mge_fog_create")] public static partial nint FogCreate(int width, int height);
    [LibraryImport(Library, EntryPoint = "mge_fog_destroy")] public static partial void FogDestroy(nint fog);
    [LibraryImport(Library, EntryPoint = "mge_fog_set_height")] public static partial void FogSetHeight(nint fog, int x, int y, float height);
    [LibraryImport(Library, EntryPoint = "mge_fog_share_sight")] public static partial void FogShareSight(nint fog, int team, int forTeam, [MarshalAs(UnmanagedType.U1)] bool on);
    [LibraryImport(Library, EntryPoint = "mge_fog_get_state")] public static partial int FogGetState(nint fog, int x, int y, int team);
    [LibraryImport(Library, EntryPoint = "mge_fog_look")] [return: MarshalAs(UnmanagedType.U1)] public static partial bool FogLook(nint fog, uint viewer, int x, int y, FogViewer* how);
    [LibraryImport(Library, EntryPoint = "mge_fog_forget")] public static partial void FogForget(nint fog, uint viewer);
    [LibraryImport(Library, EntryPoint = "mge_fog_viewer_set")] public static partial int FogViewerSet(nint app, ulong entity, FogViewer* viewer);
    [LibraryImport(Library, EntryPoint = "mge_fog_update")] public static partial void FogUpdate(nint fog, nint app, GridMapping* mapping);
    [LibraryImport(Library, EntryPoint = "mge_fog_explore")] public static partial void FogExplore(nint fog, int x, int y, int team);
    [LibraryImport(Library, EntryPoint = "mge_fog_explore_all")] public static partial void FogExploreAll(nint fog, int team);
    [LibraryImport(Library, EntryPoint = "mge_fog_save")] public static partial byte* FogSave(nint fog);
    [LibraryImport(Library, EntryPoint = "mge_fog_load", StringMarshalling = StringMarshalling.Utf8)] [return: MarshalAs(UnmanagedType.U1)] public static partial bool FogLoad(nint fog, string json);
    [LibraryImport(Library, EntryPoint = "mge_fog_update_picture")] [return: MarshalAs(UnmanagedType.U1)] public static partial bool FogUpdatePicture(nint fog, int team, float dt);
    [LibraryImport(Library, EntryPoint = "mge_fog_pixels")] public static partial byte* FogPixels(nint fog, int team);
    [LibraryImport(Library, EntryPoint = "mge_selectable_set")] public static partial int SelectableSet(nint app, ulong entity, NativeSelectable* selectable);
    [LibraryImport(Library, EntryPoint = "mge_selectable_get")] [return: MarshalAs(UnmanagedType.U1)] public static partial bool SelectableGet(nint app, ulong entity, NativeSelectable* selectable);
    [LibraryImport(Library, EntryPoint = "mge_screen_view_get")] [return: MarshalAs(UnmanagedType.U1)] public static partial bool ScreenViewGet(nint app, NativeScreenView* view);
    [LibraryImport(Library, EntryPoint = "mge_screen_view_project")] [return: MarshalAs(UnmanagedType.U1)] public static partial bool ScreenViewProject(NativeScreenView* view, float* position, float radius, float* point, float* outRadius);
    [LibraryImport(Library, EntryPoint = "mge_screen_view_ground")] [return: MarshalAs(UnmanagedType.U1)] public static partial bool ScreenViewGround(NativeScreenView* view, float* point, float y, float* position);
    [LibraryImport(Library, EntryPoint = "mge_screen_view_entity_at")] public static partial ulong ScreenViewEntityAt(NativeScreenView* view, nint app, float* point, float slop);
    [LibraryImport(Library, EntryPoint = "mge_selection_create")] public static partial nint SelectionCreate(int team);
    [LibraryImport(Library, EntryPoint = "mge_selection_destroy")] public static partial void SelectionDestroy(nint selection);
    [LibraryImport(Library, EntryPoint = "mge_selection_click")] public static partial int SelectionClick(nint selection, nint app, NativeScreenView* view, float* point, int mode);
    [LibraryImport(Library, EntryPoint = "mge_selection_box")] public static partial int SelectionBox(nint selection, nint app, NativeScreenView* view, float* from, float* to, int mode);
    [LibraryImport(Library, EntryPoint = "mge_selection_kind_at")] public static partial int SelectionKindAt(nint selection, nint app, NativeScreenView* view, float* point, int mode);
    [LibraryImport(Library, EntryPoint = "mge_selection_set")] public static partial int SelectionSet(nint selection, nint app, Entity* entities, nuint count, int mode);
    [LibraryImport(Library, EntryPoint = "mge_selection_entities")] public static partial int SelectionEntities(nint selection, nint app, Entity* entities, nuint capacity);
    [LibraryImport(Library, EntryPoint = "mge_selection_store")] public static partial void SelectionStore(nint selection, nint app, int group);
    [LibraryImport(Library, EntryPoint = "mge_selection_recall")] public static partial int SelectionRecall(nint selection, nint app, int group, int mode);
    [LibraryImport(Library, EntryPoint = "mge_nav_agent_default")] public static partial void NavAgentDefault(NativeNavAgent* agent);
    [LibraryImport(Library, EntryPoint = "mge_nav_agent_set")] public static partial int NavAgentSet(nint app, ulong entity, NativeNavAgent* agent);
    [LibraryImport(Library, EntryPoint = "mge_nav_agent_get")] [return: MarshalAs(UnmanagedType.U1)] public static partial bool NavAgentGet(nint app, ulong entity, NativeNavAgent* agent);
    [LibraryImport(Library, EntryPoint = "mge_formation_offsets")] public static partial int FormationOffsets(int formation, nuint count, float spacing, float* offsets);
    [LibraryImport(Library, EntryPoint = "mge_move_options_default")] public static partial void MoveOptionsDefault(NativeMoveOptions* options);
    [LibraryImport(Library, EntryPoint = "mge_group_orders_create")] public static partial nint GroupOrdersCreate(int width, int height, float* costs, GridMapping* mapping);
    [LibraryImport(Library, EntryPoint = "mge_group_orders_destroy")] public static partial void GroupOrdersDestroy(nint orders);
    [LibraryImport(Library, EntryPoint = "mge_group_orders_set_cost")] public static partial void GroupOrdersSetCost(nint orders, int x, int y, float cost);
    [LibraryImport(Library, EntryPoint = "mge_group_orders_move")] public static partial int GroupOrdersMove(nint orders, nint app, Entity* units, nuint count, float* target, NativeMoveOptions* options);
    [LibraryImport(Library, EntryPoint = "mge_group_orders_stop")] public static partial void GroupOrdersStop(nint orders, nint app, Entity* units, nuint count);
    [LibraryImport(Library, EntryPoint = "mge_group_orders_step")] public static partial void GroupOrdersStep(nint orders, nint app, float dt);
    [LibraryImport(Library, EntryPoint = "mge_unit_moves")] public static partial int UnitMoves(nint app, ulong entity, float* place);
    [LibraryImport(Library, EntryPoint = "mge_unit_set_hold")] [return: MarshalAs(UnmanagedType.U1)] public static partial bool UnitSetHold(nint app, ulong entity, [MarshalAs(UnmanagedType.U1)] bool hold);
}

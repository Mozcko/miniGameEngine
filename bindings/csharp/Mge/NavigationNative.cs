// Raw P/Invoke declarations for large grids and volumes in mge_c.h (#518). Use the safe API in Navigation.cs.
using System.Runtime.InteropServices;

namespace Mge.Interop;

[StructLayout(LayoutKind.Sequential)]
public struct NativeGridHierarchyOptions
{
    public nuint StructSize;
    public int ChunkSize;
    public byte AllowDiagonal, CutCorners; // C bool
}

[StructLayout(LayoutKind.Sequential)]
public struct NativeNavVolumeSettings
{
    public nuint StructSize;
    public float OriginX, OriginY, OriginZ;
    public float CellSize;
    public float AgentRadius;
}

public static unsafe partial class Native
{
    [LibraryImport(Library, EntryPoint = "mge_grid_hierarchy_options_default")] public static partial void GridHierarchyOptionsDefault(NativeGridHierarchyOptions* o);
    [LibraryImport(Library, EntryPoint = "mge_grid_hierarchy_create")] public static partial nint GridHierarchyCreate(int width, int height, float* costs, NativeGridHierarchyOptions* o);
    [LibraryImport(Library, EntryPoint = "mge_grid_hierarchy_destroy")] public static partial void GridHierarchyDestroy(nint map);
    [LibraryImport(Library, EntryPoint = "mge_grid_hierarchy_set_cost")] public static partial void GridHierarchySetCost(nint map, int x, int y, float cost);
    [LibraryImport(Library, EntryPoint = "mge_grid_hierarchy_update")] public static partial void GridHierarchyUpdate(nint map);
    [LibraryImport(Library, EntryPoint = "mge_grid_hierarchy_find_path")] public static partial int GridHierarchyFindPath(nint map, int sx, int sy, int gx, int gy, int* cells, nuint capacity);
    [LibraryImport(Library, EntryPoint = "mge_grid_hierarchy_connected")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool GridHierarchyConnected(nint map, int ax, int ay, int bx, int by);

    [LibraryImport(Library, EntryPoint = "mge_nav_volume_settings_default")] public static partial void NavVolumeSettingsDefault(NativeNavVolumeSettings* s);
    [LibraryImport(Library, EntryPoint = "mge_nav_volume_create")] public static partial nint NavVolumeCreate(int sizeX, int sizeY, int sizeZ, byte* solid, NativeNavVolumeSettings* s);
    [LibraryImport(Library, EntryPoint = "mge_nav_volume_create_from_triangles")] public static partial nint NavVolumeCreateFromTriangles(int sizeX, int sizeY, int sizeZ, float* positions, nuint vertexCount, uint* indices, nuint indexCount, NativeNavVolumeSettings* s);
    [LibraryImport(Library, EntryPoint = "mge_nav_volume_destroy")] public static partial void NavVolumeDestroy(nint volume);
    [LibraryImport(Library, EntryPoint = "mge_nav_volume_set_solid")] public static partial void NavVolumeSetSolid(nint volume, int x, int y, int z, [MarshalAs(UnmanagedType.U1)] bool solid);
    [LibraryImport(Library, EntryPoint = "mge_nav_volume_update")] public static partial void NavVolumeUpdate(nint volume);
    [LibraryImport(Library, EntryPoint = "mge_nav_volume_is_free")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool NavVolumeIsFree(nint volume, float* point);
    [LibraryImport(Library, EntryPoint = "mge_nav_volume_find_path")] public static partial int NavVolumeFindPath(nint volume, float* start, float* end, NativeNavQueryOptions* o, float* points, nuint capacity);
    [LibraryImport(Library, EntryPoint = "mge_nav_volume_raycast")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool NavVolumeRaycast(nint volume, float* start, float* end, float* fraction, float* position);
}

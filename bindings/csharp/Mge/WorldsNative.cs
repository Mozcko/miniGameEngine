// Raw P/Invoke declarations for large worlds in mge_c.h (#383). Use the safe API in Worlds.cs.
using System.Runtime.InteropServices;

namespace Mge.Interop;

[StructLayout(LayoutKind.Sequential)]
public struct NativePartitionSettings
{
    public nuint StructSize;
    public double CellSize, LoadRadius, UnloadRadius;
    public byte Vertical; // C bool
    public int MaxLoadsPerUpdate;
}

public static unsafe partial class Native
{
    [LibraryImport(Library, EntryPoint = "mge_floating_origin_create")] public static partial nint FloatingOriginCreate(double threshold, double granularity);
    [LibraryImport(Library, EntryPoint = "mge_floating_origin_destroy")] public static partial void FloatingOriginDestroy(nint origin);
    [LibraryImport(Library, EntryPoint = "mge_floating_origin_update")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool FloatingOriginUpdate(nint origin, nint app, float* focus, float* shift);
    [LibraryImport(Library, EntryPoint = "mge_floating_origin_get")] public static partial void FloatingOriginGet(nint origin, double* o);
    [LibraryImport(Library, EntryPoint = "mge_floating_origin_to_world")] public static partial void FloatingOriginToWorld(nint origin, float* local, double* world);
    [LibraryImport(Library, EntryPoint = "mge_floating_origin_to_local")] public static partial void FloatingOriginToLocal(nint origin, double* world, float* local);
    [LibraryImport(Library, EntryPoint = "mge_floating_origin_rebase_count")] public static partial int FloatingOriginRebaseCount(nint origin);
    [LibraryImport(Library, EntryPoint = "mge_partition_settings_default")] public static partial void PartitionSettingsDefault(NativePartitionSettings* settings);
    [LibraryImport(Library, EntryPoint = "mge_cell_streamer_create")]
    public static partial nint CellStreamerCreate(nint app, nint origin, NativePartitionSettings* settings, delegate* unmanaged<int, int, int, nint, byte*> loader, nint user);
    [LibraryImport(Library, EntryPoint = "mge_cell_streamer_destroy")] public static partial void CellStreamerDestroy(nint streamer);
    [LibraryImport(Library, EntryPoint = "mge_cell_streamer_update")] public static partial void CellStreamerUpdate(nint streamer, float* focus);
    [LibraryImport(Library, EntryPoint = "mge_cell_streamer_flush")] public static partial void CellStreamerFlush(nint streamer, float* focus);
    [LibraryImport(Library, EntryPoint = "mge_cell_streamer_resident_count")] public static partial uint CellStreamerResidentCount(nint streamer);
    [LibraryImport(Library, EntryPoint = "mge_cell_streamer_entity_count")] public static partial uint CellStreamerEntityCount(nint streamer);
    [LibraryImport(Library, EntryPoint = "mge_cell_streamer_cell_entities")] public static partial int CellStreamerCellEntities(nint streamer, int x, int y, int z);
}

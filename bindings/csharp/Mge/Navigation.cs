// Navigation on large maps and in the air (#518). Headless. Both keep what they found out about the map, so that
// searches are quick, and look again only at what changed.
using System.Runtime.InteropServices;
using Mge.Interop;

namespace Mge;

/// <summary>Cells along each side of a chunk (8 to 64), and steps as in GridPathOptions.</summary>
public readonly record struct GridHierarchyOptions(int ChunkSize = 32, bool AllowDiagonal = true, bool CutCorners = false)
{
    public static GridHierarchyOptions Default => new(32);
}

/// <summary>A large grid that many paths are searched on: 1024 × 1024 cells in a fraction of the time of GridPath.Find.
/// The paths are at most a few percent longer. Several threads can search at the same time, while nobody calls
/// Update.</summary>
public sealed unsafe class GridHierarchy : SafeHandle
{
    /// <summary>costs: as for GridPath.Find, but the free cells should cost 1 or more.</summary>
    public GridHierarchy(int width, int height, ReadOnlySpan<float> costs, GridHierarchyOptions? options = null) : base(0, true)
    {
        if (width <= 0 || height <= 0 || costs.Length != (long)width * height)
            throw new ArgumentException("costs must hold width * height values", nameof(costs));
        GridHierarchyOptions o = options ?? GridHierarchyOptions.Default;
        NativeGridHierarchyOptions native = new()
        {
            StructSize = (nuint)sizeof(NativeGridHierarchyOptions), ChunkSize = o.ChunkSize,
            AllowDiagonal = (byte)(o.AllowDiagonal ? 1 : 0), CutCorners = (byte)(o.CutCorners ? 1 : 0),
        };
        fixed (float* c = costs) SetHandle(Native.GridHierarchyCreate(width, height, c, &native));
        if (IsInvalid) throw new MgeException(-1, Marshal.PtrToStringUTF8(Native.LastError()) ?? "");
    }
    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.GridHierarchyDestroy(handle);
        return true;
    }

    /// <summary>Something was built or torn down. Takes effect with the next Update.</summary>
    public void SetCost(int x, int y, float cost) => Native.GridHierarchySetCost(handle, x, y, cost);
    /// <summary>Looks again at the chunks around the changes.</summary>
    public void Update() => Native.GridHierarchyUpdate(handle);
    /// <summary>The cells from start to goal, both included (empty when there is no way).</summary>
    public (int X, int Y)[] FindPath((int X, int Y) start, (int X, int Y) goal)
    {
        int capacity = 512;
        while (true)
        {
            var cells = new int[capacity * 2];
            int n;
            fixed (int* p = cells)
                n = Native.GridHierarchyFindPath(handle, start.X, start.Y, goal.X, goal.Y, p, (nuint)capacity);
            if (n < 0) throw new MgeException(n, Marshal.PtrToStringUTF8(Native.LastError()) ?? "");
            if (n <= capacity)
            {
                var path = new (int, int)[n];
                for (int i = 0; i < n; ++i) path[i] = (cells[i * 2], cells[i * 2 + 1]);
                return path;
            }
            capacity = n;
        }
    }
    /// <summary>Whether there is a way between two cells. Costs next to nothing.</summary>
    public bool Connected((int X, int Y) a, (int X, int Y) b) => Native.GridHierarchyConnected(handle, a.X, a.Y, b.X, b.Y);
}

/// <summary>Origin: the corner of the first cell. Agents keep at least AgentRadius away from everything solid.</summary>
public readonly record struct NavVolumeSettings((float X, float Y, float Z) Origin, float CellSize = 1, float AgentRadius = 0)
{
    public static NavVolumeSettings Default => new((0, 0, 0));
    internal unsafe NativeNavVolumeSettings ToNative() => new()
    {
        StructSize = (nuint)sizeof(NativeNavVolumeSettings), OriginX = Origin.X, OriginY = Origin.Y, OriginZ = Origin.Z,
        CellSize = CellSize, AgentRadius = AgentRadius,
    };
}

/// <summary>The free space of a box of cells, for what flies or swims. Outside of the box all is solid. Several threads
/// can search at the same time, while nobody calls Update.</summary>
public sealed unsafe class NavVolume : SafeHandle
{
    private NavVolume(nint raw) : base(0, true) => SetHandle(raw);
    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.NavVolumeDestroy(handle);
        return true;
    }
    private static NavVolume Checked(nint raw) =>
        raw != 0 ? new NavVolume(raw) : throw new MgeException(-1, Marshal.PtrToStringUTF8(Native.LastError()) ?? "");

    /// <summary>1 to 1024 cells along each side; isSolid is asked once for each.</summary>
    public static NavVolume Create((int X, int Y, int Z) size, Func<int, int, int, bool> isSolid, NavVolumeSettings? settings = null)
    {
        NativeNavVolumeSettings s = (settings ?? NavVolumeSettings.Default).ToNative();
        bool valid = size.X is > 0 and <= 1024 && size.Y is > 0 and <= 1024 && size.Z is > 0 and <= 1024;
        var solid = new byte[valid ? size.X * size.Y * size.Z : 0];
        int i = 0;
        for (int z = 0; valid && z < size.Z; ++z)
            for (int y = 0; y < size.Y; ++y)
                for (int x = 0; x < size.X; ++x) solid[i++] = (byte)(isSolid(x, y, z) ? 1 : 0);
        fixed (byte* p = solid) return Checked(Native.NavVolumeCreate(size.X, size.Y, size.Z, p, &s));
    }
    /// <summary>The cells that the triangles touch are solid. positions = xyz per vertex.</summary>
    public static NavVolume FromTriangles((int X, int Y, int Z) size, ReadOnlySpan<float> positions, ReadOnlySpan<uint> indices,
                                          NavVolumeSettings? settings = null)
    {
        if (positions.Length % 3 != 0) throw new ArgumentException("xyz per vertex expected", nameof(positions));
        NativeNavVolumeSettings s = (settings ?? NavVolumeSettings.Default).ToNative();
        fixed (float* p = positions)
        fixed (uint* i = indices)
            return Checked(Native.NavVolumeCreateFromTriangles(size.X, size.Y, size.Z, p, (nuint)(positions.Length / 3), i,
                                                              (nuint)indices.Length, &s));
    }

    /// <summary>Takes effect with the next Update.</summary>
    public void SetSolid(int x, int y, int z, bool solid) => Native.NavVolumeSetSolid(handle, x, y, z, solid);
    /// <summary>Looks again at the parts around the changes.</summary>
    public void Update() => Native.NavVolumeUpdate(handle);
    /// <summary>Whether an agent can be there.</summary>
    public bool IsFree((float X, float Y, float Z) point)
    {
        float* p = stackalloc float[3] { point.X, point.Y, point.Z };
        return Native.NavVolumeIsFree(handle, p);
    }
    /// <summary>The points from start to end (empty when there is no way).</summary>
    public (float X, float Y, float Z)[] FindPath((float X, float Y, float Z) start, (float X, float Y, float Z) end,
                                                  NavQueryOptions? options = null)
    {
        float* a = stackalloc float[3] { start.X, start.Y, start.Z };
        float* b = stackalloc float[3] { end.X, end.Y, end.Z };
        NativeNavQueryOptions o = (options ?? NavQueryOptions.Default).ToNative();
        int capacity = 64;
        while (true)
        {
            var points = new float[capacity * 3];
            int n;
            fixed (float* p = points) n = Native.NavVolumeFindPath(handle, a, b, &o, p, (nuint)capacity);
            if (n < 0) throw new MgeException(n, Marshal.PtrToStringUTF8(Native.LastError()) ?? "");
            if (n <= capacity)
            {
                var path = new (float, float, float)[n];
                for (int i = 0; i < n; ++i) path[i] = (points[i * 3], points[i * 3 + 1], points[i * 3 + 2]);
                return path;
            }
            capacity = n;
        }
    }
    /// <summary>A straight flight: the fraction and position where something is in the way, or null when nothing is.</summary>
    public (float Fraction, (float X, float Y, float Z) Position)? Raycast((float X, float Y, float Z) start, (float X, float Y, float Z) end)
    {
        float* a = stackalloc float[3] { start.X, start.Y, start.Z };
        float* b = stackalloc float[3] { end.X, end.Y, end.Z };
        float* at = stackalloc float[3];
        float fraction;
        if (!Native.NavVolumeRaycast(handle, a, b, &fraction, at)) return null;
        return (fraction, (at[0], at[1], at[2]));
    }
}

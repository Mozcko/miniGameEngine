// Large worlds (#383): a floating origin (world = origin as double + local as float) and cell streaming of scene
// files around a focus point.
using System.Runtime.InteropServices;
using Mge.Interop;

namespace Mge;

/// <summary>Keeps positions near zero by rebasing the app's root Transforms when the focus drifts too far.</summary>
public sealed unsafe class FloatingOrigin : SafeHandle
{
    private FloatingOrigin(nint raw) : base(0, true) => SetHandle(raw);
    public override bool IsInvalid => handle == 0;
    internal nint Raw => handle;
    protected override bool ReleaseHandle()
    {
        Native.FloatingOriginDestroy(handle);
        return true;
    }

    /// <summary>Rebases when the focus is farther than threshold from the origin; the origin snaps to granularity.
    /// Null for a threshold of 0 or less.</summary>
    public static FloatingOrigin? Create(double threshold, double granularity)
    {
        nint raw = Native.FloatingOriginCreate(threshold, granularity);
        return raw == 0 ? null : new FloatingOrigin(raw);
    }

    /// <summary>Rebases (the app's root Transforms too, when given) once the focus passed the threshold; returns
    /// the shift applied, to subtract from your own local positions.</summary>
    public (float X, float Y, float Z)? Update(App? app, (float X, float Y, float Z) focus)
    {
        float* f = stackalloc float[] { focus.X, focus.Y, focus.Z };
        float* s = stackalloc float[3];
        return Native.FloatingOriginUpdate(handle, app?.Raw ?? 0, f, s) ? (s[0], s[1], s[2]) : null;
    }
    public (double X, double Y, double Z) Origin
    {
        get
        {
            double* o = stackalloc double[3];
            Native.FloatingOriginGet(handle, o);
            return (o[0], o[1], o[2]);
        }
    }
    public (double X, double Y, double Z) ToWorld((float X, float Y, float Z) local)
    {
        float* l = stackalloc float[] { local.X, local.Y, local.Z };
        double* w = stackalloc double[3];
        Native.FloatingOriginToWorld(handle, l, w);
        return (w[0], w[1], w[2]);
    }
    public (float X, float Y, float Z) ToLocal((double X, double Y, double Z) world)
    {
        double* w = stackalloc double[] { world.X, world.Y, world.Z };
        float* l = stackalloc float[3];
        Native.FloatingOriginToLocal(handle, w, l);
        return (l[0], l[1], l[2]);
    }
    public int RebaseCount => Native.FloatingOriginRebaseCount(handle);
}

/// <summary>How the world is cut into cells (Vertical: 3D cells instead of the xz grid).</summary>
public record struct PartitionSettings(double CellSize, double LoadRadius, double UnloadRadius, bool Vertical, int MaxLoadsPerUpdate)
{
    public static unsafe PartitionSettings Default
    {
        get
        {
            var raw = new NativePartitionSettings { StructSize = (nuint)sizeof(NativePartitionSettings) };
            Native.PartitionSettingsDefault(&raw);
            return new(raw.CellSize, raw.LoadRadius, raw.UnloadRadius, raw.Vertical != 0, raw.MaxLoadsPerUpdate);
        }
    }
}

/// <summary>Returns a cell's mge-scene JSON (positions relative to the cell's minimum corner), or null when empty.</summary>
public delegate string? CellLoader(int x, int y, int z);

/// <summary>Loads scene cells near a focus point through a loader (on the main thread) and destroys distant ones.
/// Inert once the app shuts down; dispose it before its FloatingOrigin.</summary>
public sealed unsafe class CellStreamer : SafeHandle
{
    private sealed class LoaderState(CellLoader loader)
    {
        public readonly CellLoader Loader = loader;
        public nint Last; // UTF-8 text handed to C, copied by the engine before the call returns
    }

    private GCHandle _state;

    private CellStreamer() : base(0, true) { }
    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.CellStreamerDestroy(handle); // Stops the loader calls before the delegate is freed
        if (_state.IsAllocated)
        {
            var s = (LoaderState)_state.Target!;
            if (s.Last != 0) Marshal.FreeCoTaskMem(s.Last);
            _state.Free();
        }
        return true;
    }

    public static CellStreamer? Create(App app, FloatingOrigin origin, PartitionSettings settings, CellLoader loader)
    {
        var raw = new NativePartitionSettings { StructSize = (nuint)sizeof(NativePartitionSettings) };
        Native.PartitionSettingsDefault(&raw);
        raw.CellSize = settings.CellSize;
        raw.LoadRadius = settings.LoadRadius;
        raw.UnloadRadius = settings.UnloadRadius;
        raw.Vertical = (byte)(settings.Vertical ? 1 : 0);
        raw.MaxLoadsPerUpdate = settings.MaxLoadsPerUpdate;
        var state = GCHandle.Alloc(new LoaderState(loader));
        nint h = Native.CellStreamerCreate(app.Raw, origin.Raw, &raw, &Load, GCHandle.ToIntPtr(state));
        if (h == 0)
        {
            state.Free();
            return null;
        }
        var streamer = new CellStreamer { _state = state };
        streamer.SetHandle(h);
        return streamer;
    }

    [UnmanagedCallersOnly]
    private static byte* Load(int x, int y, int z, nint user)
    {
        var state = (LoaderState)GCHandle.FromIntPtr(user).Target!;
        if (state.Last != 0)
        {
            Marshal.FreeCoTaskMem(state.Last);
            state.Last = 0;
        }
        string? text = null;
        AppCallbacksStore.Guard(() => text = state.Loader(x, y, z));
        if (text != null) state.Last = Marshal.StringToCoTaskMemUTF8(text);
        return (byte*)state.Last;
    }

    /// <summary>focus: local position. Unloads distant cells and asks for up to MaxLoadsPerUpdate new ones, which
    /// appear in the world on the next update.</summary>
    public void Update((float X, float Y, float Z) focus)
    {
        float* f = stackalloc float[] { focus.X, focus.Y, focus.Z };
        Native.CellStreamerUpdate(handle, f);
    }
    /// <summary>Loads and instantiates every cell wanted around focus now (loading screens, teleports).</summary>
    public void Flush((float X, float Y, float Z) focus)
    {
        float* f = stackalloc float[] { focus.X, focus.Y, focus.Z };
        Native.CellStreamerFlush(handle, f);
    }
    public uint ResidentCount => Native.CellStreamerResidentCount(handle);
    public uint EntityCount => Native.CellStreamerEntityCount(handle);
    /// <summary>Entities of a resident cell; null when it isn't resident.</summary>
    public int? CellEntities(int x, int y, int z) => Native.CellStreamerCellEntities(handle, x, y, z) is var n && n >= 0 ? n : null;
}

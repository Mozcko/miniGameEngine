// Raw P/Invoke declarations for water and reflections in mge_c.h (#526). Use the safe API in Water.cs and App.
using System.Runtime.InteropServices;

namespace Mge.Interop;

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeWater
{
    public nuint StructSize;
    public float WaveHeight, WaveLength, WaveSpeed;
    public fixed float WaveDirection[2];
    public float WaveSpread;
    public fixed float Color[3];
    public fixed float Absorption[3];
    public float Refraction, Ripples, RippleSize, Roughness, Reflection;
    public byte ScreenReflections; // C bool
    public fixed float FoamColor[3];
    public float Foam;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeReflectionProbe
{
    public fixed float Size[3];
    public fixed float Offset[3];
    public float Blend, Intensity, Diffuse;
    public byte BoxProjection, Enabled; // C bool
    public uint Layers, Revision;
}

[StructLayout(LayoutKind.Sequential)]
public struct NativeScreenReflections
{
    public nuint StructSize;
    public byte Enabled; // C bool
    public float MaxDistance, MaxRoughness, Thickness, Intensity;
    public int Steps;
}

public static unsafe partial class Native
{
    [LibraryImport(Library, EntryPoint = "mge_water_default")] public static partial void WaterDefault(NativeWater* water);
    [LibraryImport(Library, EntryPoint = "mge_renderer_draw_water")] public static partial int DrawWater(nint app, nint mesh, float* model, NativeWater* water, double time);
    [LibraryImport(Library, EntryPoint = "mge_water_height_at")] public static partial float WaterHeightAt(NativeWater* water, float x, float z, double time);
    [LibraryImport(Library, EntryPoint = "mge_water_normal_at")] public static partial void WaterNormalAt(NativeWater* water, float x, float z, double time, float* normal);
    [LibraryImport(Library, EntryPoint = "mge_reflection_probe_default")] public static partial void ReflectionProbeDefault(NativeReflectionProbe* probe);
    [LibraryImport(Library, EntryPoint = "mge_reflection_probe_set")] public static partial int ReflectionProbeSet(nint app, ulong entity, NativeReflectionProbe* probe);
    [LibraryImport(Library, EntryPoint = "mge_reflection_probe_get")] public static partial int ReflectionProbeGet(nint app, ulong entity, NativeReflectionProbe* probe);
    [LibraryImport(Library, EntryPoint = "mge_reflection_probe_has")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool ReflectionProbeHas(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_reflection_probe_remove")] public static partial void ReflectionProbeRemove(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_renderer_refresh_probes")] public static partial void RefreshProbes(nint app);
    [LibraryImport(Library, EntryPoint = "mge_screen_reflections_default")] public static partial void ScreenReflectionsDefault(NativeScreenReflections* settings);
    [LibraryImport(Library, EntryPoint = "mge_renderer_set_screen_reflections")] public static partial int SetScreenReflections(nint app, NativeScreenReflections* settings);
}

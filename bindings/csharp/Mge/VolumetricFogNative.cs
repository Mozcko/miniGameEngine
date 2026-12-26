// C declarations of the volumetric fog (#527); see VolumetricFog.cs
using System.Runtime.InteropServices;

namespace Mge.Interop;

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeVolumetricFog
{
    public nuint StructSize;
    public byte Enabled; // C bool
    public float Density;
    public fixed float Color[3];
    public float Anisotropy;
    public float Sun;
    public float LocalLights;
    public float Ambient;
    public float BaseHeight;
    public float HeightFalloff;
    public float Distance;
    public float Noise;
    public float NoiseSize;
    public fixed float Wind[3];
    public fixed uint Cells[3];
    public uint Samples;
}

public static unsafe partial class Native
{
    [LibraryImport(Library, EntryPoint = "mge_volumetric_fog_default")] public static partial void VolumetricFogDefault(NativeVolumetricFog* settings);
    [LibraryImport(Library, EntryPoint = "mge_renderer_set_volumetric_fog")] public static partial int SetVolumetricFog(nint app, NativeVolumetricFog* settings);
}

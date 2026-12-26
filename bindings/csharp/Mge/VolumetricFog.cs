// Volumetric fog (#527): the sun, through its shadows, and the local lights are seen in it as shafts and halos.
using Mge.Interop;

namespace Mge;

/// <summary>For App.SetVolumetricFog, on everything that is drawn in 3D. The fog of Lighting is a colour that grows with
/// distance; both can be on.</summary>
public record struct VolumetricFog
{
    /// <summary>Of the light that is lost in each metre.</summary>
    public float Density;
    /// <summary>Of the light that it sends on; darker: smoke.</summary>
    public (float X, float Y, float Z) Color;
    /// <summary>0: to all sides; towards 1: on ahead, a glow around the sun.</summary>
    public float Anisotropy;
    /// <summary>How much of the sun is seen in it.</summary>
    public float Sun;
    /// <summary>How much of the local lights is seen in it.</summary>
    public float LocalLights;
    /// <summary>How much of the ambient light is seen in it.</summary>
    public float Ambient;
    /// <summary>Up to there it is this dense, in metres.</summary>
    public float BaseHeight;
    /// <summary>Above, times exp(-falloff * metres). 0: the same everywhere.</summary>
    public float HeightFalloff;
    /// <summary>In metres. What is farther away gets the fog up to there.</summary>
    public float Distance;
    /// <summary>Banks of fog. 0: even; 1: with holes.</summary>
    public float Noise;
    /// <summary>In metres.</summary>
    public float NoiseSize;
    /// <summary>Moves the banks, in metres per second.</summary>
    public (float X, float Y, float Z) Wind;
    /// <summary>Across, up and into the picture.</summary>
    public (uint X, uint Y, uint Z) Cells;
    /// <summary>In each cell, up to 16: more for thin shafts.</summary>
    public uint Samples;

    public static unsafe VolumetricFog Default
    {
        get
        {
            NativeVolumetricFog n;
            Native.VolumetricFogDefault(&n);
            return new()
            {
                Density = n.Density,
                Color = (n.Color[0], n.Color[1], n.Color[2]),
                Anisotropy = n.Anisotropy,
                Sun = n.Sun,
                LocalLights = n.LocalLights,
                Ambient = n.Ambient,
                BaseHeight = n.BaseHeight,
                HeightFalloff = n.HeightFalloff,
                Distance = n.Distance,
                Noise = n.Noise,
                NoiseSize = n.NoiseSize,
                Wind = (n.Wind[0], n.Wind[1], n.Wind[2]),
                Cells = (n.Cells[0], n.Cells[1], n.Cells[2]),
                Samples = n.Samples,
            };
        }
    }
    internal readonly unsafe NativeVolumetricFog ToNative()
    {
        NativeVolumetricFog n = default;
        n.StructSize = (nuint)sizeof(NativeVolumetricFog);
        n.Enabled = 1;
        n.Density = Density;
        n.Color[0] = Color.X; n.Color[1] = Color.Y; n.Color[2] = Color.Z;
        n.Anisotropy = Anisotropy;
        n.Sun = Sun;
        n.LocalLights = LocalLights;
        n.Ambient = Ambient;
        n.BaseHeight = BaseHeight;
        n.HeightFalloff = HeightFalloff;
        n.Distance = Distance;
        n.Noise = Noise;
        n.NoiseSize = NoiseSize;
        n.Wind[0] = Wind.X; n.Wind[1] = Wind.Y; n.Wind[2] = Wind.Z;
        n.Cells[0] = Cells.X; n.Cells[1] = Cells.Y; n.Cells[2] = Cells.Z;
        n.Samples = Samples;
        return n;
    }
}

// Water, reflection probes and reflections of what is in view (#526): the values for App.DrawWater,
// App.SetReflectionProbe and App.SetScreenReflections.
using Mge.Interop;

namespace Mge;

/// <summary>A surface of water, for App.DrawWater: waves that move, what is under it bent and dimmed with the depth, foam
/// where it is shallow, and reflections. Default = the engine's defaults.</summary>
public record struct Water
{
    /// <summary>From the calm level to the highest crest, in metres. 0: calm.</summary>
    public float WaveHeight;
    /// <summary>Of the longest waves, from crest to crest.</summary>
    public float WaveLength;
    /// <summary>Times that of real waves of these lengths.</summary>
    public float WaveSpeed;
    /// <summary>Where they go to.</summary>
    public (float X, float Z) WaveDirection;
    /// <summary>0: all of them the same way; 1: up to 60 degrees to the sides.</summary>
    public float WaveSpread;
    /// <summary>Light that deep water gives back.</summary>
    public (float R, float G, float B) Color;
    /// <summary>Of the light of what is under it, lost per metre. 0: like glass.</summary>
    public (float R, float G, float B) Absorption;
    /// <summary>How much the waves bend what is under it. 0: not at all.</summary>
    public float Refraction;
    /// <summary>Strength of the small waves that only the light shows. RippleSize: of the largest, in metres.</summary>
    public float Ripples, RippleSize;
    /// <summary>Small for a small sharp sun.</summary>
    public float Roughness;
    /// <summary>How much is mirrored. ScreenReflections: also what else is in view.</summary>
    public float Reflection;
    public bool ScreenReflections;
    public (float R, float G, float B) FoamColor;
    /// <summary>Where the water is less deep than this, in metres. 0: none.</summary>
    public float Foam;

    public static unsafe Water Default
    {
        get
        {
            NativeWater n;
            Native.WaterDefault(&n);
            return new()
            {
                WaveHeight = n.WaveHeight, WaveLength = n.WaveLength, WaveSpeed = n.WaveSpeed,
                WaveDirection = (n.WaveDirection[0], n.WaveDirection[1]), WaveSpread = n.WaveSpread,
                Color = (n.Color[0], n.Color[1], n.Color[2]),
                Absorption = (n.Absorption[0], n.Absorption[1], n.Absorption[2]), Refraction = n.Refraction,
                Ripples = n.Ripples, RippleSize = n.RippleSize, Roughness = n.Roughness, Reflection = n.Reflection,
                ScreenReflections = n.ScreenReflections != 0,
                FoamColor = (n.FoamColor[0], n.FoamColor[1], n.FoamColor[2]), Foam = n.Foam,
            };
        }
    }

    /// <summary>Above the calm level at x, z in the world: for what floats on it or dives. The time is that of
    /// App.DrawWater.</summary>
    public readonly unsafe float HeightAt(float x, float z, double time)
    {
        NativeWater n = ToNative();
        return Native.WaterHeightAt(&n, x, z, time);
    }
    public readonly unsafe (float X, float Y, float Z) NormalAt(float x, float z, double time)
    {
        NativeWater n = ToNative();
        float* normal = stackalloc float[3];
        Native.WaterNormalAt(&n, x, z, time, normal);
        return (normal[0], normal[1], normal[2]);
    }

    internal readonly unsafe NativeWater ToNative()
    {
        NativeWater n = default;
        n.StructSize = (nuint)sizeof(NativeWater);
        n.WaveHeight = WaveHeight; n.WaveLength = WaveLength; n.WaveSpeed = WaveSpeed; n.WaveSpread = WaveSpread;
        n.WaveDirection[0] = WaveDirection.X; n.WaveDirection[1] = WaveDirection.Z;
        n.Color[0] = Color.R; n.Color[1] = Color.G; n.Color[2] = Color.B;
        n.Absorption[0] = Absorption.R; n.Absorption[1] = Absorption.G; n.Absorption[2] = Absorption.B;
        n.Refraction = Refraction; n.Ripples = Ripples; n.RippleSize = RippleSize; n.Roughness = Roughness;
        n.Reflection = Reflection; n.ScreenReflections = (byte)(ScreenReflections ? 1 : 0);
        n.FoamColor[0] = FoamColor.R; n.FoamColor[1] = FoamColor.G; n.FoamColor[2] = FoamColor.B;
        n.Foam = Foam;
        return n;
    }
}

/// <summary>A component: what the place looks like from here, in all directions, for the glTF models, terrain with pbr and
/// water in its box. The picture is taken by itself, and again when the entity moves or Revision changes. Give a room a
/// box that ends at the walls; smaller probes cover larger ones.</summary>
public record struct ReflectionProbe
{
    /// <summary>The box is around the entity's Transform.</summary>
    public (float X, float Y, float Z) Size;
    /// <summary>From the middle of the box to where the picture is taken.</summary>
    public (float X, float Y, float Z) Offset;
    /// <summary>Outside of the box it fades over this many metres.</summary>
    public float Blend;
    public float Intensity;
    /// <summary>0 to 1: how much it also replaces the ambient light.</summary>
    public float Diffuse;
    /// <summary>False: as if everything were far away, such as outside.</summary>
    public bool BoxProjection;
    public bool Enabled;
    /// <summary>Of App.SetDrawLayers: what is in the picture. Leave out what moves.</summary>
    public uint Layers;
    public uint Revision;

    public static unsafe ReflectionProbe Default
    {
        get
        {
            NativeReflectionProbe n;
            Native.ReflectionProbeDefault(&n);
            return FromNative(n);
        }
    }
    internal static unsafe ReflectionProbe FromNative(NativeReflectionProbe n) => new()
    {
        Size = (n.Size[0], n.Size[1], n.Size[2]), Offset = (n.Offset[0], n.Offset[1], n.Offset[2]), Blend = n.Blend,
        Intensity = n.Intensity, Diffuse = n.Diffuse, BoxProjection = n.BoxProjection != 0, Enabled = n.Enabled != 0,
        Layers = n.Layers, Revision = n.Revision,
    };
    internal readonly unsafe NativeReflectionProbe ToNative()
    {
        NativeReflectionProbe n = default;
        n.Size[0] = Size.X; n.Size[1] = Size.Y; n.Size[2] = Size.Z;
        n.Offset[0] = Offset.X; n.Offset[1] = Offset.Y; n.Offset[2] = Offset.Z;
        n.Blend = Blend; n.Intensity = Intensity; n.Diffuse = Diffuse;
        n.BoxProjection = (byte)(BoxProjection ? 1 : 0); n.Enabled = (byte)(Enabled ? 1 : 0);
        n.Layers = Layers; n.Revision = Revision;
        return n;
    }
}

/// <summary>Reflections of what the camera sees (App.SetScreenReflections). They show the frame before, and only what is in
/// it: a probe or the sky fills in the rest.</summary>
public record struct ScreenReflections
{
    /// <summary>How far away a surface sees something, in metres.</summary>
    public float MaxDistance;
    /// <summary>Rougher surfaces don't have them.</summary>
    public float MaxRoughness;
    /// <summary>How far behind something a ray still hits it, in metres.</summary>
    public float Thickness;
    /// <summary>1: they replace the other reflections.</summary>
    public float Intensity;
    /// <summary>Along each ray, up to 256.</summary>
    public int Steps;

    public static unsafe ScreenReflections Default
    {
        get
        {
            NativeScreenReflections n;
            Native.ScreenReflectionsDefault(&n);
            return new()
            {
                MaxDistance = n.MaxDistance, MaxRoughness = n.MaxRoughness, Thickness = n.Thickness,
                Intensity = n.Intensity, Steps = n.Steps,
            };
        }
    }
    internal readonly unsafe NativeScreenReflections ToNative() => new()
    {
        StructSize = (nuint)sizeof(NativeScreenReflections), Enabled = 1, MaxDistance = MaxDistance,
        MaxRoughness = MaxRoughness, Thickness = Thickness, Intensity = Intensity, Steps = Steps,
    };
}

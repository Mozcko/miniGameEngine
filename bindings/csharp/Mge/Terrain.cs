// Terrain (#525): ground as a grid of heights, x to the right and z towards the camera, drawn with less detail in the
// distance. Rigid bodies and capsules stand on it, and all of them follow the edits. Everything but the drawing works in
// headless apps too.
using System.Runtime.InteropServices;
using Mge.Interop;

namespace Mge;

/// <summary>Hills for Terrain.AddNoise; Default = the engine's defaults.</summary>
public record struct TerrainNoise
{
    public uint Seed;
    /// <summary>From -Height to Height; ridged from 0 to Height.</summary>
    public float Height;
    /// <summary>Of the largest hills.</summary>
    public float Size;
    /// <summary>Each one adds hills of half the size and half the height.</summary>
    public int Octaves;
    /// <summary>How far, in metres, everything is pushed around, for less regular shapes.</summary>
    public float Bend;
    /// <summary>Sharp ranges of mountains. Sharpness: 1 = a tent, more = steeper towards the top.</summary>
    public bool Ridged;
    public float Sharpness;

    public static unsafe TerrainNoise Default
    {
        get
        {
            NativeTerrainNoise n;
            Native.TerrainNoiseDefault(&n);
            return new()
            {
                Seed = n.Seed, Height = n.Height, Size = n.Size, Octaves = n.Octaves, Bend = n.Bend,
                Ridged = n.Ridged != 0, Sharpness = n.Sharpness,
            };
        }
    }
}

/// <summary>Where a layer grows by itself. Heights in the world, slopes in degrees (0 is flat). Noise (0 to 1) leaves
/// patches without it.</summary>
public record struct TerrainRule
{
    public int Layer;
    public float MinHeight, MaxHeight, HeightBlend, MinSlope, MaxSlope, SlopeBlend, Strength, Noise, NoiseSize;
    public uint Seed;

    /// <summary>Everywhere.</summary>
    public static unsafe TerrainRule For(int layer)
    {
        NativeTerrainRule n;
        Native.TerrainRuleDefault(&n);
        return new()
        {
            Layer = layer, MinHeight = n.MinHeight, MaxHeight = n.MaxHeight, HeightBlend = n.HeightBlend,
            MinSlope = n.MinSlope, MaxSlope = n.MaxSlope, SlopeBlend = n.SlopeBlend, Strength = n.Strength,
            Noise = n.Noise, NoiseSize = n.NoiseSize, Seed = n.Seed,
        };
    }
}

/// <summary>What a layer looks like; the textures are copied. Default = plain white.</summary>
public record struct TerrainLayer
{
    public Texture? Albedo;
    public Texture? Normal;
    /// <summary>g: roughness, b: metallic; times those below.</summary>
    public Texture? MetallicRoughness;
    public (float R, float G, float B) Color;
    /// <summary>In the world, for one copy of the picture.</summary>
    public float TileSize;
    /// <summary>Both with TerrainSettings.Pbr.</summary>
    public float Roughness, Metallic;
    public float NormalScale;
    /// <summary>Also seen from the sides, for cliffs.</summary>
    public bool Triplanar;

    public static unsafe TerrainLayer Default
    {
        get
        {
            NativeTerrainLayer n;
            Native.TerrainLayerDefault(&n);
            return new()
            {
                Color = (n.Color[0], n.Color[1], n.Color[2]), TileSize = n.TileSize, Roughness = n.Roughness,
                Metallic = n.Metallic, NormalScale = n.NormalScale, Triplanar = n.Triplanar != 0,
            };
        }
    }
}

/// <summary>How all of a terrain is drawn; Default = the engine's defaults.</summary>
public record struct TerrainSettings
{
    /// <summary>Up to how many samples from the camera all are drawn: 96 or more.</summary>
    public float Detail;
    /// <summary>Of a layer. Only before the first layer and the first drawing.</summary>
    public uint TextureSize;
    public bool Pbr, ReceivesDecals;
    /// <summary>0 to 1: brighter and darker patches, so that one doesn't see the pictures repeat.</summary>
    public float Variation, VariationSize;

    public static unsafe TerrainSettings Default
    {
        get
        {
            NativeTerrainSettings n;
            Native.TerrainSettingsDefault(&n);
            return new()
            {
                Detail = n.Detail, TextureSize = n.TextureSize, Pbr = n.Pbr != 0,
                ReceivesDecals = n.ReceivesDecals != 0, Variation = n.Variation, VariationSize = n.VariationSize,
            };
        }
    }
}

/// <summary>Where a capsule is after Terrain.MoveCapsule. OnSteepSlope: steeper than it can climb.</summary>
public readonly record struct TerrainMove((float X, float Y, float Z) Feet, (float X, float Y, float Z) GroundNormal,
                                          bool Grounded, bool OnSteepSlope, bool HitWall);

public sealed unsafe class Terrain : SafeHandle
{
    private Terrain(nint raw) : base(0, true)
    {
        SetHandle(raw);
        if (IsInvalid) throw new MgeException(-1, Marshal.PtrToStringUTF8(Native.LastError()) ?? "");
    }
    /// <summary>Flat. Samples along x and z, 2 or more: 2049 x 2049 with a spacing of 1 are 4 km². origin: where the
    /// first one is. Without an app it can't be drawn.</summary>
    public Terrain(App? app, int samplesX, int samplesZ, float spacing = 1, (float X, float Y, float Z) origin = default)
        : this(Native.TerrainCreate(app?.Raw ?? 0, samplesX, samplesZ, spacing, &origin.X)) { }
    /// <summary>From the brightness of a PNG, its top row at the lowest z: black is minHeight, white maxHeight.</summary>
    public static Terrain FromPng(App? app, string path, float minHeight, float maxHeight, float spacing = 1,
                                  (float X, float Y, float Z) origin = default) =>
        new(Native.TerrainCreateFromPng(app?.Raw ?? 0, path, minHeight, maxHeight, spacing, &origin.X));

    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.TerrainDestroy(handle);
        return true;
    }

    /// <summary>Samples.</summary>
    public (int X, int Z) Size
    {
        get
        {
            int x, z;
            Native.TerrainGetSize(handle, &x, &z);
            return (x, z);
        }
    }
    /// <summary>With everything on it but the bodies made of it: move their Transform.</summary>
    public void SetOrigin((float X, float Y, float Z) origin) => Native.TerrainSetOrigin(handle, &origin.X);

    /// <summary>Over the origin, row after row.</summary>
    public float[] GetHeights()
    {
        var (x, z) = Size;
        var all = new float[x * z];
        fixed (float* p = all) App.Check(Native.TerrainGetHeights(handle, p, (nuint)all.Length));
        return all;
    }
    public void SetHeights(ReadOnlySpan<float> heights)
    {
        fixed (float* p = heights) App.Check(Native.TerrainSetHeights(handle, p, (nuint)heights.Length));
    }
    /// <summary>Adds hills to the heights that there are, so several can be combined.</summary>
    public void AddNoise(TerrainNoise noise)
    {
        var n = new NativeTerrainNoise
        {
            StructSize = (nuint)sizeof(NativeTerrainNoise), Seed = noise.Seed, Height = noise.Height, Size = noise.Size,
            Octaves = noise.Octaves, Bend = noise.Bend, Ridged = (byte)(noise.Ridged ? 1 : 0),
            Sharpness = noise.Sharpness,
        };
        App.Check(Native.TerrainAddNoise(handle, &n));
    }
    /// <summary>A round brush, strongest in the middle; a negative amount digs. After an edit, wake the bodies that lie
    /// there.</summary>
    public void Raise(float x, float z, float radius, float amount) => Native.TerrainRaise(handle, x, z, radius, amount);
    /// <summary>Towards a height in the world; strength 1: all the way.</summary>
    public void Flatten(float x, float z, float radius, float height, float strength = 1) =>
        Native.TerrainFlatten(handle, x, z, radius, height, strength);
    public void Smooth(float x, float z, float radius, float strength = 0.5f)
    {
        if (radius > 0) Native.TerrainSmooth(handle, x, z, radius, strength);
    }
    public void SmoothAll(int times = 1) => Native.TerrainSmooth(handle, 0, 0, 0, times);

    /// <summary>In the world; beyond the border as at the border.</summary>
    public float HeightAt(float x, float z) => Native.TerrainHeightAt(handle, x, z);
    public (float X, float Y, float Z) NormalAt(float x, float z)
    {
        (float X, float Y, float Z) normal = default;
        Native.TerrainNormalAt(handle, x, z, &normal.X);
        return normal;
    }
    /// <summary>The ground that a ray meets.</summary>
    public ((float X, float Y, float Z) Point, (float X, float Y, float Z) Normal)? Raycast(
        (float X, float Y, float Z) origin, (float X, float Y, float Z) direction, float maxDistance)
    {
        (float X, float Y, float Z) point = default, normal = default;
        return Native.TerrainRaycast(handle, &origin.X, &direction.X, maxDistance, &point.X, &normal.X)
            ? (point, normal) : null;
    }

    /// <summary>One of the layers 0 to 7 takes the place of the others, most in the middle. At first, layer 0 is
    /// everywhere.</summary>
    public void Paint(float x, float z, float radius, int layer, float strength = 1) =>
        Native.TerrainPaint(handle, x, z, radius, layer, strength);
    /// <summary>Each rule covers what is there with its layer, one after the other.</summary>
    public void ApplyRules(params TerrainRule[] rules)
    {
        var raw = Array.ConvertAll(rules, r => new NativeTerrainRule
        {
            StructSize = (nuint)sizeof(NativeTerrainRule), Layer = r.Layer, MinHeight = r.MinHeight,
            MaxHeight = r.MaxHeight, HeightBlend = r.HeightBlend, MinSlope = r.MinSlope, MaxSlope = r.MaxSlope,
            SlopeBlend = r.SlopeBlend, Strength = r.Strength, Noise = r.Noise, NoiseSize = r.NoiseSize, Seed = r.Seed,
        });
        fixed (NativeTerrainRule* p = raw)
            if (raw.Length > 0) App.Check(Native.TerrainApplyRules(handle, p, raw.Length));
    }
    /// <summary>The one with the most weight, e.g. for the sound of steps.</summary>
    public int LayerAt(float x, float z) => Native.TerrainLayerAt(handle, x, z);
    public void SetLayer(int index, TerrainLayer layer)
    {
        var n = new NativeTerrainLayer
        {
            StructSize = (nuint)sizeof(NativeTerrainLayer), Albedo = layer.Albedo?.Handle ?? 0,
            Normal = layer.Normal?.Handle ?? 0, MetallicRoughness = layer.MetallicRoughness?.Handle ?? 0,
            TileSize = layer.TileSize, Roughness = layer.Roughness, Metallic = layer.Metallic,
            NormalScale = layer.NormalScale, Triplanar = (byte)(layer.Triplanar ? 1 : 0),
        };
        n.Color[0] = layer.Color.R; n.Color[1] = layer.Color.G; n.Color[2] = layer.Color.B;
        App.Check(Native.TerrainSetLayer(handle, index, &n));
        GC.KeepAlive(layer);
    }
    public void SetSettings(TerrainSettings settings)
    {
        var n = new NativeTerrainSettings
        {
            StructSize = (nuint)sizeof(NativeTerrainSettings), Detail = settings.Detail,
            TextureSize = settings.TextureSize, Pbr = (byte)(settings.Pbr ? 1 : 0),
            ReceivesDecals = (byte)(settings.ReceivesDecals ? 1 : 0), Variation = settings.Variation,
            VariationSize = settings.VariationSize,
        };
        App.Check(Native.TerrainSetSettings(handle, &n));
    }
    /// <summary>In Render, like App.DrawMesh.</summary>
    public void Draw(App app) => Native.DrawTerrain(app.Raw, handle);

    /// <summary>The entity's rigid body becomes the ground, for PhysicsWorld.Step. It needs a Transform, at 0, 0, 0
    /// unless the ground should lie elsewhere.</summary>
    public void SetBody(App app, Entity entity) => App.Check(Native.RigidBodySetTerrain(app.Raw, entity.Value, handle));
    /// <summary>Moves an upright capsule, such as a character, by delta: along the ground, up to slopes of maxSlope
    /// degrees. wasGrounded: after the last step, so that it stays on the ground downhill. Gravity is part of
    /// delta.</summary>
    public TerrainMove MoveCapsule((float X, float Y, float Z) feet, float radius, float height,
                                   (float X, float Y, float Z) delta, float maxSlope = 45, bool wasGrounded = false)
    {
        NativeTerrainMove m;
        App.Check(Native.TerrainMoveCapsule(handle, &feet.X, radius, height, &delta.X, maxSlope,
                                            (byte)(wasGrounded ? 1 : 0), &m));
        return new((m.Feet[0], m.Feet[1], m.Feet[2]), (m.GroundNormal[0], m.GroundNormal[1], m.GroundNormal[2]),
                   m.Grounded != 0, m.OnSteepSlope != 0, m.HitWall != 0);
    }
}

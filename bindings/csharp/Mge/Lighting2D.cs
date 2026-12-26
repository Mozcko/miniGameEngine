// Sprites and 2D lights (#529): point and spot lights, shadows and normal maps for what is drawn in 2D.
using System.Runtime.InteropServices;
using Mge.Interop;

namespace Mge;

/// <summary>For App.Sprite. Start from Default: the whole texture, 32 x 32.</summary>
public record struct Sprite
{
    /// <summary>Of the pivot, in logical pixels.</summary>
    public (float X, float Y) Position;
    /// <summary>Below 0: mirrored.</summary>
    public (float X, float Y) Size;
    /// <summary>In the sprite, 0..1: its middle by default.</summary>
    public (float X, float Y) Pivot;
    /// <summary>Radians, clockwise.</summary>
    public float Rotation;
    /// <summary>The part of the texture; v goes up: 0, 0 is its bottom left.</summary>
    public (float U, float V) UvMin, UvMax;
    public (float R, float G, float B, float A) Tint;
    public bool FlipX, FlipY;
    /// <summary>Pixel art.</summary>
    public bool Nearest;
    /// <summary>For lights: x to the right of the texture, y to its top.</summary>
    public Texture? NormalMap;

    public static Sprite Default => new()
    {
        Size = (32, 32),
        Pivot = (0.5f, 0.5f),
        UvMax = (1, 1),
        Tint = (1, 1, 1, 1),
    };
    internal readonly unsafe NativeSprite ToNative()
    {
        NativeSprite n;
        Native.SpriteDefault(&n);
        n.Position[0] = Position.X; n.Position[1] = Position.Y;
        n.Size[0] = Size.X; n.Size[1] = Size.Y;
        n.Pivot[0] = Pivot.X; n.Pivot[1] = Pivot.Y;
        n.Rotation = Rotation;
        n.UvMin[0] = UvMin.U; n.UvMin[1] = UvMin.V;
        n.UvMax[0] = UvMax.U; n.UvMax[1] = UvMax.V;
        n.Tint[0] = Tint.R; n.Tint[1] = Tint.G; n.Tint[2] = Tint.B; n.Tint[3] = Tint.A;
        n.FlipX = FlipX ? (byte)1 : (byte)0;
        n.FlipY = FlipY ? (byte)1 : (byte)0;
        n.Nearest = Nearest ? (byte)1 : (byte)0;
        n.NormalMap = NormalMap?.Handle ?? 0;
        return n;
    }
}

/// <summary>A point light, or a spot with OuterAngle below 180. In world units: usually pixels.</summary>
public record struct Light2D
{
    public (float R, float G, float B) Color;
    public float Intensity;
    /// <summary>There it ends.</summary>
    public float Range;
    /// <summary>Over the picture. Lower: normal maps are seen more. 0: they don't count.</summary>
    public float Height;
    /// <summary>Spots: degrees from the direction with all the light.</summary>
    public float InnerAngle;
    /// <summary>Where the light of spots ends. 180: a point light.</summary>
    public float OuterAngle;
    /// <summary>Of the edges of its shadows.</summary>
    public float Softness;
    public bool CastsShadow;

    public static unsafe Light2D Default
    {
        get
        {
            NativeLight2D n;
            Native.Light2DDefault(&n);
            return new()
            {
                Color = (n.Color[0], n.Color[1], n.Color[2]),
                Intensity = n.Intensity,
                Range = n.Range,
                Height = n.Height,
                InnerAngle = n.InnerAngle,
                OuterAngle = n.OuterAngle,
                Softness = n.Softness,
                CastsShadow = n.CastsShadow != 0,
            };
        }
    }
}

/// <summary>Lights and what stops them, with y down as in Camera2D. Each frame: Clear, add what is there, and
/// App.SetLighting2D.</summary>
public sealed unsafe class Lighting2D : SafeHandle
{
    public Lighting2D() : base(0, true) => SetHandle(Native.Lighting2DCreate());
    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.Lighting2DDestroy(handle);
        return true;
    }
    internal nint Raw => handle;

    /// <summary>Everywhere, also in shadows.</summary>
    public void SetAmbient(float r, float g, float b)
    {
        float* c = stackalloc float[] { r, g, b };
        App.Check(Native.Lighting2DSetAmbient(handle, c));
    }
    /// <summary>How deep light gets into what stops it.</summary>
    public void SetDepth(float depth) => App.Check(Native.Lighting2DSetDepth(handle, depth));
    /// <summary>Without lights and shapes.</summary>
    public void Clear() => Native.Lighting2DClear(handle);
    /// <summary>direction: of spots, in radians; 0 is to the right, and more is clockwise.</summary>
    public void AddLight(Light2D light, float x, float y, float direction = 0)
    {
        NativeLight2D n = default;
        n.StructSize = (nuint)sizeof(NativeLight2D);
        n.Color[0] = light.Color.R; n.Color[1] = light.Color.G; n.Color[2] = light.Color.B;
        n.Intensity = light.Intensity;
        n.Range = light.Range;
        n.Height = light.Height;
        n.InnerAngle = light.InnerAngle;
        n.OuterAngle = light.OuterAngle;
        n.Softness = light.Softness;
        n.CastsShadow = light.CastsShadow ? (byte)1 : (byte)0;
        App.Check(Native.Lighting2DAddLight(handle, &n, x, y, direction));
    }
    /// <summary>A shape that light doesn't go through: its corners, or those of a line if it isn't closed.</summary>
    public void AddOccluder(ReadOnlySpan<(float X, float Y)> points, bool closed = true)
    {
        fixed ((float X, float Y)* p = points) App.Check(Native.Lighting2DAddOccluder(handle, (float*)p, points.Length, closed));
    }
    /// <summary>Tiles as rows [y, x] from the top; those that are true stop light. The first one starts at origin.</summary>
    public void AddTiles(bool[,] solid, (float X, float Y) tileSize, (float X, float Y) origin = default)
    {
        float* size = stackalloc float[] { tileSize.X, tileSize.Y };
        float* start = stackalloc float[] { origin.X, origin.Y };
        fixed (bool* p = solid) App.Check(Native.Lighting2DAddTiles(handle, (byte*)p, solid.GetLength(1), solid.GetLength(0), size, start));
    }
    /// <summary>For LightAt without drawing. App.SetLighting2D does it too, for what is on screen.</summary>
    public void Build((float X, float Y) min, (float X, float Y) max)
    {
        float* low = stackalloc float[] { min.X, min.Y };
        float* high = stackalloc float[] { max.X, max.Y };
        App.Check(Native.Lighting2DBuild(handle, low, high));
    }
    /// <summary>The light there, as built, for a surface that faces the camera: is the player in the dark?</summary>
    public (float R, float G, float B) LightAt(float x, float y)
    {
        float* c = stackalloc float[3];
        App.Check(Native.Lighting2DLightAt(handle, x, y, c));
        return (c[0], c[1], c[2]);
    }
}

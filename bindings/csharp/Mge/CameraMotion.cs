// Ways through points, and cameras in the hands of somebody or after a blow (#547), over the C API
using System.Runtime.InteropServices;
using Mge.Interop;

namespace Mge;

/// <summary>A smooth way through points, for cameras, trains or patrols, measured in metres: whatever goes along it has the
/// speed that it wants. It needs no app.</summary>
public sealed unsafe class Spline : SafeHandle
{
    /// <summary>It needs two points or more. closed: back to the first one.</summary>
    public Spline(IReadOnlyList<(float X, float Y, float Z)> points, bool closed = false) : base(0, true)
    {
        var flat = new float[points.Count * 3];
        for (int i = 0; i < points.Count; ++i)
            (flat[3 * i], flat[3 * i + 1], flat[3 * i + 2]) = points[i];
        fixed (float* p = flat) SetHandle(Native.SplineCreate(p, points.Count, closed));
        if (IsInvalid) throw App.LastError(-1);
    }
    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.SplineDestroy(handle);
        return true;
    }

    public float Length => Native.SplineLength(handle);
    /// <summary>distance from the start: beyond the ends, the ends; if it's closed, round and round.</summary>
    public (float X, float Y, float Z) At(float distance)
    {
        var p = stackalloc float[3];
        Native.SplineAt(handle, distance, p);
        return (p[0], p[1], p[2]);
    }
    /// <summary>Where it goes there, of length 1.</summary>
    public (float X, float Y, float Z) Direction(float distance)
    {
        var p = stackalloc float[3];
        Native.SplineDirection(handle, distance, p);
        return (p[0], p[1], p[2]);
    }
    /// <summary>The distance of its place closest to a point.</summary>
    public float Nearest((float X, float Y, float Z) point)
    {
        var p = stackalloc float[] { point.X, point.Y, point.Z };
        return Native.SplineNearest(handle, p);
    }
}

/// <summary>A camera in the hands of somebody. A function of the time: a replay gives the same picture.</summary>
[StructLayout(LayoutKind.Sequential)]
public unsafe struct CameraNoise
{
    /// <summary>As far as it turns, more or less.</summary>
    public float Degrees;
    /// <summary>As far as it moves.</summary>
    public float Metres;
    /// <summary>How often it goes from one side to the other.</summary>
    public float Hertz;
    /// <summary>Each one moves in its own way.</summary>
    public uint Seed;

    /// <summary>strength 1: a calm person. 3: somebody who runs.</summary>
    public static CameraNoise Handheld(float strength = 1, uint seed = 0)
    {
        CameraNoise noise;
        Native.CameraNoiseHandheld(strength, seed, &noise);
        return noise;
    }

    /// <summary>Moves a camera before it is drawn: don't keep the result for the next frame.</summary>
    public readonly void Apply(float seconds, ref (float X, float Y, float Z) position,
        ref (float X, float Y, float Z, float W) rotation)
    {
        var noise = this;
        var p = stackalloc float[] { position.X, position.Y, position.Z };
        var r = stackalloc float[] { rotation.X, rotation.Y, rotation.Z, rotation.W };
        App.Check(Native.CameraNoiseApply(&noise, seconds, p, r));
        position = (p[0], p[1], p[2]);
        rotation = (r[0], r[1], r[2], r[3]);
    }

    /// <summary>The same, after a blow. strength 1: an explosion near by. seconds: since it; it's over after
    /// duration.</summary>
    public static void Shake(float strength, float seconds, ref (float X, float Y, float Z) position,
        ref (float X, float Y, float Z, float W) rotation, float duration = 0.6f, uint seed = 0)
    {
        var p = stackalloc float[] { position.X, position.Y, position.Z };
        var r = stackalloc float[] { rotation.X, rotation.Y, rotation.Z, rotation.W };
        App.Check(Native.CameraShakeApply(strength, seconds, duration, seed, p, r));
        position = (p[0], p[1], p[2]);
        rotation = (r[0], r[1], r[2], r[3]);
    }
}

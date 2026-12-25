// Ropes and cloths (#512): grids of particles in world space, one row for a rope, that PhysicsWorld.Step moves.
// They collide with voxels, rigid bodies and characters but don't push them.
using Mge.Interop;

namespace Mge;

/// <summary>What a rope or cloth is made of; Default = the engine's defaults.</summary>
public record struct SoftBodyDesc
{
    /// <summary>Half the thickness.</summary>
    public float Radius;
    /// <summary>kg, of the whole.</summary>
    public float Mass;
    public float Friction;
    public float GravityScale;
    /// <summary>Speed that it loses, 1/s.</summary>
    public float Damping;
    /// <summary>How much air slows it down and wind pushes it.</summary>
    public float Drag;
    /// <summary>Rope: share that it gets longer per N. Cloth: per N on each metre.</summary>
    public float Stretch;
    /// <summary>Cloth: how much its squares give into rhombs, m/N. More = softer folds.</summary>
    public float Shear;
    /// <summary>Against bending. Rope: N·m² (1 = a hose), cloth: N·m (0.01 = canvas).</summary>
    public float Stiffness;
    public bool CanSleep;

    public static unsafe SoftBodyDesc Default
    {
        get
        {
            NativeSoftBodyDesc r;
            Native.SoftBodyDescDefault(&r);
            return new SoftBodyDesc
            {
                Radius = r.Radius, Mass = r.Mass, Friction = r.Friction, GravityScale = r.GravityScale,
                Damping = r.Damping, Drag = r.Drag, Stretch = r.Stretch, Shear = r.Shear, Stiffness = r.Stiffness,
                CanSleep = r.CanSleep != 0,
            };
        }
    }

    internal readonly unsafe NativeSoftBodyDesc ToNative() => new()
    {
        StructSize = (nuint)sizeof(NativeSoftBodyDesc), Radius = Radius, Mass = Mass, Friction = Friction,
        GravityScale = GravityScale, Damping = Damping, Drag = Drag, Stretch = Stretch, Shear = Shear,
        Stiffness = Stiffness, CanSleep = (byte)(CanSleep ? 1 : 0),
    };
}

/// <summary>A soft body after the last step. Rows 1 = a rope.</summary>
public readonly record struct SoftBodyState(int Columns, int Rows, int Pins, bool Sleeping);

/// <summary>How a soft body looks; Default = the engine's defaults.</summary>
public record struct SoftMeshOptions
{
    /// <summary>Of a rope.</summary>
    public int Sides;
    /// <summary>Of a rope: pieces drawn between two particles.</summary>
    public int Smoothing;
    public (float R, float G, float B, float A) Color;
    /// <summary>Cloth: the whole of it is 0..UvScale. Rope: around, and per metre.</summary>
    public (float U, float V) UvScale;

    public static unsafe SoftMeshOptions Default
    {
        get
        {
            NativeSoftMeshOptions r;
            Native.SoftMeshOptionsDefault(&r);
            return new SoftMeshOptions
            {
                Sides = r.Sides, Smoothing = r.Smoothing, Color = (r.Color[0], r.Color[1], r.Color[2], r.Color[3]),
                UvScale = (r.UvScale[0], r.UvScale[1]),
            };
        }
    }

    internal readonly unsafe NativeSoftMeshOptions ToNative()
    {
        var r = new NativeSoftMeshOptions { StructSize = (nuint)sizeof(NativeSoftMeshOptions), Sides = Sides, Smoothing = Smoothing };
        r.Color[0] = Color.R;
        r.Color[1] = Color.G;
        r.Color[2] = Color.B;
        r.Color[3] = Color.A;
        r.UvScale[0] = UvScale.U;
        r.UvScale[1] = UvScale.V;
        return r;
    }
}

/// <summary>The rope or cloth of an entity, which needs no Transform. Particle (column, row) is
/// row * columns + column.</summary>
public static unsafe class SoftBody
{
    /// <summary>Adds or replaces it with a rope of 2 particles or more. length 0 = the distance between the ends; if
    /// longer it hangs down. It needs pins to stay up.</summary>
    public static void SetRope(App app, Entity e, (float X, float Y, float Z) from, (float X, float Y, float Z) to,
        int particles, float length = 0, SoftBodyDesc? desc = null)
    {
        float* f = stackalloc float[] { from.X, from.Y, from.Z };
        float* t = stackalloc float[] { to.X, to.Y, to.Z };
        var d = (desc ?? SoftBodyDesc.Default).ToNative();
        App.Check(Native.SoftBodySetRope(app.Raw, e.Value, f, t, particles, length, &d));
    }
    /// <summary>A rectangle from its corner (0, 0) along right, with `columns` particles (2 or more), and along
    /// down.</summary>
    public static void SetCloth(App app, Entity e, (float X, float Y, float Z) corner, (float X, float Y, float Z) right,
        (float X, float Y, float Z) down, int columns, int rows, SoftBodyDesc? desc = null)
    {
        float* c = stackalloc float[] { corner.X, corner.Y, corner.Z };
        float* r = stackalloc float[] { right.X, right.Y, right.Z };
        float* w = stackalloc float[] { down.X, down.Y, down.Z };
        var d = (desc ?? SoftBodyDesc.Default).ToNative();
        App.Check(Native.SoftBodySetCloth(app.Raw, e.Value, c, r, w, columns, rows, &d));
    }
    /// <summary>Changes the settings of the one that it has, and wakes it.</summary>
    public static void SetDesc(App app, Entity e, SoftBodyDesc desc)
    {
        var d = desc.ToNative();
        App.Check(Native.SoftBodySetDesc(app.Raw, e.Value, &d));
    }
    public static bool Has(App app, Entity e) => Native.SoftBodyHas(app.Raw, e.Value);
    public static void Remove(App app, Entity e) => Native.SoftBodyRemove(app.Raw, e.Value);

    /// <summary>Holds a particle where it is now: to an entity with a Transform, that it follows, or to the world
    /// (null).</summary>
    public static void Pin(App app, Entity e, uint particle, Entity? to = null) =>
        App.Check(Native.SoftBodyPin(app.Raw, e.Value, particle, (to ?? Entity.Null).Value));
    public static void Unpin(App app, Entity e, uint particle) => App.Check(Native.SoftBodyUnpin(app.Raw, e.Value, particle));
    public static void Wake(App app, Entity e) => App.Check(Native.SoftBodyWake(app.Raw, e.Value));
    /// <summary>All of it at once, with its pins to the world: teleports.</summary>
    public static void Shift(App app, Entity e, (float X, float Y, float Z) offset)
    {
        float* o = stackalloc float[] { offset.X, offset.Y, offset.Z };
        App.Check(Native.SoftBodyShift(app.Raw, e.Value, o));
    }

    /// <summary>Null if it has none.</summary>
    public static SoftBodyState? GetState(App app, Entity e)
    {
        var r = new NativeSoftBodyState { StructSize = (nuint)sizeof(NativeSoftBodyState) };
        if (Native.SoftBodyGetState(app.Raw, e.Value, &r) != 0) return null;
        return new SoftBodyState(r.Columns, r.Rows, r.Pins, r.Sleeping != 0);
    }
    /// <summary>Where its particles are; empty if it has none.</summary>
    public static (float X, float Y, float Z)[] Positions(App app, Entity e)
    {
        // Not straight into the tuples: they are larger than their 3 floats
        var floats = new float[3 * Native.SoftBodyPositions(app.Raw, e.Value, null, 0)];
        fixed (float* p = floats) Native.SoftBodyPositions(app.Raw, e.Value, p, floats.Length / 3);
        var positions = new (float X, float Y, float Z)[floats.Length / 3];
        for (int i = 0; i < positions.Length; ++i)
            positions[i] = (floats[3 * i], floats[3 * i + 1], floats[3 * i + 2]);
        return positions;
    }

    /// <summary>Makes of a mesh from Mesh.Dynamic the shape of the soft body, in world space (draw it with an identity
    /// matrix), between its last two steps: alpha = App.Alpha. Once per frame.</summary>
    public static void UpdateMesh(App app, Entity e, Mesh mesh, float alpha, SoftMeshOptions? options = null)
    {
        var o = (options ?? SoftMeshOptions.Default).ToNative();
        App.Check(Native.SoftBodyUpdateMesh(app.Raw, e.Value, mesh.Handle, alpha, &o));
        GC.KeepAlive(mesh);
    }
}

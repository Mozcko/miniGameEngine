// Rigid bodies on the engine's own solver (#507): boxes, spheres, capsules and static triangle meshes that rotate,
// against each other and voxel worlds. Always present, headless and deterministic.
using System.Runtime.InteropServices;
using Mge.Interop;

namespace Mge;

/// <summary>Capsule: along the body's y axis. Mesh: static triangles, whatever the mass.</summary>
public enum BodyShape { Box = 0, Sphere = 1, Capsule = 2, Mesh = 3 }

/// <summary>Triangles for bodies with BodyShape.Mesh, in the space of their body. A body keeps them after Dispose.</summary>
public sealed unsafe class CollisionMesh : SafeHandle
{
    private CollisionMesh(nint raw) : base(0, true) => SetHandle(raw);
    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.CollisionMeshDestroy(handle);
        return true;
    }

    /// <summary>Positions (xyz per vertex) and 3 indices per triangle. Null if no triangle is usable.</summary>
    public static CollisionMesh? Create(ReadOnlySpan<float> positions, ReadOnlySpan<uint> indices)
    {
        if (positions.Length % 3 != 0) throw new ArgumentException("xyz per vertex expected", nameof(positions));
        fixed (float* p = positions)
        fixed (uint* i = indices)
        {
            nint raw = Native.CollisionMeshCreate(p, (nuint)(positions.Length / 3), i, (nuint)indices.Length);
            return raw == 0 ? null : new CollisionMesh(raw);
        }
    }

    internal nint Raw => handle;
}

/// <summary>A rigid body; start from For or one of the shapes, which rotate.</summary>
public record struct BodyDesc
{
    public BodyShape Shape;
    public (float X, float Y, float Z) HalfExtents;
    /// <summary>Height: of a capsule, with both caps.</summary>
    public float Radius, Height;
    /// <summary>Always null in what GetBody returns.</summary>
    public CollisionMesh? Mesh;
    /// <summary>kg; 0 = static, or with a velocity a moving platform that nothing stops.</summary>
    public float Mass;
    public float Friction, Restitution, GravityScale, LinearDamping, AngularDamping;
    /// <summary>False: only moves, and a box stays aligned with the axes (cheaper).</summary>
    public bool Rotates;
    public (float X, float Y, float Z) Velocity;
    /// <summary>rad/s around the world's axes.</summary>
    public (float X, float Y, float Z) AngularVelocity;
    /// <summary>Only read: resting on something after the last step.</summary>
    public bool Grounded;
    /// <summary>At rest, it costs nothing until something disturbs it (bodies that rotate).</summary>
    public bool CanSleep;
    /// <summary>Only read.</summary>
    public bool Sleeping;

    /// <summary>The engine's defaults for a shape: 1 kg that rotates.</summary>
    public static unsafe BodyDesc For(BodyShape shape)
    {
        NativeRigidBodyDesc r;
        Native.RigidBodyDescDefault(&r, (int)shape);
        return FromNative(r);
    }
    public static BodyDesc Box((float X, float Y, float Z) halfExtents, float mass = 1) =>
        For(BodyShape.Box) with { HalfExtents = halfExtents, Mass = mass };
    public static BodyDesc Sphere(float radius, float mass = 1) => For(BodyShape.Sphere) with { Radius = radius, Mass = mass };
    public static BodyDesc Capsule(float radius, float height, float mass = 1) =>
        For(BodyShape.Capsule) with { Radius = radius, Height = height, Mass = mass };
    /// <summary>Level geometry: it never moves.</summary>
    public static BodyDesc StaticMesh(CollisionMesh mesh) => For(BodyShape.Mesh) with { Mesh = mesh };

    internal static unsafe BodyDesc FromNative(in NativeRigidBodyDesc r) => new()
    {
        Shape = (BodyShape)r.Shape, HalfExtents = (r.HalfExtents[0], r.HalfExtents[1], r.HalfExtents[2]), Radius = r.Radius,
        Height = r.Height, Mass = r.Mass, Friction = r.Friction, Restitution = r.Restitution, GravityScale = r.GravityScale,
        LinearDamping = r.LinearDamping, AngularDamping = r.AngularDamping, Rotates = r.Rotates != 0,
        Velocity = (r.Velocity[0], r.Velocity[1], r.Velocity[2]),
        AngularVelocity = (r.AngularVelocity[0], r.AngularVelocity[1], r.AngularVelocity[2]), Grounded = r.Grounded != 0,
        CanSleep = r.CanSleep != 0, Sleeping = r.Sleeping != 0,
    };

    internal readonly unsafe NativeRigidBodyDesc ToNative()
    {
        var r = new NativeRigidBodyDesc
        {
            StructSize = (nuint)sizeof(NativeRigidBodyDesc), Shape = (int)Shape, Radius = Radius, Height = Height,
            Mesh = Mesh?.Raw ?? 0, Mass = Mass, Friction = Friction, Restitution = Restitution, GravityScale = GravityScale,
            LinearDamping = LinearDamping, AngularDamping = AngularDamping, Rotates = (byte)(Rotates ? 1 : 0),
            CanSleep = (byte)(CanSleep ? 1 : 0),
        };
        r.HalfExtents[0] = HalfExtents.X; r.HalfExtents[1] = HalfExtents.Y; r.HalfExtents[2] = HalfExtents.Z;
        r.Velocity[0] = Velocity.X; r.Velocity[1] = Velocity.Y; r.Velocity[2] = Velocity.Z;
        r.AngularVelocity[0] = AngularVelocity.X; r.AngularVelocity[1] = AngularVelocity.Y; r.AngularVelocity[2] = AngularVelocity.Z;
        return r;
    }
}

/// <summary>Moves the entities of an app that have a rigid body and a Transform (the center of the body).</summary>
public sealed unsafe class PhysicsWorld : SafeHandle
{
    /// <summary>gravity null = (0, -28, 0), the one of character controllers. substeps: small steps per Step for
    /// bodies that rotate, more for tall stacks and fast spins.</summary>
    public PhysicsWorld((float X, float Y, float Z)? gravity = null, int substeps = 4) : base(0, true)
    {
        ArgumentOutOfRangeException.ThrowIfLessThan(substeps, 1);
        var g = gravity.GetValueOrDefault();
        float* p = stackalloc float[] { g.X, g.Y, g.Z };
        SetHandle(Native.PhysicsWorldCreate(gravity is null ? null : p));
        App.Check(Native.PhysicsWorldSetSubsteps(handle, substeps));
    }
    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.PhysicsWorldDestroy(handle);
        return true;
    }

    /// <summary>Bodies that rotate sleep after delay seconds without going anywhere faster than velocity (m/s).
    /// velocity 0 = never.</summary>
    public void SetSleep(float velocity = 0.05f, float delay = 0.5f) => App.Check(Native.PhysicsWorldSetSleep(handle, velocity, delay));
    /// <summary>How many sleep, after the last step.</summary>
    public int SleepingCount => Native.PhysicsWorldSleepingCount(handle);

    /// <summary>Call it from FixedUpdate. Bodies also collide with the solid blocks of voxels.</summary>
    public void Step(App app, float dt, VoxelWorld? voxels = null)
    {
        App.Check(Native.PhysicsWorldStep(handle, app.Raw, voxels?.DangerousGetHandle() ?? 0, dt));
        GC.KeepAlive(voxels);
    }

    /// <summary>Adds or replaces the entity's rigid body.</summary>
    public static void SetBody(App app, Entity e, BodyDesc body)
    {
        var r = body.ToNative();
        App.Check(Native.RigidBodySetDesc(app.Raw, e.Value, &r));
        GC.KeepAlive(body.Mesh);
    }
    /// <summary>The entity's rigid body as the last step left it.</summary>
    public static BodyDesc? GetBody(App app, Entity e)
    {
        var r = new NativeRigidBodyDesc { StructSize = (nuint)sizeof(NativeRigidBodyDesc) };
        return Native.RigidBodyGetDesc(app.Raw, e.Value, &r) == 0 ? BodyDesc.FromNative(r) : null;
    }
    /// <summary>Null keeps the current one.</summary>
    public static void SetVelocity(App app, Entity e, (float X, float Y, float Z)? linear, (float X, float Y, float Z)? angular = null)
    {
        var l = linear.GetValueOrDefault();
        var a = angular.GetValueOrDefault();
        float* pl = stackalloc float[] { l.X, l.Y, l.Z };
        float* pa = stackalloc float[] { a.X, a.Y, a.Z };
        App.Check(Native.RigidBodySetVelocity(app.Raw, e.Value, linear is null ? null : pl, angular is null ? null : pa));
    }
    /// <summary>Hits, velocities, contacts and new positions wake a body by themselves: this is for anything else.</summary>
    public static void Wake(App app, Entity e) => App.Check(Native.RigidBodyWake(app.Raw, e.Value));
    /// <summary>A hit, in kg·m/s, at a point in world space (null: at the center, without spin).</summary>
    public static void ApplyImpulse(App app, Entity e, (float X, float Y, float Z) impulse, (float X, float Y, float Z)? point = null)
    {
        var at = point.GetValueOrDefault();
        float* pi = stackalloc float[] { impulse.X, impulse.Y, impulse.Z };
        float* pp = stackalloc float[] { at.X, at.Y, at.Z };
        App.Check(Native.RigidBodyApplyImpulse(app.Raw, e.Value, pi, point is null ? null : pp));
    }
}

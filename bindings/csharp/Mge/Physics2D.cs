// 2D rigid bodies (#510): boxes, circles, capsules and convex polygons in the xy plane of their Transform, y down,
// that roll, stack and hang from joints, against each other and tiles. Headless and deterministic. Angles and spins
// are around z, clockwise on screen.
using System.Runtime.InteropServices;
using Mge.Interop;

namespace Mge;

/// <summary>Capsule: along the body's y axis.</summary>
public enum Shape2D { Box = 0, Circle = 1, Capsule = 2, Polygon = 3 }

/// <summary>A 2D collider and body; start from For or one of the shapes, which rotate.</summary>
public record struct Body2DDesc
{
    public Shape2D Shape;
    public (float X, float Y) HalfExtents;
    /// <summary>Height: of a capsule, with both caps.</summary>
    public float Radius, Height;
    /// <summary>Polygon: 3 to 8 points. It is their convex hull.</summary>
    public (float X, float Y)[]? Corners;
    /// <summary>From the Transform to the shape.</summary>
    public (float X, float Y) Offset;
    /// <summary>Bits: the layers it is on, and those that it interacts with.</summary>
    public uint Layer, Mask;
    /// <summary>Stops nothing: see PhysicsWorld2D.TriggerEvents.</summary>
    public bool IsTrigger;
    /// <summary>A box with mass 0: only stops what comes from above.</summary>
    public bool OneWay;
    public bool Rotates;
    /// <summary>0 = nothing moves it but the game, through its Transform, and it pushes what is on it.</summary>
    public float Mass;
    public float Friction, Restitution, GravityScale, LinearDamping, AngularDamping;
    public (float X, float Y) Velocity;
    /// <summary>rad/s.</summary>
    public float AngularVelocity;
    /// <summary>Only read: resting on something after the last step.</summary>
    public bool Grounded;
    /// <summary>At rest, it costs nothing until something disturbs it.</summary>
    public bool CanSleep;
    /// <summary>Only read.</summary>
    public bool Sleeping;

    /// <summary>The engine's defaults for a shape: mass 1, rotates, on layer 1 and in contact with all.</summary>
    public static unsafe Body2DDesc For(Shape2D shape)
    {
        NativeBody2DDesc r;
        Native.Body2DDescDefault(&r, (int)shape);
        return FromNative(r);
    }
    public static Body2DDesc Box((float X, float Y) halfExtents, float mass = 1) =>
        For(Shape2D.Box) with { HalfExtents = halfExtents, Mass = mass };
    public static Body2DDesc Circle(float radius, float mass = 1) => For(Shape2D.Circle) with { Radius = radius, Mass = mass };
    public static Body2DDesc Capsule(float radius, float height, float mass = 1) =>
        For(Shape2D.Capsule) with { Radius = radius, Height = height, Mass = mass };
    public static Body2DDesc Polygon((float X, float Y)[] corners, float mass = 1) =>
        For(Shape2D.Polygon) with { Corners = corners, Mass = mass };

    internal static unsafe Body2DDesc FromNative(in NativeBody2DDesc r)
    {
        var corners = new (float, float)[r.CornerCount];
        for (int i = 0; i < corners.Length; ++i) corners[i] = (r.Corners[2 * i], r.Corners[2 * i + 1]);
        return new()
        {
            Shape = (Shape2D)r.Shape, HalfExtents = (r.HalfExtents[0], r.HalfExtents[1]), Radius = r.Radius, Height = r.Height,
            Corners = corners.Length > 0 ? corners : null, Offset = (r.Offset[0], r.Offset[1]), Layer = r.Layer, Mask = r.Mask,
            IsTrigger = r.IsTrigger != 0, OneWay = r.OneWay != 0, Rotates = r.Rotates != 0, Mass = r.Mass, Friction = r.Friction,
            Restitution = r.Restitution, GravityScale = r.GravityScale, LinearDamping = r.LinearDamping,
            AngularDamping = r.AngularDamping, Velocity = (r.Velocity[0], r.Velocity[1]), AngularVelocity = r.AngularVelocity,
            Grounded = r.Grounded != 0, CanSleep = r.CanSleep != 0, Sleeping = r.Sleeping != 0,
        };
    }

    internal readonly unsafe NativeBody2DDesc ToNative()
    {
        var r = new NativeBody2DDesc
        {
            StructSize = (nuint)sizeof(NativeBody2DDesc), Shape = (int)Shape, Radius = Radius, Height = Height, Layer = Layer,
            Mask = Mask, IsTrigger = (byte)(IsTrigger ? 1 : 0), OneWay = (byte)(OneWay ? 1 : 0), Rotates = (byte)(Rotates ? 1 : 0),
            Mass = Mass, Friction = Friction, Restitution = Restitution, GravityScale = GravityScale,
            LinearDamping = LinearDamping, AngularDamping = AngularDamping, AngularVelocity = AngularVelocity,
            CanSleep = (byte)(CanSleep ? 1 : 0),
        };
        r.HalfExtents[0] = HalfExtents.X; r.HalfExtents[1] = HalfExtents.Y;
        r.Offset[0] = Offset.X; r.Offset[1] = Offset.Y;
        r.Velocity[0] = Velocity.X; r.Velocity[1] = Velocity.Y;
        if (Corners is { } corners)
        {
            if (corners.Length > NativeBody2DDesc.MaxCorners) throw new ArgumentException("A polygon has up to 8 corners");
            r.CornerCount = corners.Length;
            for (int i = 0; i < corners.Length; ++i) (r.Corners[2 * i], r.Corners[2 * i + 1]) = corners[i];
        }
        return r;
    }
}

/// <summary>Up and Down: towards the right. The Low and High ones are half as steep: two tiles each.</summary>
public enum Tile2D : byte
{
    Empty = 0, Solid = 1,
    /// <summary>Only stops what comes from above.</summary>
    OneWay = 2,
    SlopeUp = 3, SlopeDown = 4, SlopeUpLow = 5, SlopeUpHigh = 6, SlopeDownHigh = 7, SlopeDownLow = 8,
}

/// <summary>Entity null: a tile.</summary>
public readonly record struct RaycastHit2D(Entity? Entity, (float X, float Y) Point, (float X, float Y) Normal, float Distance);

/// <summary>Entered false: it left.</summary>
public readonly record struct TriggerEvent2D(Entity Trigger, Entity Other, bool Entered);

public enum Joint2DType { Weld = 0, Revolute = 1, Distance = 2 }

/// <summary>How a joint is built (anchors in world space); start from Joint2DDesc.For(type). Revolute limits are in
/// radians, and Distance ones below 0 are the distance now. BreakForce 0 = unbreakable, and a Distance with a
/// Frequency above 0 (Hz) is a spring.</summary>
public record struct Joint2DDesc
{
    public Joint2DType Type;
    public (float X, float Y) Anchor, AnchorB;
    public float MinLimit, MaxLimit;
    public bool Motor;
    public float MotorSpeed, MaxMotorTorque, BreakForce, Frequency, Damping;
    /// <summary>Whether the two bodies also collide with each other.</summary>
    public bool CollideConnected;

    public static unsafe Joint2DDesc For(Joint2DType type)
    {
        NativeJoint2DDesc r;
        Native.Joint2DDescDefault(&r, (int)type);
        return new Joint2DDesc
        {
            Type = type, Anchor = (r.Anchor[0], r.Anchor[1]), AnchorB = (r.AnchorB[0], r.AnchorB[1]), MinLimit = r.MinLimit,
            MaxLimit = r.MaxLimit, Motor = r.Motor != 0, MotorSpeed = r.MotorSpeed, MaxMotorTorque = r.MaxMotorTorque,
            BreakForce = r.BreakForce, Frequency = r.Frequency, Damping = r.Damping, CollideConnected = r.CollideConnected != 0,
        };
    }

    internal readonly unsafe NativeJoint2DDesc ToNative()
    {
        var r = new NativeJoint2DDesc
        {
            StructSize = (nuint)sizeof(NativeJoint2DDesc), Type = (int)Type, MinLimit = MinLimit, MaxLimit = MaxLimit,
            Motor = (byte)(Motor ? 1 : 0), MotorSpeed = MotorSpeed, MaxMotorTorque = MaxMotorTorque, BreakForce = BreakForce,
            Frequency = Frequency, Damping = Damping, CollideConnected = (byte)(CollideConnected ? 1 : 0),
        };
        r.Anchor[0] = Anchor.X; r.Anchor[1] = Anchor.Y;
        r.AnchorB[0] = AnchorB.X; r.AnchorB[1] = AnchorB.Y;
        return r;
    }
}

/// <summary>Moves the entities of an app that have a 2D body and a Transform.</summary>
public sealed unsafe class PhysicsWorld2D : SafeHandle
{
    /// <summary>gravity null = (0, 35). substeps: small steps per Step, more for tall stacks and heavy loads on chains.
    /// unit: size of a common body, 32 or so if the world is in pixels.</summary>
    public PhysicsWorld2D((float X, float Y)? gravity = null, int substeps = 4, float unit = 1) : base(0, true)
    {
        ArgumentOutOfRangeException.ThrowIfLessThan(substeps, 1);
        ArgumentOutOfRangeException.ThrowIfNegativeOrZero(unit);
        var g = gravity.GetValueOrDefault();
        float* p = stackalloc float[] { g.X, g.Y };
        SetHandle(Native.Physics2DWorldCreate(gravity is null ? null : p));
        App.Check(Native.Physics2DWorldSetSubsteps(handle, substeps));
        App.Check(Native.Physics2DWorldSetUnit(handle, unit));
    }
    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.Physics2DWorldDestroy(handle);
        return true;
    }

    /// <summary>Bodies sleep after delay seconds without going anywhere faster than velocity (units/s). velocity 0 =
    /// never.</summary>
    public void SetSleep(float velocity = 0.05f, float delay = 0.5f) => App.Check(Native.Physics2DWorldSetSleep(handle, velocity, delay));
    /// <summary>How many sleep, after the last step.</summary>
    public int SleepingCount => Native.Physics2DWorldSleepingCount(handle);

    /// <summary>Ground, as rows [y, x] from the top. The first tile covers from the origin to tileSize; there is nothing
    /// around them. Null removes them.</summary>
    public void SetTiles(Tile2D[,]? tiles, (float X, float Y)? tileSize = null)
    {
        var (x, y) = tileSize ?? (1, 1);
        float* size = stackalloc float[] { x, y };
        if (tiles is null || tiles.Length == 0)
        {
            App.Check(Native.Physics2DWorldSetTiles(handle, null, 0, 0, null));
            return;
        }
        fixed (Tile2D* p = tiles)
            App.Check(Native.Physics2DWorldSetTiles(handle, (byte*)p, tiles.GetLength(1), tiles.GetLength(0), size));
    }

    /// <summary>Call it from FixedUpdate.</summary>
    public void Step(App app, float dt) => App.Check(Native.Physics2DWorldStep(handle, app.Raw, dt));

    /// <summary>The nearest solid shape or tile, where they were after the last step. mask: layers of bodies to look
    /// for.</summary>
    public RaycastHit2D? Raycast((float X, float Y) origin, (float X, float Y) direction, float maxDistance, uint mask = ~0u)
    {
        float* o = stackalloc float[] { origin.X, origin.Y };
        float* d = stackalloc float[] { direction.X, direction.Y };
        NativeRaycast2DHit hit;
        if (!Native.Physics2DWorldRaycast(handle, o, d, maxDistance, mask, &hit)) return null;
        var entity = new Entity(hit.Entity);
        return new RaycastHit2D(entity == Entity.Null ? null : entity, (hit.Point[0], hit.Point[1]), (hit.Normal[0], hit.Normal[1]), hit.Distance);
    }

    /// <summary>What entered or left a trigger in the last step.</summary>
    public TriggerEvent2D[] TriggerEvents
    {
        get
        {
            var events = new NativeTrigger2DEvent[Native.Physics2DWorldTriggerEvents(handle, null, 0)];
            fixed (NativeTrigger2DEvent* p = events) Native.Physics2DWorldTriggerEvents(handle, p, events.Length);
            return Array.ConvertAll(events, e => new TriggerEvent2D(new Entity(e.Trigger), new Entity(e.Other), e.Entered != 0));
        }
    }

    /// <summary>Holds a and b together where they are now, or a to the world if b is null. Null if one of them isn't a
    /// solid 2D body or has no Transform.</summary>
    public Joint? AddJoint(App app, Entity a, Entity? b, Joint2DDesc desc)
    {
        var d = desc.ToNative();
        uint id = Native.Joint2DAdd(handle, app.Raw, a.Value, (b ?? Entity.Null).Value, &d);
        return id == Native.JointInvalid ? null : new Joint(id);
    }
    public void RemoveJoint(Joint joint) => Native.Joint2DRemove(handle, joint.Value);
    /// <summary>False once it was removed, broke or lost one of its bodies.</summary>
    public bool JointExists(Joint joint) => Native.Joint2DExists(handle, joint.Value);
    /// <summary>speed in rad/s.</summary>
    public void SetMotor(Joint joint, bool enabled, float speed = 0) => App.Check(Native.Joint2DSetMotor(handle, joint.Value, enabled, speed));
    /// <summary>Radians that a revolute joint has turned since creation; 0 for the others.</summary>
    public float JointAngle(Joint joint) => Native.Joint2DAngle(handle, joint.Value);
    /// <summary>Those that broke in the last step.</summary>
    public Joint[] BrokenJoints
    {
        get
        {
            var ids = new uint[Native.Physics2DWorldBrokenJoints(handle, null, 0)];
            fixed (uint* p = ids) Native.Physics2DWorldBrokenJoints(handle, p, ids.Length);
            return Array.ConvertAll(ids, id => new Joint(id));
        }
    }

    /// <summary>Adds or replaces the entity's 2D collider and body.</summary>
    public static void SetBody(App app, Entity e, Body2DDesc body)
    {
        var r = body.ToNative();
        App.Check(Native.Body2DSetDesc(app.Raw, e.Value, &r));
    }
    /// <summary>The entity's body as the last step left it.</summary>
    public static Body2DDesc? GetBody(App app, Entity e)
    {
        var r = new NativeBody2DDesc { StructSize = (nuint)sizeof(NativeBody2DDesc) };
        return Native.Body2DGetDesc(app.Raw, e.Value, &r) == 0 ? Body2DDesc.FromNative(r) : null;
    }
    public static void RemoveBody(App app, Entity e) => Native.Body2DRemove(app.Raw, e.Value);
    /// <summary>Null keeps the current one.</summary>
    public static void SetVelocity(App app, Entity e, (float X, float Y)? linear, float? angular = null)
    {
        var l = linear.GetValueOrDefault();
        float* pl = stackalloc float[] { l.X, l.Y };
        float a = angular.GetValueOrDefault();
        App.Check(Native.Body2DSetVelocity(app.Raw, e.Value, linear is null ? null : pl, angular is null ? null : &a));
    }
    /// <summary>A hit, in mass × speed, at a point of the world (null: at the center of mass, without spin).</summary>
    public static void ApplyImpulse(App app, Entity e, (float X, float Y) impulse, (float X, float Y)? point = null)
    {
        var at = point.GetValueOrDefault();
        float* pi = stackalloc float[] { impulse.X, impulse.Y };
        float* pp = stackalloc float[] { at.X, at.Y };
        App.Check(Native.Body2DApplyImpulse(app.Raw, e.Value, pi, point is null ? null : pp));
    }
    /// <summary>Hits, velocities, contacts and new positions wake a body by themselves: this is for anything else.</summary>
    public static void Wake(App app, Entity e) => App.Check(Native.Body2DWake(app.Raw, e.Value));
}

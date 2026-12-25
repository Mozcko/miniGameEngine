// Jolt physics (#383): optional, present when the engine was built with -DMGE_WITH_JOLT=ON (JoltWorld.Available).
// Worlds are independent of apps, single-threaded and deterministic.
using System.Runtime.InteropServices;
using Mge.Interop;

namespace Mge;

public enum JoltShape { Box = 0, Sphere = 1, Capsule = 2, Cylinder = 3 }
public enum JoltMotion { Static = 0, Kinematic = 1, Dynamic = 2 }
/// <summary>Hinge: around Axis through Anchor (limits in radians); Slider: along Axis (metres); Distance: between
/// Anchor (on a) and AnchorB (on b).</summary>
public enum JoltJointType { Fixed = 0, Hinge = 1, Slider = 2, Ball = 3, Distance = 4 }

public readonly record struct JoltBody(uint Value);
public readonly record struct JoltJoint(uint Value);
public readonly record struct JoltRayHit(JoltBody Body, float Distance, (float X, float Y, float Z) Point, (float X, float Y, float Z) Normal);

/// <summary>How a body is built; Default is a dynamic 1 m box. Mass 0 = from the volume at 1000 kg/m³.</summary>
public record struct JoltBodyDesc
{
    public JoltShape Shape;
    public JoltMotion Motion;
    public (float X, float Y, float Z) HalfExtents;
    public float Radius, HalfHeight, Mass, Friction, Restitution, LinearDamping, AngularDamping, GravityFactor;
    /// <summary>Reports contacts but doesn't collide.</summary>
    public bool Sensor;
    /// <summary>Against tunnelling (fast projectiles).</summary>
    public bool Continuous;
    public uint UserData;
    /// <summary>Bodies sharing a non-zero group never collide.</summary>
    public uint CollisionGroup;

    public static unsafe JoltBodyDesc Default
    {
        get
        {
            var r = new NativeJoltBodyDesc { StructSize = (nuint)sizeof(NativeJoltBodyDesc) };
            Native.JoltBodyDescDefault(&r);
            return new JoltBodyDesc
            {
                Shape = (JoltShape)r.Shape, Motion = (JoltMotion)r.Motion,
                HalfExtents = (r.HalfExtents[0], r.HalfExtents[1], r.HalfExtents[2]), Radius = r.Radius,
                HalfHeight = r.HalfHeight, Mass = r.Mass, Friction = r.Friction, Restitution = r.Restitution,
                LinearDamping = r.LinearDamping, AngularDamping = r.AngularDamping, GravityFactor = r.GravityFactor,
                Sensor = r.Sensor != 0, Continuous = r.Continuous != 0, UserData = r.UserData,
                CollisionGroup = r.CollisionGroup,
            };
        }
    }

    internal readonly unsafe NativeJoltBodyDesc ToNative()
    {
        var r = new NativeJoltBodyDesc
        {
            StructSize = (nuint)sizeof(NativeJoltBodyDesc), Shape = (int)Shape, Motion = (int)Motion, Radius = Radius,
            HalfHeight = HalfHeight, Mass = Mass, Friction = Friction, Restitution = Restitution,
            LinearDamping = LinearDamping, AngularDamping = AngularDamping, GravityFactor = GravityFactor,
            Sensor = (byte)(Sensor ? 1 : 0), Continuous = (byte)(Continuous ? 1 : 0), UserData = UserData,
            CollisionGroup = CollisionGroup,
        };
        r.HalfExtents[0] = HalfExtents.X;
        r.HalfExtents[1] = HalfExtents.Y;
        r.HalfExtents[2] = HalfExtents.Z;
        return r;
    }
}

/// <summary>How a joint is built (anchors in world space); start from JoltJointDesc.For(type). BreakForce 0 =
/// unbreakable.</summary>
public record struct JoltJointDesc
{
    public JoltJointType Type;
    public (float X, float Y, float Z) Anchor, Axis, AnchorB;
    public float MinLimit, MaxLimit;
    public bool Motor;
    public float MotorSpeed, MaxMotorForce, BreakForce;

    public static unsafe JoltJointDesc For(JoltJointType type)
    {
        var r = new NativeJoltJointDesc { StructSize = (nuint)sizeof(NativeJoltJointDesc) };
        Native.JoltJointDescDefault(&r, (int)type);
        return new JoltJointDesc
        {
            Type = type, Anchor = (r.Anchor[0], r.Anchor[1], r.Anchor[2]), Axis = (r.Axis[0], r.Axis[1], r.Axis[2]),
            AnchorB = (r.AnchorB[0], r.AnchorB[1], r.AnchorB[2]), MinLimit = r.MinLimit, MaxLimit = r.MaxLimit,
            Motor = r.Motor != 0, MotorSpeed = r.MotorSpeed, MaxMotorForce = r.MaxMotorForce, BreakForce = r.BreakForce,
        };
    }

    internal readonly unsafe NativeJoltJointDesc ToNative()
    {
        var r = new NativeJoltJointDesc { StructSize = (nuint)sizeof(NativeJoltJointDesc) };
        Native.JoltJointDescDefault(&r, (int)Type);
        r.Anchor[0] = Anchor.X; r.Anchor[1] = Anchor.Y; r.Anchor[2] = Anchor.Z;
        r.Axis[0] = Axis.X; r.Axis[1] = Axis.Y; r.Axis[2] = Axis.Z;
        r.AnchorB[0] = AnchorB.X; r.AnchorB[1] = AnchorB.Y; r.AnchorB[2] = AnchorB.Z;
        r.MinLimit = MinLimit;
        r.MaxLimit = MaxLimit;
        r.Motor = (byte)(Motor ? 1 : 0);
        r.MotorSpeed = MotorSpeed;
        r.MaxMotorForce = MaxMotorForce;
        r.BreakForce = BreakForce;
        return r;
    }
}

/// <summary>A Jolt physics world.</summary>
public sealed unsafe class JoltWorld : SafeHandle
{
    private JoltWorld(nint raw) : base(0, true) => SetHandle(raw);
    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.JoltWorldDestroy(handle);
        return true;
    }

    /// <summary>Whether the engine was built with Jolt; without it Create returns null.</summary>
    public static bool Available => Native.JoltAvailable();

    /// <summary>Null without Jolt. gravity null = (0, -9.81, 0).</summary>
    public static JoltWorld? Create((float X, float Y, float Z)? gravity = null)
    {
        nint raw;
        if (gravity is { } g)
        {
            float* p = stackalloc float[] { g.X, g.Y, g.Z };
            raw = Native.JoltWorldCreate(p);
        }
        else
        {
            raw = Native.JoltWorldCreate(null);
        }
        return raw == 0 ? null : new JoltWorld(raw);
    }

    public void Step(float dt) => Native.JoltWorldStep(handle, dt);
    /// <summary>Creates the bodies of entities given a component (SetComponent), steps, and writes dynamic bodies
    /// back to their Transforms (call it from FixedUpdate).</summary>
    public void StepApp(App app, float dt) => Native.JoltWorldStepApp(handle, app.Raw, dt);
    public uint BodyCount => Native.JoltWorldBodyCount(handle);

    /// <summary>rotation null = identity (quaternion x, y, z, w).</summary>
    public JoltBody? AddBody(JoltBodyDesc desc, (float X, float Y, float Z) position, (float X, float Y, float Z, float W)? rotation = null)
    {
        var d = desc.ToNative();
        float* p = stackalloc float[] { position.X, position.Y, position.Z };
        uint id;
        if (rotation is { } q)
        {
            float* r = stackalloc float[] { q.X, q.Y, q.Z, q.W };
            id = Native.JoltBodyAdd(handle, &d, p, r);
        }
        else
        {
            id = Native.JoltBodyAdd(handle, &d, p, null);
        }
        return id == Native.JoltInvalid ? null : new JoltBody(id);
    }
    public void RemoveBody(JoltBody body) => Native.JoltBodyRemove(handle, body.Value);

    public ((float X, float Y, float Z) Position, (float X, float Y, float Z, float W) Rotation) GetTransform(JoltBody body)
    {
        float* p = stackalloc float[3];
        float* q = stackalloc float[4];
        App.Check(Native.JoltBodyGetTransform(handle, body.Value, p, q));
        return ((p[0], p[1], p[2]), (q[0], q[1], q[2], q[3]));
    }
    public void SetTransform(JoltBody body, (float X, float Y, float Z) position, (float X, float Y, float Z, float W) rotation)
    {
        float* p = stackalloc float[] { position.X, position.Y, position.Z };
        float* q = stackalloc float[] { rotation.X, rotation.Y, rotation.Z, rotation.W };
        App.Check(Native.JoltBodySetTransform(handle, body.Value, p, q));
    }
    public (float X, float Y, float Z) GetVelocity(JoltBody body)
    {
        float* v = stackalloc float[3];
        App.Check(Native.JoltBodyGetVelocity(handle, body.Value, v));
        return (v[0], v[1], v[2]);
    }
    public void SetVelocity(JoltBody body, (float X, float Y, float Z) linear)
    {
        float* v = stackalloc float[] { linear.X, linear.Y, linear.Z };
        App.Check(Native.JoltBodySetVelocity(handle, body.Value, v));
    }
    public void AddImpulse(JoltBody body, (float X, float Y, float Z) impulse)
    {
        float* v = stackalloc float[] { impulse.X, impulse.Y, impulse.Z };
        App.Check(Native.JoltBodyAddImpulse(handle, body.Value, v));
    }
    public void AddForce(JoltBody body, (float X, float Y, float Z) force)
    {
        float* v = stackalloc float[] { force.X, force.Y, force.Z };
        App.Check(Native.JoltBodyAddForce(handle, body.Value, v));
    }

    /// <summary>b null attaches a to the world.</summary>
    public JoltJoint? AddJoint(JoltBody a, JoltBody? b, JoltJointDesc desc)
    {
        var d = desc.ToNative();
        uint id = Native.JoltJointAdd(handle, a.Value, b?.Value ?? Native.JoltInvalid, &d);
        return id == Native.JoltInvalid ? null : new JoltJoint(id);
    }
    public void RemoveJoint(JoltJoint joint) => Native.JoltJointRemove(handle, joint.Value);
    /// <summary>Hinge angle (radians) or slider position (metres) since creation; 0 for other joints.</summary>
    public float JointPosition(JoltJoint joint) => Native.JoltJointPosition(handle, joint.Value);
    public bool JointBroken(JoltJoint joint) => Native.JoltJointIsBroken(handle, joint.Value);

    public JoltRayHit? Raycast((float X, float Y, float Z) origin, (float X, float Y, float Z) direction, float maxDistance)
    {
        float* o = stackalloc float[] { origin.X, origin.Y, origin.Z };
        float* d = stackalloc float[] { direction.X, direction.Y, direction.Z };
        NativeJoltRayHit h;
        if (!Native.JoltRaycast(handle, o, d, maxDistance, &h)) return null;
        return new JoltRayHit(new JoltBody(h.Body), h.Distance, (h.Point[0], h.Point[1], h.Point[2]), (h.Normal[0], h.Normal[1], h.Normal[2]));
    }

    /// <summary>Gives an entity a body, created at its Transform by the next StepApp.</summary>
    public static void SetComponent(App app, Entity entity, JoltBodyDesc desc)
    {
        var d = desc.ToNative();
        App.Check(Native.JoltComponentSet(app.Raw, entity.Value, &d));
    }
    /// <summary>The body created for an entity's component, once stepped.</summary>
    public static JoltBody? ComponentBody(App app, Entity entity) =>
        Native.JoltComponentBody(app.Raw, entity.Value) is var id && id != Native.JoltInvalid ? new JoltBody(id) : null;
}

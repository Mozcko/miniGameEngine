// Raw P/Invoke declarations for 2D rigid bodies in mge_c.h (#510). Use the safe API in Physics2D.cs.
using System.Runtime.InteropServices;

namespace Mge.Interop;

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeBody2DDesc
{
    public const int MaxCorners = 8;
    public nuint StructSize;
    public int Shape;
    public fixed float HalfExtents[2];
    public float Radius, Height;
    public fixed float Corners[2 * MaxCorners];
    public int CornerCount;
    public fixed float Offset[2];
    public uint Layer, Mask;
    public byte IsTrigger, OneWay, Rotates; // C bool
    public float Mass, Friction, Restitution, GravityScale, LinearDamping, AngularDamping;
    public fixed float Velocity[2];
    public float AngularVelocity;
    public byte Grounded, CanSleep, Sleeping; // C bool
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeRaycast2DHit
{
    public ulong Entity;
    public fixed float Point[2];
    public fixed float Normal[2];
    public float Distance;
}

[StructLayout(LayoutKind.Sequential)]
public struct NativeTrigger2DEvent
{
    public ulong Trigger, Other;
    public byte Entered; // C bool
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeJoint2DDesc
{
    public nuint StructSize;
    public int Type;
    public fixed float Anchor[2];
    public fixed float AnchorB[2];
    public float MinLimit, MaxLimit;
    public byte Motor; // C bool
    public float MotorSpeed, MaxMotorTorque, BreakForce, Frequency, Damping;
    public byte CollideConnected; // C bool
}

public static unsafe partial class Native
{
    [LibraryImport(Library, EntryPoint = "mge_body2d_desc_default")] public static partial void Body2DDescDefault(NativeBody2DDesc* desc, int shape);
    [LibraryImport(Library, EntryPoint = "mge_body2d_set_desc")] public static partial int Body2DSetDesc(nint app, ulong entity, NativeBody2DDesc* desc);
    [LibraryImport(Library, EntryPoint = "mge_body2d_get_desc")] public static partial int Body2DGetDesc(nint app, ulong entity, NativeBody2DDesc* desc);
    [LibraryImport(Library, EntryPoint = "mge_body2d_remove")] public static partial void Body2DRemove(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_body2d_set_velocity")] public static partial int Body2DSetVelocity(nint app, ulong entity, float* linear, float* angular);
    [LibraryImport(Library, EntryPoint = "mge_body2d_apply_impulse")] public static partial int Body2DApplyImpulse(nint app, ulong entity, float* impulse, float* point);
    [LibraryImport(Library, EntryPoint = "mge_body2d_wake")] public static partial int Body2DWake(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_physics2d_world_create")] public static partial nint Physics2DWorldCreate(float* gravity);
    [LibraryImport(Library, EntryPoint = "mge_physics2d_world_destroy")] public static partial void Physics2DWorldDestroy(nint world);
    [LibraryImport(Library, EntryPoint = "mge_physics2d_world_set_substeps")] public static partial int Physics2DWorldSetSubsteps(nint world, int substeps);
    [LibraryImport(Library, EntryPoint = "mge_physics2d_world_set_unit")] public static partial int Physics2DWorldSetUnit(nint world, float unit);
    [LibraryImport(Library, EntryPoint = "mge_physics2d_world_set_sleep")] public static partial int Physics2DWorldSetSleep(nint world, float velocity, float delay);
    [LibraryImport(Library, EntryPoint = "mge_physics2d_world_sleeping_count")] public static partial int Physics2DWorldSleepingCount(nint world);
    [LibraryImport(Library, EntryPoint = "mge_physics2d_world_set_tiles")] public static partial int Physics2DWorldSetTiles(nint world, byte* tiles, int width, int height, float* tileSize);
    [LibraryImport(Library, EntryPoint = "mge_physics2d_world_step")] public static partial int Physics2DWorldStep(nint world, nint app, float dt);
    [LibraryImport(Library, EntryPoint = "mge_physics2d_world_raycast")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool Physics2DWorldRaycast(nint world, float* origin, float* direction, float maxDistance, uint mask, NativeRaycast2DHit* hit);
    [LibraryImport(Library, EntryPoint = "mge_physics2d_world_trigger_events")] public static partial int Physics2DWorldTriggerEvents(nint world, NativeTrigger2DEvent* events, int capacity);
    [LibraryImport(Library, EntryPoint = "mge_physics2d_world_broken_joints")] public static partial int Physics2DWorldBrokenJoints(nint world, uint* joints, int capacity);
    [LibraryImport(Library, EntryPoint = "mge_joint2d_desc_default")] public static partial void Joint2DDescDefault(NativeJoint2DDesc* desc, int type);
    [LibraryImport(Library, EntryPoint = "mge_joint2d_add")] public static partial uint Joint2DAdd(nint world, nint app, ulong a, ulong b, NativeJoint2DDesc* desc);
    [LibraryImport(Library, EntryPoint = "mge_joint2d_remove")] public static partial void Joint2DRemove(nint world, uint joint);
    [LibraryImport(Library, EntryPoint = "mge_joint2d_exists")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool Joint2DExists(nint world, uint joint);
    [LibraryImport(Library, EntryPoint = "mge_joint2d_set_motor")] public static partial int Joint2DSetMotor(nint world, uint joint, [MarshalAs(UnmanagedType.U1)] bool enabled, float speed);
    [LibraryImport(Library, EntryPoint = "mge_joint2d_angle")] public static partial float Joint2DAngle(nint world, uint joint);
}

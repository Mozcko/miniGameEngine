// Raw P/Invoke declarations for Jolt physics in mge_c.h (#383). Use the safe API in Jolt.cs.
using System.Runtime.InteropServices;

namespace Mge.Interop;

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeJoltBodyDesc
{
    public nuint StructSize;
    public int Shape, Motion;
    public fixed float HalfExtents[3];
    public float Radius, HalfHeight, Mass, Friction, Restitution, LinearDamping, AngularDamping, GravityFactor;
    public byte Sensor, Continuous; // C bool
    public uint UserData, CollisionGroup;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeJoltJointDesc
{
    public nuint StructSize;
    public int Type;
    public fixed float Anchor[3];
    public fixed float Axis[3];
    public fixed float AnchorB[3];
    public float MinLimit, MaxLimit;
    public byte Motor; // C bool
    public float MotorSpeed, MaxMotorForce, BreakForce;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeJoltRayHit
{
    public uint Body;
    public float Distance;
    public fixed float Point[3];
    public fixed float Normal[3];
}

public static unsafe partial class Native
{
    public const uint JoltInvalid = 0xFFFFFFFFu;

    [LibraryImport(Library, EntryPoint = "mge_jolt_available")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool JoltAvailable();
    [LibraryImport(Library, EntryPoint = "mge_jolt_body_desc_default")] public static partial void JoltBodyDescDefault(NativeJoltBodyDesc* desc);
    [LibraryImport(Library, EntryPoint = "mge_jolt_joint_desc_default")] public static partial void JoltJointDescDefault(NativeJoltJointDesc* desc, int type);
    [LibraryImport(Library, EntryPoint = "mge_jolt_world_create")] public static partial nint JoltWorldCreate(float* gravity);
    [LibraryImport(Library, EntryPoint = "mge_jolt_world_destroy")] public static partial void JoltWorldDestroy(nint world);
    [LibraryImport(Library, EntryPoint = "mge_jolt_world_step")] public static partial void JoltWorldStep(nint world, float dt);
    [LibraryImport(Library, EntryPoint = "mge_jolt_world_step_app")] public static partial void JoltWorldStepApp(nint world, nint app, float dt);
    [LibraryImport(Library, EntryPoint = "mge_jolt_world_body_count")] public static partial uint JoltWorldBodyCount(nint world);
    [LibraryImport(Library, EntryPoint = "mge_jolt_body_add")] public static partial uint JoltBodyAdd(nint world, NativeJoltBodyDesc* desc, float* position, float* rotation);
    [LibraryImport(Library, EntryPoint = "mge_jolt_body_remove")] public static partial void JoltBodyRemove(nint world, uint body);
    [LibraryImport(Library, EntryPoint = "mge_jolt_body_get_transform")] public static partial int JoltBodyGetTransform(nint world, uint body, float* position, float* rotation);
    [LibraryImport(Library, EntryPoint = "mge_jolt_body_set_transform")] public static partial int JoltBodySetTransform(nint world, uint body, float* position, float* rotation);
    [LibraryImport(Library, EntryPoint = "mge_jolt_body_get_velocity")] public static partial int JoltBodyGetVelocity(nint world, uint body, float* linear);
    [LibraryImport(Library, EntryPoint = "mge_jolt_body_set_velocity")] public static partial int JoltBodySetVelocity(nint world, uint body, float* linear);
    [LibraryImport(Library, EntryPoint = "mge_jolt_body_add_impulse")] public static partial int JoltBodyAddImpulse(nint world, uint body, float* impulse);
    [LibraryImport(Library, EntryPoint = "mge_jolt_body_add_force")] public static partial int JoltBodyAddForce(nint world, uint body, float* force);
    [LibraryImport(Library, EntryPoint = "mge_jolt_joint_add")] public static partial uint JoltJointAdd(nint world, uint a, uint b, NativeJoltJointDesc* desc);
    [LibraryImport(Library, EntryPoint = "mge_jolt_joint_remove")] public static partial void JoltJointRemove(nint world, uint joint);
    [LibraryImport(Library, EntryPoint = "mge_jolt_joint_position")] public static partial float JoltJointPosition(nint world, uint joint);
    [LibraryImport(Library, EntryPoint = "mge_jolt_joint_is_broken")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool JoltJointIsBroken(nint world, uint joint);
    [LibraryImport(Library, EntryPoint = "mge_jolt_raycast")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool JoltRaycast(nint world, float* origin, float* direction, float maxDistance, NativeJoltRayHit* hit);
    [LibraryImport(Library, EntryPoint = "mge_jolt_component_set")] public static partial int JoltComponentSet(nint app, ulong entity, NativeJoltBodyDesc* desc);
    [LibraryImport(Library, EntryPoint = "mge_jolt_component_body")] public static partial uint JoltComponentBody(nint app, ulong entity);
}

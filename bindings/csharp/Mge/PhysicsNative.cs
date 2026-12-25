// Raw P/Invoke declarations for rigid bodies in mge_c.h (#507, #509). Use the safe API in Physics.cs.
using System.Runtime.InteropServices;

namespace Mge.Interop;

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeRigidBodyDesc
{
    public nuint StructSize;
    public int Shape;
    public fixed float HalfExtents[3];
    public float Radius, Height;
    public nint Mesh;
    public float Mass, Friction, Restitution, GravityScale, LinearDamping, AngularDamping;
    public byte Rotates; // C bool
    public fixed float Velocity[3];
    public fixed float AngularVelocity[3];
    public byte Grounded, CanSleep, Sleeping; // C bool
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeJointDesc
{
    public nuint StructSize;
    public int Type;
    public fixed float Anchor[3];
    public fixed float Axis[3];
    public fixed float AnchorB[3];
    public float MinLimit, MaxLimit;
    public byte Motor; // C bool
    public float MotorSpeed, MaxMotorForce, BreakForce, ConeAngle, Frequency, Damping;
    public byte CollideConnected; // C bool
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeBodyRaycastHit
{
    public ulong Entity;
    public float Distance;
    public fixed float Point[3];
    public fixed float Normal[3];
}

public static unsafe partial class Native
{
    public const uint JointInvalid = 0xFFFFFFFF;
    [LibraryImport(Library, EntryPoint = "mge_joint_desc_default")] public static partial void JointDescDefault(NativeJointDesc* desc, int type);
    [LibraryImport(Library, EntryPoint = "mge_joint_add")] public static partial uint JointAdd(nint world, nint app, ulong a, ulong b, NativeJointDesc* desc);
    [LibraryImport(Library, EntryPoint = "mge_joint_remove")] public static partial void JointRemove(nint world, uint joint);
    [LibraryImport(Library, EntryPoint = "mge_joint_exists")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool JointExists(nint world, uint joint);
    [LibraryImport(Library, EntryPoint = "mge_joint_set_motor")] public static partial int JointSetMotor(nint world, uint joint, [MarshalAs(UnmanagedType.U1)] bool enabled, float speed);
    [LibraryImport(Library, EntryPoint = "mge_joint_position")] public static partial float JointPosition(nint world, uint joint);
    [LibraryImport(Library, EntryPoint = "mge_physics_world_broken_joints")] public static partial int PhysicsWorldBrokenJoints(nint world, uint* joints, int capacity);
    [LibraryImport(Library, EntryPoint = "mge_physics_world_shift_origin")] public static partial void PhysicsWorldShiftOrigin(nint world, float* shift);
    [LibraryImport(Library, EntryPoint = "mge_rigid_body_desc_default")] public static partial void RigidBodyDescDefault(NativeRigidBodyDesc* desc, int shape);
    [LibraryImport(Library, EntryPoint = "mge_rigid_body_set_desc")] public static partial int RigidBodySetDesc(nint app, ulong entity, NativeRigidBodyDesc* desc);
    [LibraryImport(Library, EntryPoint = "mge_rigid_body_get_desc")] public static partial int RigidBodyGetDesc(nint app, ulong entity, NativeRigidBodyDesc* desc);
    [LibraryImport(Library, EntryPoint = "mge_rigid_body_set_velocity")] public static partial int RigidBodySetVelocity(nint app, ulong entity, float* linear, float* angular);
    [LibraryImport(Library, EntryPoint = "mge_rigid_body_apply_impulse")] public static partial int RigidBodyApplyImpulse(nint app, ulong entity, float* impulse, float* point);
    [LibraryImport(Library, EntryPoint = "mge_rigid_body_add_force")] public static partial int RigidBodyAddForce(nint app, ulong entity, float* force, float* point);
    [LibraryImport(Library, EntryPoint = "mge_rigid_body_wake")] public static partial int RigidBodyWake(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_collision_mesh_create")] public static partial nint CollisionMeshCreate(float* positions, nuint vertexCount, uint* indices, nuint indexCount);
    [LibraryImport(Library, EntryPoint = "mge_collision_mesh_destroy")] public static partial void CollisionMeshDestroy(nint mesh);
    [LibraryImport(Library, EntryPoint = "mge_physics_world_create")] public static partial nint PhysicsWorldCreate(float* gravity);
    [LibraryImport(Library, EntryPoint = "mge_physics_world_destroy")] public static partial void PhysicsWorldDestroy(nint world);
    [LibraryImport(Library, EntryPoint = "mge_physics_world_set_substeps")] public static partial int PhysicsWorldSetSubsteps(nint world, int substeps);
    [LibraryImport(Library, EntryPoint = "mge_physics_world_set_sleep")] public static partial int PhysicsWorldSetSleep(nint world, float velocity, float delay);
    [LibraryImport(Library, EntryPoint = "mge_physics_world_sleeping_count")] public static partial int PhysicsWorldSleepingCount(nint world);
    [LibraryImport(Library, EntryPoint = "mge_physics_world_step")] public static partial int PhysicsWorldStep(nint world, nint app, nint voxels, float dt);
    [LibraryImport(Library, EntryPoint = "mge_physics_world_raycast")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool PhysicsWorldRaycast(nint world, nint app, nint voxels, float* origin, float* direction, float maxDistance, ulong ignore, NativeBodyRaycastHit* hit);
}

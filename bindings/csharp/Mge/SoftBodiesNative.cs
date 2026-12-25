// Raw P/Invoke declarations for ropes and cloths in mge_c.h (#512). Use the safe API in SoftBodies.cs.
using System.Runtime.InteropServices;

namespace Mge.Interop;

[StructLayout(LayoutKind.Sequential)]
public struct NativeSoftBodyDesc
{
    public nuint StructSize;
    public float Radius, Mass, Friction, GravityScale, Damping, Drag, Stretch, Shear, Stiffness;
    public byte CanSleep; // C bool
}

[StructLayout(LayoutKind.Sequential)]
public struct NativeSoftBodyState
{
    public nuint StructSize;
    public int Columns, Rows, Pins;
    public byte Sleeping; // C bool
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeSoftMeshOptions
{
    public nuint StructSize;
    public int Sides, Smoothing;
    public fixed float Color[4];
    public fixed float UvScale[2];
}

public static unsafe partial class Native
{
    [LibraryImport(Library, EntryPoint = "mge_physics_world_set_wind")] public static partial int PhysicsWorldSetWind(nint world, float* wind);
    [LibraryImport(Library, EntryPoint = "mge_physics_world_set_soft_substeps")] public static partial int PhysicsWorldSetSoftSubsteps(nint world, int substeps);
    [LibraryImport(Library, EntryPoint = "mge_soft_body_desc_default")] public static partial void SoftBodyDescDefault(NativeSoftBodyDesc* desc);
    [LibraryImport(Library, EntryPoint = "mge_soft_body_set_rope")] public static partial int SoftBodySetRope(nint app, ulong entity, float* from, float* to, int particles, float length, NativeSoftBodyDesc* desc);
    [LibraryImport(Library, EntryPoint = "mge_soft_body_set_cloth")] public static partial int SoftBodySetCloth(nint app, ulong entity, float* corner, float* right, float* down, int columns, int rows, NativeSoftBodyDesc* desc);
    [LibraryImport(Library, EntryPoint = "mge_soft_body_set_desc")] public static partial int SoftBodySetDesc(nint app, ulong entity, NativeSoftBodyDesc* desc);
    [LibraryImport(Library, EntryPoint = "mge_soft_body_has")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool SoftBodyHas(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_soft_body_remove")] public static partial void SoftBodyRemove(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_soft_body_pin")] public static partial int SoftBodyPin(nint app, ulong entity, uint particle, ulong to);
    [LibraryImport(Library, EntryPoint = "mge_soft_body_unpin")] public static partial int SoftBodyUnpin(nint app, ulong entity, uint particle);
    [LibraryImport(Library, EntryPoint = "mge_soft_body_wake")] public static partial int SoftBodyWake(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_soft_body_shift")] public static partial int SoftBodyShift(nint app, ulong entity, float* offset);
    [LibraryImport(Library, EntryPoint = "mge_soft_body_get_state")] public static partial int SoftBodyGetState(nint app, ulong entity, NativeSoftBodyState* state);
    [LibraryImport(Library, EntryPoint = "mge_soft_body_positions")] public static partial int SoftBodyPositions(nint app, ulong entity, float* positions, int maxParticles);
    [LibraryImport(Library, EntryPoint = "mge_soft_mesh_options_default")] public static partial void SoftMeshOptionsDefault(NativeSoftMeshOptions* options);
    [LibraryImport(Library, EntryPoint = "mge_soft_body_update_mesh")] public static partial int SoftBodyUpdateMesh(nint app, ulong entity, nint mesh, float alpha, NativeSoftMeshOptions* options);
    [LibraryImport(Library, EntryPoint = "mge_mesh_create_dynamic")] public static partial nint MeshCreateDynamic(nint app);
}

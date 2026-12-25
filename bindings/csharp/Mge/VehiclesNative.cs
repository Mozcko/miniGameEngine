// Raw P/Invoke declarations for vehicles and the chase camera in mge_c.h (#511). Use the safe API in Vehicles.cs.
using System.Runtime.InteropServices;

namespace Mge.Interop;

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeVehicleWheel
{
    public nuint StructSize;
    public fixed float Attach[3];
    public float Radius;
    public float SuspensionLength;
    public float Steering;
    public byte Driven; // C bool
    public byte Handbrake; // C bool
    public float Grip;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeVehicleDesc
{
    public nuint StructSize;
    public float Acceleration;
    public float TopSpeed;
    public float ReverseSpeed;
    public float Braking;
    public float Coasting;
    public byte TractionControl; // C bool
    public byte AntiLock; // C bool
    public byte AutoHold; // C bool
    public float MaxSteer;
    public float SteerSpeed;
    public byte SteerAssist; // C bool
    public float SuspensionFrequency;
    public float SuspensionDamping;
    public float PeakSlip;
    public float SlideGrip;
    public float Stability;
    public float Downforce;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeChaseConfig
{
    public nuint StructSize;
    public float Distance;
    public float Height;
    public float LookHeight;
    public float LookAhead;
    public float TurnSmoothing;
    public float HeightSmoothing;
    public float FollowVelocity;
    public float Slope;
    public float Fov;
    public float FastFov;
    public float FastDistance;
    public float FastSpeed;
    public float SpeedSmoothing;
}

[StructLayout(LayoutKind.Sequential)]
public struct NativeVehicleState
{
    public nuint StructSize;
    public float Speed;
    public int WheelCount, GroundedWheels;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeVehicleWheelState
{
    public nuint StructSize;
    public fixed float Position[3];
    public fixed float Rotation[4];
    public byte Grounded; // C bool
    public ulong Ground;
    public fixed float ContactPoint[3];
    public fixed float ContactNormal[3];
    public float Length, SteerAngle, Spin, Load, Skid;
}

public static unsafe partial class Native
{
    [LibraryImport(Library, EntryPoint = "mge_vehicle_desc_default")] public static partial void VehicleDescDefault(NativeVehicleDesc* desc);
    [LibraryImport(Library, EntryPoint = "mge_vehicle_wheel_default")] public static partial void VehicleWheelDefault(NativeVehicleWheel* wheel);
    [LibraryImport(Library, EntryPoint = "mge_vehicle_car_wheels")] public static partial void VehicleCarWheels(float track, float wheelbase, float height, float wheelRadius, int drive, NativeVehicleWheel* wheels);
    [LibraryImport(Library, EntryPoint = "mge_vehicle_set")] public static partial int VehicleSet(nint app, ulong entity, NativeVehicleDesc* desc, NativeVehicleWheel* wheels, nuint wheelCount);
    [LibraryImport(Library, EntryPoint = "mge_vehicle_has")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool VehicleHas(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_vehicle_remove")] public static partial void VehicleRemove(nint app, ulong entity);
    [LibraryImport(Library, EntryPoint = "mge_vehicle_set_input")] public static partial int VehicleSetInput(nint app, ulong entity, float throttle, float brake, float steer, float handbrake);
    [LibraryImport(Library, EntryPoint = "mge_vehicle_set_grip")] public static partial int VehicleSetGrip(nint app, ulong entity, int wheel, float grip);
    [LibraryImport(Library, EntryPoint = "mge_vehicle_get_state")] public static partial int VehicleGetState(nint app, ulong entity, NativeVehicleState* state);
    [LibraryImport(Library, EntryPoint = "mge_vehicle_get_wheel")] public static partial int VehicleGetWheel(nint app, ulong entity, int wheel, NativeVehicleWheelState* state);
    [LibraryImport(Library, EntryPoint = "mge_chase_config_default")] public static partial void ChaseConfigDefault(NativeChaseConfig* config);
    [LibraryImport(Library, EntryPoint = "mge_chase_camera_create")] public static partial nint ChaseCameraCreate(NativeChaseConfig* config);
    [LibraryImport(Library, EntryPoint = "mge_chase_camera_destroy")] public static partial void ChaseCameraDestroy(nint camera);
    [LibraryImport(Library, EntryPoint = "mge_chase_camera_update")] public static partial void ChaseCameraUpdate(nint camera, float dt, float* position, float* rotation, float* velocity);
    [LibraryImport(Library, EntryPoint = "mge_chase_camera_snap")] public static partial void ChaseCameraSnap(nint camera, float* position, float* rotation);
    [LibraryImport(Library, EntryPoint = "mge_chase_camera_set_look_back")] public static partial void ChaseCameraSetLookBack(nint camera, [MarshalAs(UnmanagedType.U1)] bool lookBack);
    [LibraryImport(Library, EntryPoint = "mge_chase_camera_position")] public static partial void ChaseCameraPosition(nint camera, float* position);
    [LibraryImport(Library, EntryPoint = "mge_chase_camera_view")] public static partial void ChaseCameraView(nint camera, float* view);
    [LibraryImport(Library, EntryPoint = "mge_chase_camera_fov")] public static partial float ChaseCameraFov(nint camera);
    [LibraryImport(Library, EntryPoint = "mge_chase_camera_apply")] public static partial void ChaseCameraApply(nint camera, nint app, ulong entity);
}

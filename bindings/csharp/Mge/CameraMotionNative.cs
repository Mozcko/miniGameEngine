// C declarations of the ways through points and the cameras in the hand (#547); see CameraMotion.cs
using System.Runtime.InteropServices;

namespace Mge.Interop;

public static unsafe partial class Native
{
    [LibraryImport(Library, EntryPoint = "mge_spline_create")] public static partial nint SplineCreate(float* points, int count, [MarshalAs(UnmanagedType.U1)] bool closed);
    [LibraryImport(Library, EntryPoint = "mge_spline_destroy")] public static partial void SplineDestroy(nint spline);
    [LibraryImport(Library, EntryPoint = "mge_spline_length")] public static partial float SplineLength(nint spline);
    [LibraryImport(Library, EntryPoint = "mge_spline_at")] public static partial void SplineAt(nint spline, float distance, float* outPosition);
    [LibraryImport(Library, EntryPoint = "mge_spline_direction")] public static partial void SplineDirection(nint spline, float distance, float* outDirection);
    [LibraryImport(Library, EntryPoint = "mge_spline_nearest")] public static partial float SplineNearest(nint spline, float* point);
    [LibraryImport(Library, EntryPoint = "mge_camera_noise_handheld")] public static partial void CameraNoiseHandheld(float strength, uint seed, CameraNoise* outNoise);
    [LibraryImport(Library, EntryPoint = "mge_camera_noise_apply")] public static partial int CameraNoiseApply(CameraNoise* noise, float seconds, float* position, float* rotation);
    [LibraryImport(Library, EntryPoint = "mge_camera_shake_apply")] public static partial int CameraShakeApply(float strength, float seconds, float duration, uint seed, float* position, float* rotation);
}

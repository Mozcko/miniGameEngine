// C declarations of fingers, gestures and controls on the screen (#536); see Touch.cs
using System.Runtime.InteropServices;

namespace Mge.Interop;

public static unsafe partial class Native
{
    [StructLayout(LayoutKind.Sequential)]
    public struct TouchData
    {
        public ulong Id;
        public float X, Y, StartX, StartY, DeltaX, DeltaY, Pressure;
        public byte Began, Ended, Cancelled;
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct GestureData
    {
        public int Type, Taps;
        public ulong Touch;
        public float X, Y, StartX, StartY, Seconds, DirectionX, DirectionY, VelocityX, VelocityY;
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct TouchTransformData
    {
        public int Fingers;
        public float CenterX, CenterY, PanX, PanY, Scale, Rotation;
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct TouchButtonData
    {
        public byte Down, Pressed, Released;
    }

    [LibraryImport(Library, EntryPoint = "mge_test_inject_touch")] public static partial void InjectTouch(nint app, ulong id, float x, float y, [MarshalAs(UnmanagedType.U1)] bool down);
    [LibraryImport(Library, EntryPoint = "mge_input_touch_count")] public static partial int TouchCount(nint app);
    [LibraryImport(Library, EntryPoint = "mge_input_touch_get")] [return: MarshalAs(UnmanagedType.U1)] public static partial bool TouchGet(nint app, int index, out TouchData touch);
    [LibraryImport(Library, EntryPoint = "mge_input_set_mouse_touch")] public static partial void SetMouseTouch(nint app, [MarshalAs(UnmanagedType.U1)] bool on);
    [LibraryImport(Library, EntryPoint = "mge_gesture_count")] public static partial int GestureCount(nint app);
    [LibraryImport(Library, EntryPoint = "mge_gesture_get")] [return: MarshalAs(UnmanagedType.U1)] public static partial bool GestureGet(nint app, int index, out GestureData gesture);
    [LibraryImport(Library, EntryPoint = "mge_gesture_get_transform")] public static partial void GestureGetTransform(nint app, out TouchTransformData transform);
    [LibraryImport(Library, EntryPoint = "mge_gesture_get_settings")] public static partial void GestureGetSettings(nint app, out GestureSettings settings);
    [LibraryImport(Library, EntryPoint = "mge_gesture_set_settings")] public static partial void GestureSetSettings(nint app, in GestureSettings settings);
    [LibraryImport(Library, EntryPoint = "mge_ui_touch_stick", StringMarshalling = StringMarshalling.Utf8)] public static partial void UiTouchStick(nint app, string id, float x, float y, float width, float height, float radius, out float outX, out float outY);
    [LibraryImport(Library, EntryPoint = "mge_ui_touch_button", StringMarshalling = StringMarshalling.Utf8)] public static partial TouchButtonData UiTouchButton(nint app, string label, float x, float y, float width, float height);
    [LibraryImport(Library, EntryPoint = "mge_ui_wants_touch")] [return: MarshalAs(UnmanagedType.U1)] public static partial bool UiWantsTouch(nint app, in TouchData touch);
}

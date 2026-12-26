// Fingers on the screen, gestures and controls for the thumbs (#536). Pixels of the window, y pointing down, like the
// mouse. The first finger moves the mouse, too, so a UI made for the mouse works.
using System.Runtime.InteropServices;
using Mge.Interop;

namespace Mge;

/// <summary>A finger on the screen. Id: the same until it is lifted. Delta, Began and Ended: this frame; a quick tap
/// begins and ends in the same one. Cancelled: ended because the system took it, not a tap.</summary>
public readonly record struct Touch(ulong Id, (float X, float Y) Position, (float X, float Y) Start,
    (float X, float Y) Delta, float Pressure, bool Began, bool Ended, bool Cancelled);

/// <summary>LongPress is told once, while the finger is down; Swipe, a quick movement, when it is lifted.</summary>
public enum GestureType { Tap = 0, LongPress = 1, Swipe = 2 }

/// <summary>Taps: 1, 2 for a double tap (the first one was told as a tap, too). Touch: the id of the finger. Position:
/// where it ended. Direction of a swipe: (1, 0) right, (-1, 0) left, (0, 1) down, (0, -1) up. Velocity: pixels per
/// second.</summary>
public readonly record struct Gesture(GestureType Type, int Taps, ulong Touch, (float X, float Y) Position,
    (float X, float Y) Start, float Seconds, (float X, float Y) Direction, (float X, float Y) Velocity);

/// <summary>What the fingers did this frame, to move, zoom and turn something with them. Scale: multiply the zoom by it.
/// Rotation: radians, clockwise.</summary>
public readonly record struct TouchTransform(int Fingers, (float X, float Y) Center, (float X, float Y) Pan,
    float Scale, float Rotation);

/// <summary>Pixels: on a phone, a finger covers about 40.</summary>
[StructLayout(LayoutKind.Sequential)]
public struct GestureSettings
{
    /// <summary>A finger that moved less than this is still.</summary>
    public float Slop;
    /// <summary>Radians, before two fingers turn.</summary>
    public float RotationSlop;
    public float TapSeconds, DoubleTapSeconds, DoubleTapDistance, LongPressSeconds, SwipeDistance, SwipeSeconds;
}

/// <summary>Pressed and Released: this frame.</summary>
public readonly record struct TouchButton(bool Down, bool Pressed, bool Released);

public static class TouchInput
{
    /// <summary>In the order in which they began.</summary>
    public static Touch[] Touches(App app)
    {
        var touches = new Touch[Native.TouchCount(app.Raw)];
        for (int i = 0; i < touches.Length; i++)
        {
            Native.TouchGet(app.Raw, i, out var t);
            touches[i] = new Touch(t.Id, (t.X, t.Y), (t.StartX, t.StartY), (t.DeltaX, t.DeltaY), t.Pressure,
                t.Began != 0, t.Ended != 0, t.Cancelled != 0);
        }
        return touches;
    }
    /// <summary>To try a game for phones with the mouse: the left button is a finger and, with Ctrl held, there is a second
    /// one on the other side of the middle of the window. MGE_MOUSE_TOUCH=1 does the same.</summary>
    public static void SetMouseTouch(App app, bool on) => Native.SetMouseTouch(app.Raw, on);
    /// <summary>Test helper: a finger that is there from now on or that moved, or (down: false) that is lifted.</summary>
    public static void Inject(App app, ulong id, float x, float y, bool down = true) => Native.InjectTouch(app.Raw, id, x, y, down);

    /// <summary>Of this frame. Fingers on the controls and panels of the UI don't count.</summary>
    public static Gesture[] Gestures(App app)
    {
        var gestures = new Gesture[Native.GestureCount(app.Raw)];
        for (int i = 0; i < gestures.Length; i++)
        {
            Native.GestureGet(app.Raw, i, out var g);
            gestures[i] = new Gesture((GestureType)g.Type, g.Taps, g.Touch, (g.X, g.Y), (g.StartX, g.StartY), g.Seconds,
                (g.DirectionX, g.DirectionY), (g.VelocityX, g.VelocityY));
        }
        return gestures;
    }
    /// <summary>Of this frame, like Gestures.</summary>
    public static TouchTransform Transform(App app)
    {
        Native.GestureGetTransform(app.Raw, out var t);
        return new TouchTransform(t.Fingers, (t.CenterX, t.CenterY), (t.PanX, t.PanY), t.Scale, t.Rotation);
    }
    public static GestureSettings Settings(App app)
    {
        Native.GestureGetSettings(app.Raw, out var settings);
        return settings;
    }
    public static void SetSettings(App app, GestureSettings settings) => Native.GestureSetSettings(app.Raw, settings);

    /// <summary>Between UiBegin and UiEnd: a stick for the thumb that lands in this area, without layout. -1 to 1 like that
    /// of a gamepad, y pointing down. radius: in pixels x the scale of the UI, 0 = 60.</summary>
    public static (float X, float Y) Stick(App app, string id, float x, float y, float width, float height, float radius = 0)
    {
        Native.UiTouchStick(app.Raw, id, x, y, width, height, radius, out float stickX, out float stickY);
        return (stickX, stickY);
    }
    /// <summary>Between UiBegin and UiEnd: a round button, without layout. Several can be held at once, with a
    /// stick.</summary>
    public static TouchButton Button(App app, string label, float x, float y, float width, float height)
    {
        var b = Native.UiTouchButton(app.Raw, label, x, y, width, height);
        return new TouchButton(b.Down != 0, b.Pressed != 0, b.Released != 0);
    }
    /// <summary>This finger landed on a control or a panel: the game should ignore it.</summary>
    public static bool WantedByUi(App app, Touch touch) => Native.UiWantsTouch(app.Raw,
        new Native.TouchData { Id = touch.Id, X = touch.Position.X, Y = touch.Position.Y, StartX = touch.Start.X, StartY = touch.Start.Y });
}

// Views (#528): split screen, minimaps and mirrors.
using Mge.Interop;

namespace Mge;

/// <summary>A camera of the frame, for App.AddView. What Game.Render draws is drawn once for every view added in it.
/// Without any for the window, the camera of App.SetCamera fills the window as always, so a minimap only needs the view
/// of its texture.</summary>
public sealed unsafe class View
{
    internal NativeView Raw;
    private Texture? target;

    /// <summary>Of the window (null) or of a texture from Texture.Render.</summary>
    public View(Texture? target = null)
    {
        fixed (NativeView* r = &Raw) Native.ViewDefault(r);
        Target = target;
    }

    public Texture? Target
    {
        get => target;
        set => (target, Raw.Target) = (value, value?.Handle ?? 0);
    }
    /// <summary>Its part of the target, as fractions from the top left.</summary>
    public (float X, float Y, float Width, float Height) Rect
    {
        get => (Raw.Rect[0], Raw.Rect[1], Raw.Rect[2], Raw.Rect[3]);
        set => (Raw.Rect[0], Raw.Rect[1], Raw.Rect[2], Raw.Rect[3]) = value;
    }
    /// <summary>Shows the draws that have one of these bits (App.SetDrawLayers). Default: all.</summary>
    public uint Layers { get => Raw.Layers; set => Raw.Layers = value; }
    /// <summary>The image with left and right swapped: SetMirror sets it.</summary>
    public bool Mirrored { get => Raw.Mirrored != 0; set => Raw.Mirrored = (byte)(value ? 1 : 0); }
    public bool Sky { get => Raw.Sky != 0; set => Raw.Sky = (byte)(value ? 1 : 0); }
    /// <summary>If App.SetShadows turned them on.</summary>
    public bool Shadows { get => Raw.Shadows != 0; set => Raw.Shadows = (byte)(value ? 1 : 0); }
    public float[] ViewMatrix
    {
        get { fixed (float* m = Raw.ViewMatrix) return new ReadOnlySpan<float>(m, 16).ToArray(); }
    }
    public float[] Projection
    {
        get { fixed (float* m = Raw.Projection) return new ReadOnlySpan<float>(m, 16).ToArray(); }
    }

    /// <summary>As App.SetCamera.</summary>
    public void SetCamera(ReadOnlySpan<float> view, ReadOnlySpan<float> proj)
    {
        if (view.Length != 16 || proj.Length != 16) throw new ArgumentException("4×4 matrices expected");
        fixed (float* m = Raw.ViewMatrix) view.CopyTo(new Span<float>(m, 16));
        fixed (float* m = Raw.Projection) proj.CopyTo(new Span<float>(m, 16));
    }
    /// <summary>The part of player index (from 0) of count: columns or, with rows, one above the other; from three on a
    /// grid.</summary>
    public void SetSplit(int count, int index, bool rows = false)
    {
        fixed (NativeView* r = &Raw) Native.ViewSetSplit(r, count, index, rows);
    }
    /// <summary>In pixels, for the aspect of the projection.</summary>
    public (int Width, int Height) Size(App app)
    {
        int w, h;
        fixed (NativeView* r = &Raw) Native.ViewSize(app.Raw, r, &w, &h);
        return (w, h);
    }
    /// <summary>The camera component of an entity, with the aspect of the view: set target and rect before.</summary>
    public void SetEntity(App app, Entity camera)
    {
        fixed (NativeView* r = &Raw) App.Check(Native.ViewSetEntity(app.Raw, r, camera.Value));
    }
    /// <summary>What the eye sees in a flat mirror, given by its center and by half its width and half its height as
    /// vectors (right × up points to the front). Draw the texture on a flat box of that size: the faces of
    /// Mesh.Cube show a texture upright. False, and nothing changed, if the eye is behind it.</summary>
    public bool SetMirror((float X, float Y, float Z) eye, (float X, float Y, float Z) center,
        (float X, float Y, float Z) right, (float X, float Y, float Z) up, float farPlane = 100)
    {
        float* e = stackalloc float[] { eye.X, eye.Y, eye.Z };
        float* c = stackalloc float[] { center.X, center.Y, center.Z };
        float* a = stackalloc float[] { right.X, right.Y, right.Z };
        float* b = stackalloc float[] { up.X, up.Y, up.Z };
        fixed (NativeView* r = &Raw) return Native.ViewSetMirror(r, e, c, a, b, farPlane);
    }
}

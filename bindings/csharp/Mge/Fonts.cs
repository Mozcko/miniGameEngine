// Fonts, and the outline and shadow of texts (#533).
using System.Runtime.InteropServices;
using Mge.Interop;

namespace Mge;

/// <summary>A font, released by Dispose (or the finalizer), which should not happen while texts of the frame that use it
/// are waiting to be drawn.</summary>
public sealed class Font : SafeHandle
{
    private Font(nint raw) : base(0, true) => SetHandle(raw);
    public override bool IsInvalid => handle == 0;
    public nint Handle => handle;
    protected override bool ReleaseHandle()
    {
        Native.FontDestroy(handle);
        return true;
    }

    /// <summary>"fonts/title.json" is made by `mge font Title.ttf` and is sharp at any size. A .ttf or .otf works, too, for
    /// texts of about this many pixels. Relative to the asset root. Throws if it can't be read.</summary>
    public static Font Load(App app, string path, float pixels = 32)
    {
        var raw = Native.FontLoad(app.Raw, path, pixels);
        if (raw == 0) throw App.LastError(-1);
        return new Font(raw);
    }
    /// <summary>The size of a text of this many pixels.</summary>
    public (float Width, float Height) Measure(string text, float pixels)
    {
        Native.FontMeasure(handle, text, pixels, out var width, out var height);
        return (width, height);
    }
    /// <summary>The same for the built-in font, which is even with multiples of 8.</summary>
    public static (float Width, float Height) MeasureBuiltin(string text, float pixels)
    {
        Native.FontMeasure(0, text, pixels, out var width, out var height);
        return (width, height);
    }

    /// <summary>App.Text with a font (null: the built-in one) of this many pixels.</summary>
    public static unsafe void Draw(App app, Font? font, float x, float y, string text, float pixels,
        (float R, float G, float B, float A) color, TextEffects? effects = null)
    {
        float* rgba = stackalloc float[] { color.R, color.G, color.B, color.A };
        var data = (effects ?? new TextEffects()).ToNative();
        Native.UiTextFont(app.Raw, font?.handle ?? 0, x, y, text, pixels, rgba, &data);
    }
    /// <summary>The font of all widgets and subtitles; null: the built-in one. Not inside of the UI. Disposing the font brings
    /// the built-in one back.</summary>
    public static void SetUi(App app, Font? font, float pixels = 16) =>
        App.Check(Native.UiSetFont(app.Raw, font?.handle ?? 0, pixels));
    /// <summary>Of all the texts of the UI, times its scale; null: none.</summary>
    public static unsafe void SetUiEffects(App app, TextEffects? effects)
    {
        var data = effects.GetValueOrDefault().ToNative();
        App.Check(Native.UiSetTextEffects(app.Raw, effects is null ? null : &data));
    }
}

/// <summary>Behind the letters, in pixels: an outline, and a shadow or, without offset, a glow. Fonts of `mge font` have
/// round outlines and soft shadows.</summary>
public record struct TextEffects
{
    /// <summary>Width; 0: none.</summary>
    public float Outline;
    public (float R, float G, float B, float A) OutlineColor;
    /// <summary>Where it falls.</summary>
    public (float X, float Y) Shadow;
    public float ShadowSoftness;
    public (float R, float G, float B, float A) ShadowColor;

    /// <summary>Nothing, but black.</summary>
    public TextEffects()
    {
        Native.TextEffectsDefault(out var data);
        unsafe
        {
            OutlineColor = (data.OutlineColor[0], data.OutlineColor[1], data.OutlineColor[2], data.OutlineColor[3]);
            ShadowColor = (data.ShadowColor[0], data.ShadowColor[1], data.ShadowColor[2], data.ShadowColor[3]);
        }
    }

    internal unsafe Native.TextEffectsData ToNative()
    {
        var data = new Native.TextEffectsData { StructSize = (nuint)sizeof(Native.TextEffectsData), Outline = Outline, ShadowSoftness = ShadowSoftness };
        (data.OutlineColor[0], data.OutlineColor[1], data.OutlineColor[2], data.OutlineColor[3]) = OutlineColor;
        (data.Shadow[0], data.Shadow[1]) = Shadow;
        (data.ShadowColor[0], data.ShadowColor[1], data.ShadowColor[2], data.ShadowColor[3]) = ShadowColor;
        return data;
    }
}

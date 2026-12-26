// Colour vision, contrast, size of the text and subtitles (#535).
using System.Runtime.InteropServices;
using Mge.Interop;

namespace Mge;

/// <summary>Which cones are missing or weak: red, green (the most common one), blue, or all of them (only to
/// simulate).</summary>
public enum ColorDeficiency { None = 0, Protan = 1, Deutan = 2, Tritan = 3, Achromat = 4 }

/// <summary>Simulate: the game as somebody with it sees it, to check it. Otherwise what they can't tell apart is moved to
/// colours that they can, as an option for the player. Strength: 0..1, most people have a part of it.</summary>
public readonly record struct ColorVision(ColorDeficiency Deficiency, bool Simulate = false, float Strength = 1)
{
    internal Native.ColorVisionData ToNative() =>
        new() { Deficiency = (int)Deficiency, Simulate = Simulate ? (byte)1 : (byte)0, Strength = Strength };
}

public static unsafe class Accessibility
{
    /// <summary>A filter over the whole image, also the UI; null turns it off. MGE_COLOR_VISION=deutan starts any game with
    /// it.</summary>
    public static void SetColorVision(App app, ColorVision? vision)
    {
        var data = vision.GetValueOrDefault().ToNative();
        App.Check(Native.SetColorVision(app.Raw, vision is null ? null : &data));
    }
    /// <summary>The same for one colour, to choose or test a palette.</summary>
    public static (float R, float G, float B) Apply(ColorVision vision, (float R, float G, float B) color)
    {
        var data = vision.ToNative();
        float* rgb = stackalloc float[] { color.R, color.G, color.B };
        float* result = stackalloc float[3];
        App.Check(Native.ColorVisionApply(&data, rgb, result));
        return (result[0], result[1], result[2]);
    }
    /// <summary>Of two colours, 1 to 21 (WCAG 2): text needs 4.5, or 3 if it is large, and 7 with high contrast.</summary>
    public static float ContrastRatio((float R, float G, float B) a, (float R, float G, float B) b)
    {
        float* first = stackalloc float[] { a.R, a.G, a.B };
        float* second = stackalloc float[] { b.R, b.G, b.B };
        return Native.ContrastRatio(first, second);
    }
    /// <summary>Of the texts of the UI alone, on top of its scale; widgets grow with them.</summary>
    public static void SetTextScale(App app, float scale) => Native.UiSetTextScale(app.Raw, scale);
    /// <summary>The UI in white, black and yellow with outlines, or in the normal colours again.</summary>
    public static void SetHighContrast(App app, bool on) => Native.UiSetHighContrast(app.Raw, on);
}

/// <summary>Options for the player. Start from Default.</summary>
public record struct SubtitleSettings
{
    public bool Enabled;
    /// <summary>Also sounds, [Door creaks].</summary>
    public bool Captions;
    public bool SpeakerNames, SpeakerColors;
    /// <summary>On top of the scales of the UI.</summary>
    public float TextScale;
    /// <summary>0..1, how opaque the box behind the text is.</summary>
    public float Background;
    /// <summary>To read; only for lines without a length.</summary>
    public float CharactersPerSecond;
    public float MinSeconds, MaxSeconds;
    public int CharactersPerLine;
    /// <summary>Longer texts are shown in parts.</summary>
    public int Lines;

    public static SubtitleSettings Default
    {
        get
        {
            Native.SubtitleSettingsDefault(out var d);
            return new SubtitleSettings
            {
                Enabled = d.Enabled != 0,
                Captions = d.Captions != 0,
                SpeakerNames = d.SpeakerNames != 0,
                SpeakerColors = d.SpeakerColors != 0,
                TextScale = d.TextScale,
                Background = d.Background,
                CharactersPerSecond = d.CharactersPerSecond,
                MinSeconds = d.MinSeconds,
                MaxSeconds = d.MaxSeconds,
                CharactersPerLine = d.CharactersPerLine,
                Lines = d.Lines,
            };
        }
    }
}

/// <summary>Caption: a sound, not a voice.</summary>
public readonly record struct Subtitle(string Speaker, string Text, bool Caption);

/// <summary>An .srt or .vtt file, for a video or a cutscene.</summary>
public sealed class SubtitleTrack : SafeHandle
{
    private SubtitleTrack(nint track) : base(0, true)
    {
        if (track == 0) throw App.LastError(-1);
        SetHandle(track);
    }
    /// <summary>Relative to the asset root, also in packs.</summary>
    public static SubtitleTrack Load(string path) => new(Native.SubtitleTrackLoad(path));
    public static SubtitleTrack Parse(string text) => new(Native.SubtitleTrackParse(text));
    public int Count => Native.SubtitleTrackCount(handle);
    public override bool IsInvalid => handle == 0;
    protected override bool ReleaseHandle()
    {
        Native.SubtitleTrackDestroy(handle);
        return true;
    }
    internal nint Raw => handle;
}

/// <summary>Who says what, for as long as it takes to say or to read. They move on by themselves with the time of the game;
/// Draw shows them. Texts may have {#ffcc00}colour{/} and {b}bold{/b}.</summary>
public static unsafe class Subtitles
{
    public static void SetSettings(App app, SubtitleSettings settings)
    {
        static byte Flag(bool on) => on ? (byte)1 : (byte)0;
        App.Check(Native.SubtitleSetSettings(app.Raw, new Native.SubtitleSettingsData
        {
            StructSize = (nuint)sizeof(Native.SubtitleSettingsData),
            Enabled = Flag(settings.Enabled),
            Captions = Flag(settings.Captions),
            SpeakerNames = Flag(settings.SpeakerNames),
            SpeakerColors = Flag(settings.SpeakerColors),
            TextScale = settings.TextScale,
            Background = settings.Background,
            CharactersPerSecond = settings.CharactersPerSecond,
            MinSeconds = settings.MinSeconds,
            MaxSeconds = settings.MaxSeconds,
            CharactersPerLine = settings.CharactersPerLine,
            Lines = settings.Lines,
        }));
    }
    /// <summary>seconds: how long the voice speaks, 0 = as long as it takes to read. delay: seconds from now. Another line of
    /// the same speaker ends the one before; those of others are shown together.</summary>
    public static void Say(App app, string? speaker, string text, float seconds = 0, float delay = 0) =>
        App.Check(Native.SubtitleSay(app.Raw, speaker, text, seconds, delay));
    /// <summary>A sound that matters, for who can't hear it.</summary>
    public static void Caption(App app, string sound, float seconds = 0, float delay = 0) =>
        App.Check(Native.SubtitleCaption(app.Raw, sound, seconds, delay));
    /// <summary>Skipped: also what is still to come.</summary>
    public static void Clear(App app) => Native.SubtitleClear(app.Raw);
    /// <summary>Without one of their own, speakers get one of a few that differ also for the colour-blind.</summary>
    public static void SetSpeakerColor(App app, string speaker, float r, float g, float b) =>
        Native.SubtitleSetSpeakerColor(app.Raw, speaker, r, g, b);
    /// <summary>What is shown now, oldest first.</summary>
    public static Subtitle[] Visible(App app)
    {
        var shown = new Subtitle[Native.SubtitleCount(app.Raw)];
        for (int i = 0; i < shown.Length; i++)
        {
            Native.SubtitleGet(app.Raw, i, out var s);
            shown[i] = new Subtitle(Marshal.PtrToStringUTF8((nint)s.Speaker) ?? "", Marshal.PtrToStringUTF8((nint)s.Text) ?? "",
                s.Caption != 0);
        }
        return shown;
    }
    /// <summary>Between UiBegin and UiEnd. bottom: left free below, x the scale of the UI.</summary>
    public static void Draw(App app, float bottom = 40) => Native.SubtitleDraw(app.Raw, bottom);
    /// <summary>What the track has at this second, instead of the last call: each frame, with the time of the video or
    /// cutscene. null takes it away. The track may be disposed any time.</summary>
    public static void Follow(App app, SubtitleTrack? track, float seconds = 0)
    {
        Native.SubtitleFollow(app.Raw, track?.Raw ?? 0, seconds);
        GC.KeepAlive(track);
    }
}

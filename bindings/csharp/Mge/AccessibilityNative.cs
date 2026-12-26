// C declarations of colour vision, contrast and subtitles (#535); see Accessibility.cs
using System.Runtime.InteropServices;

namespace Mge.Interop;

public static unsafe partial class Native
{
    [StructLayout(LayoutKind.Sequential)]
    public struct ColorVisionData
    {
        public int Deficiency;
        public byte Simulate;
        public float Strength;
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct SubtitleSettingsData
    {
        public nuint StructSize;
        public byte Enabled, Captions, SpeakerNames, SpeakerColors;
        public float TextScale, Background, CharactersPerSecond, MinSeconds, MaxSeconds;
        public int CharactersPerLine, Lines;
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct SubtitleData
    {
        public byte* Speaker;
        public byte* Text;
        public byte Caption;
    }

    [LibraryImport(Library, EntryPoint = "mge_ui_set_text_scale")] public static partial void UiSetTextScale(nint app, float scale);
    [LibraryImport(Library, EntryPoint = "mge_ui_set_high_contrast")] public static partial void UiSetHighContrast(nint app, [MarshalAs(UnmanagedType.U1)] bool on);
    [LibraryImport(Library, EntryPoint = "mge_set_color_vision")] public static partial int SetColorVision(nint app, ColorVisionData* vision);
    [LibraryImport(Library, EntryPoint = "mge_color_vision_apply")] public static partial int ColorVisionApply(ColorVisionData* vision, float* rgb, float* outRgb);
    [LibraryImport(Library, EntryPoint = "mge_contrast_ratio")] public static partial float ContrastRatio(float* a, float* b);
    [LibraryImport(Library, EntryPoint = "mge_subtitle_settings_default")] public static partial void SubtitleSettingsDefault(out SubtitleSettingsData settings);
    [LibraryImport(Library, EntryPoint = "mge_subtitle_set_settings")] public static partial int SubtitleSetSettings(nint app, in SubtitleSettingsData settings);
    [LibraryImport(Library, EntryPoint = "mge_subtitle_say", StringMarshalling = StringMarshalling.Utf8)] public static partial int SubtitleSay(nint app, string? speaker, string text, float seconds, float delay);
    [LibraryImport(Library, EntryPoint = "mge_subtitle_caption", StringMarshalling = StringMarshalling.Utf8)] public static partial int SubtitleCaption(nint app, string sound, float seconds, float delay);
    [LibraryImport(Library, EntryPoint = "mge_subtitle_clear")] public static partial void SubtitleClear(nint app);
    [LibraryImport(Library, EntryPoint = "mge_subtitle_set_speaker_color", StringMarshalling = StringMarshalling.Utf8)] public static partial void SubtitleSetSpeakerColor(nint app, string speaker, float r, float g, float b);
    [LibraryImport(Library, EntryPoint = "mge_subtitle_count")] public static partial int SubtitleCount(nint app);
    [LibraryImport(Library, EntryPoint = "mge_subtitle_get")] [return: MarshalAs(UnmanagedType.U1)] public static partial bool SubtitleGet(nint app, int index, out SubtitleData subtitle);
    [LibraryImport(Library, EntryPoint = "mge_subtitle_draw")] public static partial void SubtitleDraw(nint app, float bottom);
    [LibraryImport(Library, EntryPoint = "mge_subtitle_track_load", StringMarshalling = StringMarshalling.Utf8)] public static partial nint SubtitleTrackLoad(string path);
    [LibraryImport(Library, EntryPoint = "mge_subtitle_track_parse", StringMarshalling = StringMarshalling.Utf8)] public static partial nint SubtitleTrackParse(string text);
    [LibraryImport(Library, EntryPoint = "mge_subtitle_track_destroy")] public static partial void SubtitleTrackDestroy(nint track);
    [LibraryImport(Library, EntryPoint = "mge_subtitle_track_count")] public static partial int SubtitleTrackCount(nint track);
    [LibraryImport(Library, EntryPoint = "mge_subtitle_follow")] public static partial void SubtitleFollow(nint app, nint track, float seconds);
}

// C declarations of fonts and the outline and shadow of texts (#533); see Fonts.cs
using System.Runtime.InteropServices;

namespace Mge.Interop;

public static unsafe partial class Native
{
    [StructLayout(LayoutKind.Sequential)]
    public struct TextEffectsData
    {
        public nuint StructSize;
        public float Outline;
        public fixed float OutlineColor[4];
        public fixed float Shadow[2];
        public float ShadowSoftness;
        public fixed float ShadowColor[4];
    }

    [LibraryImport(Library, EntryPoint = "mge_font_load", StringMarshalling = StringMarshalling.Utf8)] public static partial nint FontLoad(nint app, string path, float pixels);
    [LibraryImport(Library, EntryPoint = "mge_font_destroy")] public static partial void FontDestroy(nint font);
    [LibraryImport(Library, EntryPoint = "mge_font_measure", StringMarshalling = StringMarshalling.Utf8)] public static partial void FontMeasure(nint font, string text, float pixels, out float width, out float height);
    [LibraryImport(Library, EntryPoint = "mge_text_effects_default")] public static partial void TextEffectsDefault(out TextEffectsData effects);
    [LibraryImport(Library, EntryPoint = "mge_ui_text_font", StringMarshalling = StringMarshalling.Utf8)] public static partial void UiTextFont(nint app, nint font, float x, float y, string text, float pixels, float* color, TextEffectsData* effects);
    [LibraryImport(Library, EntryPoint = "mge_ui_set_font")] public static partial int UiSetFont(nint app, nint font, float pixels);
    [LibraryImport(Library, EntryPoint = "mge_ui_set_text_effects")] public static partial int UiSetTextEffects(nint app, TextEffectsData* effects);
}

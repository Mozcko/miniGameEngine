// C declarations of sprites and 2D lights (#529); see Lighting2D.cs
using System.Runtime.InteropServices;

namespace Mge.Interop;

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeSprite
{
    public nuint StructSize;
    public fixed float Position[2];
    public fixed float Size[2];
    public fixed float Pivot[2];
    public float Rotation;
    public fixed float UvMin[2];
    public fixed float UvMax[2];
    public fixed float Tint[4];
    public byte FlipX, FlipY, Nearest; // C bool
    public nint NormalMap;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeLight2D
{
    public nuint StructSize;
    public fixed float Color[3];
    public float Intensity, Range, Height, InnerAngle, OuterAngle, Softness;
    public byte CastsShadow; // C bool
}

public static unsafe partial class Native
{
    [LibraryImport(Library, EntryPoint = "mge_sprite_default")] public static partial void SpriteDefault(NativeSprite* sprite);
    [LibraryImport(Library, EntryPoint = "mge_ui_sprite")] public static partial int UiSprite(nint app, nint texture, NativeSprite* sprite);
    [LibraryImport(Library, EntryPoint = "mge_texture_create_normal_map")] public static partial nint TextureCreateNormalMap(nint app, int width, int height, byte* pixels, float strength);
    [LibraryImport(Library, EntryPoint = "mge_light2d_default")] public static partial void Light2DDefault(NativeLight2D* light);
    [LibraryImport(Library, EntryPoint = "mge_lighting2d_create")] public static partial nint Lighting2DCreate();
    [LibraryImport(Library, EntryPoint = "mge_lighting2d_destroy")] public static partial void Lighting2DDestroy(nint lighting);
    [LibraryImport(Library, EntryPoint = "mge_lighting2d_set_ambient")] public static partial int Lighting2DSetAmbient(nint lighting, float* ambient);
    [LibraryImport(Library, EntryPoint = "mge_lighting2d_set_depth")] public static partial int Lighting2DSetDepth(nint lighting, float depth);
    [LibraryImport(Library, EntryPoint = "mge_lighting2d_clear")] public static partial void Lighting2DClear(nint lighting);
    [LibraryImport(Library, EntryPoint = "mge_lighting2d_add_light")] public static partial int Lighting2DAddLight(nint lighting, NativeLight2D* light, float x, float y, float direction);
    [LibraryImport(Library, EntryPoint = "mge_lighting2d_add_occluder")] public static partial int Lighting2DAddOccluder(nint lighting, float* points, int count, [MarshalAs(UnmanagedType.U1)] bool closed);
    [LibraryImport(Library, EntryPoint = "mge_lighting2d_add_tiles")] public static partial int Lighting2DAddTiles(nint lighting, byte* solid, int width, int height, float* tileSize, float* origin);
    [LibraryImport(Library, EntryPoint = "mge_lighting2d_build")] public static partial int Lighting2DBuild(nint lighting, float* min, float* max);
    [LibraryImport(Library, EntryPoint = "mge_lighting2d_light_at")] public static partial int Lighting2DLightAt(nint lighting, float x, float y, float* light);
    [LibraryImport(Library, EntryPoint = "mge_ui_set_lighting2d")] public static partial int UiSetLighting2D(nint app, nint lighting, nint camera);
    [LibraryImport(Library, EntryPoint = "mge_ui_set_lit")] public static partial void UiSetLit(nint app, [MarshalAs(UnmanagedType.U1)] bool lit);
}

// Raw P/Invoke declarations for the views in mge_c.h (#528). Use the safe API in Views.cs.
using System.Runtime.InteropServices;

namespace Mge.Interop;

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeView
{
    public nuint StructSize;
    public nint Target;
    public fixed float Rect[4];
    public fixed float ViewMatrix[16];
    public fixed float Projection[16];
    public uint Layers;
    public byte Mirrored, Sky, Shadows; // C bool
}

public static unsafe partial class Native
{
    [LibraryImport(Library, EntryPoint = "mge_render_texture_create")] public static partial nint RenderTextureCreate(nint app, int width, int height, [MarshalAs(UnmanagedType.U1)] bool mipmaps);
    [LibraryImport(Library, EntryPoint = "mge_view_default")] public static partial void ViewDefault(NativeView* view);
    [LibraryImport(Library, EntryPoint = "mge_view_set_split")] public static partial void ViewSetSplit(NativeView* view, int count, int index, [MarshalAs(UnmanagedType.U1)] bool rows);
    [LibraryImport(Library, EntryPoint = "mge_view_size")] public static partial void ViewSize(nint app, NativeView* view, int* width, int* height);
    [LibraryImport(Library, EntryPoint = "mge_view_set_entity")] public static partial int ViewSetEntity(nint app, NativeView* view, ulong camera);
    [LibraryImport(Library, EntryPoint = "mge_view_set_mirror")] [return: MarshalAs(UnmanagedType.U1)] public static partial bool ViewSetMirror(NativeView* view, float* eye, float* center, float* right, float* up, float farPlane);
    [LibraryImport(Library, EntryPoint = "mge_renderer_add_view")] public static partial int AddView(nint app, NativeView* view);
    [LibraryImport(Library, EntryPoint = "mge_renderer_set_draw_layers")] public static partial void SetDrawLayers(nint app, uint layers);
}

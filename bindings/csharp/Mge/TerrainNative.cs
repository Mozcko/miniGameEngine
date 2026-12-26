// Raw P/Invoke declarations for terrain in mge_c.h (#525). Use the safe API in Terrain.cs.
using System.Runtime.InteropServices;

namespace Mge.Interop;

[StructLayout(LayoutKind.Sequential)]
public struct NativeTerrainNoise
{
    public nuint StructSize;
    public uint Seed;
    public float Height, Size;
    public int Octaves;
    public float Bend;
    public byte Ridged; // C bool
    public float Sharpness;
}

[StructLayout(LayoutKind.Sequential)]
public struct NativeTerrainRule
{
    public nuint StructSize;
    public int Layer;
    public float MinHeight, MaxHeight, HeightBlend, MinSlope, MaxSlope, SlopeBlend, Strength, Noise, NoiseSize;
    public uint Seed;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeTerrainLayer
{
    public nuint StructSize;
    public nint Albedo, Normal, MetallicRoughness;
    public fixed float Color[3];
    public float TileSize, Roughness, Metallic, NormalScale;
    public byte Triplanar; // C bool
}

[StructLayout(LayoutKind.Sequential)]
public struct NativeTerrainSettings
{
    public nuint StructSize;
    public float Detail;
    public uint TextureSize;
    public byte Pbr, ReceivesDecals; // C bool
    public float Variation, VariationSize;
}

[StructLayout(LayoutKind.Sequential)]
public unsafe struct NativeTerrainMove
{
    public fixed float Feet[3];
    public fixed float GroundNormal[3];
    public byte Grounded, OnSteepSlope, HitWall; // C bool
}

public static unsafe partial class Native
{
    [LibraryImport(Library, EntryPoint = "mge_terrain_create")] public static partial nint TerrainCreate(nint app, int samplesX, int samplesZ, float spacing, float* origin);
    [LibraryImport(Library, EntryPoint = "mge_terrain_create_from_png", StringMarshalling = StringMarshalling.Utf8)]
    public static partial nint TerrainCreateFromPng(nint app, string path, float minHeight, float maxHeight, float spacing, float* origin);
    [LibraryImport(Library, EntryPoint = "mge_terrain_destroy")] public static partial void TerrainDestroy(nint terrain);
    [LibraryImport(Library, EntryPoint = "mge_terrain_get_size")] public static partial void TerrainGetSize(nint terrain, int* samplesX, int* samplesZ);
    [LibraryImport(Library, EntryPoint = "mge_terrain_set_origin")] public static partial void TerrainSetOrigin(nint terrain, float* origin);
    [LibraryImport(Library, EntryPoint = "mge_terrain_set_heights")] public static partial int TerrainSetHeights(nint terrain, float* heights, nuint count);
    [LibraryImport(Library, EntryPoint = "mge_terrain_get_heights")] public static partial int TerrainGetHeights(nint terrain, float* heights, nuint count);
    [LibraryImport(Library, EntryPoint = "mge_terrain_noise_default")] public static partial void TerrainNoiseDefault(NativeTerrainNoise* noise);
    [LibraryImport(Library, EntryPoint = "mge_terrain_add_noise")] public static partial int TerrainAddNoise(nint terrain, NativeTerrainNoise* noise);
    [LibraryImport(Library, EntryPoint = "mge_terrain_raise")] public static partial void TerrainRaise(nint terrain, float x, float z, float radius, float amount);
    [LibraryImport(Library, EntryPoint = "mge_terrain_flatten")] public static partial void TerrainFlatten(nint terrain, float x, float z, float radius, float height, float strength);
    [LibraryImport(Library, EntryPoint = "mge_terrain_smooth")] public static partial void TerrainSmooth(nint terrain, float x, float z, float radius, float strength);
    [LibraryImport(Library, EntryPoint = "mge_terrain_height_at")] public static partial float TerrainHeightAt(nint terrain, float x, float z);
    [LibraryImport(Library, EntryPoint = "mge_terrain_normal_at")] public static partial void TerrainNormalAt(nint terrain, float x, float z, float* normal);
    [LibraryImport(Library, EntryPoint = "mge_terrain_raycast")]
    [return: MarshalAs(UnmanagedType.U1)] public static partial bool TerrainRaycast(nint terrain, float* origin, float* direction, float maxDistance, float* point, float* normal);
    [LibraryImport(Library, EntryPoint = "mge_terrain_paint")] public static partial void TerrainPaint(nint terrain, float x, float z, float radius, int layer, float strength);
    [LibraryImport(Library, EntryPoint = "mge_terrain_rule_default")] public static partial void TerrainRuleDefault(NativeTerrainRule* rule);
    [LibraryImport(Library, EntryPoint = "mge_terrain_apply_rules")] public static partial int TerrainApplyRules(nint terrain, NativeTerrainRule* rules, int count);
    [LibraryImport(Library, EntryPoint = "mge_terrain_layer_at")] public static partial int TerrainLayerAt(nint terrain, float x, float z);
    [LibraryImport(Library, EntryPoint = "mge_terrain_settings_default")] public static partial void TerrainSettingsDefault(NativeTerrainSettings* settings);
    [LibraryImport(Library, EntryPoint = "mge_terrain_set_settings")] public static partial int TerrainSetSettings(nint terrain, NativeTerrainSettings* settings);
    [LibraryImport(Library, EntryPoint = "mge_terrain_layer_default")] public static partial void TerrainLayerDefault(NativeTerrainLayer* layer);
    [LibraryImport(Library, EntryPoint = "mge_terrain_set_layer")] public static partial int TerrainSetLayer(nint terrain, int index, NativeTerrainLayer* layer);
    [LibraryImport(Library, EntryPoint = "mge_renderer_draw_terrain")] public static partial void DrawTerrain(nint app, nint terrain);
    [LibraryImport(Library, EntryPoint = "mge_rigid_body_set_terrain")] public static partial int RigidBodySetTerrain(nint app, ulong entity, nint terrain);
    [LibraryImport(Library, EntryPoint = "mge_terrain_move_capsule")]
    public static partial int TerrainMoveCapsule(nint terrain, float* feet, float radius, float height, float* delta, float maxSlope, byte wasGrounded, NativeTerrainMove* move);
}

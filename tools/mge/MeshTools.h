#pragma once

#include <mge/core/Json.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// mge mesh optimize / mge mesh lod (#384): glTF mesh processing with meshoptimizer, in the CLI only (never in
// the runtime libraries). Works on the glTF JSON and its binary data directly, so everything the commands
// don't touch (materials, images, skins, animations, extensions) is kept as authored.
namespace mge {
    struct MeshData;
}

namespace mge::cli {

    // A glTF document: JSON plus the bytes of each buffer (GLB BIN chunk, data URIs and external files)
    struct GltfDocument {
        json::Value json;
        std::vector<std::vector<std::uint8_t>> buffers;
    };

    // Reads a .glb or .gltf (external buffers relative to the file). false + error on failure.
    bool readGltfDocument(const std::filesystem::path& file, GltfDocument& out, std::string& error);
    // Writes one buffer: a .glb (BIN chunk) or, for any other extension, a .gltf with the buffer as a data
    // URI. Unreferenced accessors and buffer views are dropped and the buffers merged first.
    bool writeGltfDocument(const std::filesystem::path& file, GltfDocument doc, std::string& error);
    std::vector<std::uint8_t> glbBytes(GltfDocument doc);

    // A single-mesh GLB (positions, normals, uvs, colors, 32-bit indices): fixtures for tests and samples
    std::vector<std::uint8_t> meshToGlb(const MeshData& mesh, const std::string& name = "Mesh");

    // Vertex-cache statistics of a triangle list (meshopt_analyzeVertexCache, 16-entry FIFO)
    struct MeshStats {
        std::size_t vertices = 0;
        std::size_t triangles = 0;
        double acmr = 0.0;     // Average cache miss ratio: transformed vertices per triangle (0.5 … 3)
        double atvr = 0.0;     // Average transformed vertex ratio: transformed vertices per vertex (≥ 1)
        double overdraw = 0.0; // Shaded / covered pixels from a few orthographic views (≥ 1)
    };

    struct PrimitiveReport {
        int mesh = 0, primitive = 0;
        MeshStats before, after;
        bool remapped = false; // Vertex streams reordered (false when other primitives share them)
        std::string skipped;   // Why the primitive was left alone ("" = optimized)
    };

    struct OptimizeOptions {
        bool quantize =
            false; // KHR_mesh_quantization: normals/tangents as normalized bytes, uvs/colors in 16/8 bits
        float overdrawThreshold = 1.05f; // ACMR the overdraw pass may give up (meshopt_optimizeOverdraw)
    };

    struct OptimizeReport {
        std::vector<PrimitiveReport> primitives;
        MeshStats before, after; // Totals (ACMR/ATVR/overdraw weighted by triangles / vertices)
        bool quantized = false;
    };

    // Vertex cache, overdraw and vertex fetch optimization of every triangle primitive
    bool optimizeDocument(GltfDocument& doc, const OptimizeOptions& options, OptimizeReport& report,
                          std::string& error);

    struct LodOptions {
        std::vector<float> ratios{0.5f, 0.25f, 0.1f}; // Index-count ratio of each level (1 > r > 0)
        float targetError = 0.02f;                    // meshopt_simplify error, relative to the mesh extents
        std::vector<float> coverage; // MSFT_screencoverage, one per level incl. LOD 0 (empty = 0.4, halving)
    };

    struct LodLevelReport {
        float ratio = 0.0f;
        std::size_t triangles = 0;
        double error = 0.0; // Relative simplification error meshopt reported (worst primitive)
    };

    struct LodMeshReport {
        int mesh = 0;
        std::string name;
        std::size_t triangles = 0; // LOD 0
        std::vector<LodLevelReport> levels;
    };

    struct LodReport {
        std::vector<LodMeshReport> meshes;
        int nodes = 0; // Nodes that got an MSFT_lod chain
    };

    // Simplified LOD meshes (sharing the original vertices) attached to every mesh node as MSFT_lod, with
    // MSFT_screencoverage hints in the node's extras (read by the engine's glTF loader, #367)
    bool buildLods(GltfDocument& doc, const LodOptions& options, LodReport& report, std::string& error);

    json::Value reportJson(const OptimizeReport& report);
    json::Value reportJson(const LodReport& report);

    // mge mesh optimize <in> -o <out> [--quantize] [--json]
    // mge mesh lod <in> -o <out> [--ratios a,b,c] [--error e] [--coverage c0,c1,…] [--json]
    int cmdMesh(int argc, char* argv[]);

} // namespace mge::cli

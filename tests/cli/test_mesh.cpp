#include <doctest/doctest.h>

#include "MeshTools.h"

#include <mge/core/Random.h>
#include <mge/gltf/GltfLoader.h>
#include <mge/procgen/Primitives.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace mge::cli;
namespace fs = std::filesystem;

namespace {

    fs::path tempDir() {
        const fs::path dir = fs::temp_directory_path() / "mge_cli_mesh_tests";
        fs::create_directories(dir);
        return dir;
    }

    void writeBytes(const fs::path& file, const std::vector<std::uint8_t>& bytes) {
        std::ofstream out(file, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }

    // A geodesic sphere with its triangles shuffled: a poor vertex cache order to optimize
    mge::MeshData scrambledSphere(int subdivisions = 3) {
        mge::MeshData mesh = mge::primitives::icosphere(1.0f, subdivisions);
        const std::size_t triangles = mesh.indices.size() / 3;
        mge::Pcg32 rng(42u, 7u);
        for (std::size_t i = triangles - 1; i > 0; --i) {
            const std::size_t j = rng.nextU32() % (i + 1);
            for (std::size_t k = 0; k < 3; ++k) std::swap(mesh.indices[i * 3 + k], mesh.indices[j * 3 + k]);
        }
        return mesh;
    }

    std::optional<mge::GltfModel> loadBytes(const std::vector<std::uint8_t>& bytes) {
        return mge::loadGltfFromMemory(bytes.data(), bytes.size());
    }

    std::size_t triangleCount(const mge::GltfModel& model, int mesh) {
        std::size_t total = 0;
        for (const mge::GltfPrimitive& p : model.meshes[static_cast<std::size_t>(mesh)].primitives)
            total += p.mesh.indices.size() / 3;
        return total;
    }

    int run(std::vector<std::string> args) {
        std::vector<char*> argv;
        for (std::string& a : args) argv.push_back(a.data());
        return cmdMesh(static_cast<int>(argv.size()), argv.data());
    }

} // namespace

TEST_CASE("mesh tools: meshToGlb round-trips through the glTF loader") {
    const mge::MeshData sphere = mge::primitives::icosphere(1.0f, 2);
    const auto model = loadBytes(meshToGlb(sphere, "Ball"));
    REQUIRE(model);
    REQUIRE(model->meshes.size() == 1);
    REQUIRE(model->meshes[0].primitives.size() == 1);
    const mge::MeshData& loaded = model->meshes[0].primitives[0].mesh;
    CHECK(loaded.positions.size() == sphere.positions.size());
    CHECK(loaded.indices == sphere.indices);
    CHECK(model->nodes[0].name == "Ball");
}

TEST_CASE("mesh tools: optimize improves the vertex cache and keeps the geometry") {
    const mge::MeshData sphere = scrambledSphere();
    GltfDocument doc;
    std::string error;
    const fs::path in = tempDir() / "scrambled.glb";
    writeBytes(in, meshToGlb(sphere));
    REQUIRE(readGltfDocument(in, doc, error));

    OptimizeReport report;
    REQUIRE(optimizeDocument(doc, {}, report, error));
    REQUIRE(report.primitives.size() == 1);
    const PrimitiveReport& p = report.primitives[0];
    CHECK(p.skipped.empty());
    CHECK(p.remapped);
    CHECK(p.after.triangles == p.before.triangles);
    CHECK(p.before.acmr > 1.5);                // Shuffled: most triangles miss the cache
    CHECK(p.after.acmr < p.before.acmr * 0.6); // A sphere optimizes to ~0.7
    CHECK(p.after.atvr <= p.before.atvr);

    const auto model = loadBytes(glbBytes(doc));
    REQUIRE(model);
    const mge::MeshData& out = model->meshes[0].primitives[0].mesh;
    CHECK(out.indices.size() == sphere.indices.size());
    CHECK(out.positions.size() == sphere.positions.size());
    // Same triangles, reordered: compare the sorted sets of triangle centroids
    const auto centroids = [](const mge::MeshData& m) {
        std::vector<std::tuple<long, long, long>> c;
        for (std::size_t i = 0; i < m.indices.size(); i += 3) {
            const glm::vec3 v =
                (m.positions[m.indices[i]] + m.positions[m.indices[i + 1]] + m.positions[m.indices[i + 2]]) *
                (1000.0f / 3.0f);
            c.emplace_back(std::lround(v.x), std::lround(v.y), std::lround(v.z));
        }
        std::sort(c.begin(), c.end());
        return c;
    };
    CHECK(centroids(out) == centroids(sphere));
    // The JSON report carries both sides
    const mge::json::Value json = reportJson(report);
    CHECK(json["before"].integer("triangles") == static_cast<int>(sphere.triangleCount()));
    CHECK(json["after"].number("acmr") < json["before"].number("acmr"));
}

TEST_CASE("mesh tools: --quantize writes KHR_mesh_quantization that the loader reads") {
    GltfDocument doc;
    std::string error;
    const fs::path in = tempDir() / "quantize.glb";
    writeBytes(in, meshToGlb(mge::primitives::uvSphere(1.0f, 16, 8)));
    REQUIRE(readGltfDocument(in, doc, error));
    OptimizeOptions options;
    options.quantize = true;
    OptimizeReport report;
    REQUIRE(optimizeDocument(doc, options, report, error));
    CHECK(report.quantized);

    const fs::path out = tempDir() / "quantized.glb";
    REQUIRE(writeGltfDocument(out, doc, error));
    GltfDocument written;
    REQUIRE(readGltfDocument(out, written, error));
    CHECK(written.json["extensionsRequired"][0].asString() == "KHR_mesh_quantization");
    const int normal = written.json["meshes"][0]["primitives"][0]["attributes"].integer("NORMAL");
    CHECK(written.json["accessors"][static_cast<std::size_t>(normal)].integer("componentType") == 5120);
    // Only the new streams remain: the float originals were dropped from the file
    CHECK(written.json["accessors"].size() == 5);

    const auto model = mge::loadGltfFile(out);
    REQUIRE(model);
    const mge::MeshData& mesh = model->meshes[0].primitives[0].mesh;
    REQUIRE(!mesh.normals.empty());
    for (const glm::vec3& n : mesh.normals) CHECK(glm::length(n) == doctest::Approx(1.0f).epsilon(0.02));
}

TEST_CASE("mesh tools: primitives sharing vertex accessors only get their indices reordered") {
    GltfDocument doc;
    std::string error;
    const fs::path in = tempDir() / "shared.glb";
    writeBytes(in, meshToGlb(scrambledSphere(2)));
    REQUIRE(readGltfDocument(in, doc, error));
    // A second primitive drawing the same vertices
    mge::json::Value& primitives = doc.json.object()["meshes"].array()[0].object()["primitives"];
    primitives.array().push_back(primitives[0]);
    OptimizeReport report;
    REQUIRE(optimizeDocument(doc, {}, report, error));
    REQUIRE(report.primitives.size() == 2);
    CHECK_FALSE(report.primitives[0].remapped);
    CHECK_FALSE(report.primitives[1].remapped);
    CHECK(report.primitives[0].after.acmr < report.primitives[0].before.acmr);
    CHECK(loadBytes(glbBytes(doc)));
}

TEST_CASE("mesh tools: lod adds an MSFT_lod chain with screen coverage") {
    GltfDocument doc;
    std::string error;
    const fs::path in = tempDir() / "lod.glb";
    writeBytes(in, meshToGlb(mge::primitives::icosphere(1.0f, 4), "Rock"));
    REQUIRE(readGltfDocument(in, doc, error));
    LodOptions options;
    options.ratios = {0.5f, 0.2f};
    LodReport report;
    REQUIRE(buildLods(doc, options, report, error));
    CHECK(report.nodes == 1);
    REQUIRE(report.meshes.size() == 1);
    REQUIRE(report.meshes[0].levels.size() == 2);
    CHECK(report.meshes[0].levels[0].triangles < report.meshes[0].triangles);
    CHECK(report.meshes[0].levels[1].triangles < report.meshes[0].levels[0].triangles);

    const auto model = loadBytes(glbBytes(doc));
    REQUIRE(model);
    REQUIRE(model->nodes.size() == 3);
    const mge::GltfNode& root = model->nodes[0];
    REQUIRE(root.lodNodes.size() == 2);
    REQUIRE(root.lodScreenCoverage.size() == 3);
    CHECK(root.lodScreenCoverage[0] == doctest::Approx(0.4f));
    CHECK(root.lodScreenCoverage[2] == doctest::Approx(0.1f));
    const int lod1 = model->nodes[static_cast<std::size_t>(root.lodNodes[0])].meshIndex;
    const int lod2 = model->nodes[static_cast<std::size_t>(root.lodNodes[1])].meshIndex;
    CHECK(triangleCount(*model, lod1) < triangleCount(*model, root.meshIndex));
    CHECK(triangleCount(*model, lod2) < triangleCount(*model, lod1));
    CHECK(model->scenes[0].rootNodes == std::vector<int>{0}); // LOD nodes are not in the scene

    // Bad options
    LodOptions bad;
    bad.ratios = {1.5f};
    CHECK_FALSE(buildLods(doc, bad, report, error));
    bad.ratios = {0.5f};
    bad.coverage = {0.5f};
    CHECK_FALSE(buildLods(doc, bad, report, error));
}

TEST_CASE("mesh tools: mge mesh command line") {
    const fs::path dir = tempDir();
    const fs::path in = dir / "cmd.glb";
    writeBytes(in, meshToGlb(scrambledSphere(2)));

    CHECK(run({}) == 2);
    CHECK(run({"--help"}) == 0);
    CHECK(run({"squash", in.string()}) == 2);
    CHECK(run({"optimize", in.string()}) == 2); // No -o
    CHECK(run({"optimize", (dir / "missing.glb").string(), "-o", "x.glb"}) == 1);
    CHECK(run({"lod", in.string(), "-o", (dir / "x.glb").string(), "--ratios", "a,b"}) == 2);
    CHECK(run({"optimize", in.string(), "-o", (dir / "x.glb").string(), "--bogus"}) == 2);

    const fs::path optimized = dir / "cmd_optimized.gltf"; // .gltf: embedded data URI
    CHECK(run({"optimize", in.string(), "-o", optimized.string(), "--json"}) == 0);
    const auto model = mge::loadGltfFile(optimized);
    REQUIRE(model);
    CHECK(model->meshes[0].primitives[0].mesh.triangleCount() == scrambledSphere(2).triangleCount());

    const fs::path lod = dir / "cmd_lod.glb";
    CHECK(run({"lod", optimized.string(), "-o", lod.string(), "--ratios", "0.5", "--coverage", "0.3,0.05"}) ==
          0);
    const auto withLod = mge::loadGltfFile(lod);
    REQUIRE(withLod);
    REQUIRE(withLod->nodes[0].lodScreenCoverage.size() == 2);
    CHECK(withLod->nodes[0].lodScreenCoverage[1] == doctest::Approx(0.05f));
}

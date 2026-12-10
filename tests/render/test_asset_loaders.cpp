// AssetManager loaders of mge_graphics (#219): textures and glTF models decoded on workers, uploaded in
// update()
#include "../gpu/GpuTestContext.h"

#include <doctest/doctest.h>
#include <mge/core/AssetManager.h>
#include <mge/core/Jobs.h>
#include <mge/graphics/AssetLoaders.h>
#include <mge/graphics/GpuModel.h>
#include <mge/graphics/Texture2D.h>
#include <mge/procgen/Image.h>

#include <chrono>
#include <filesystem>
#include <fstream>

using namespace mge;
using mge_test::GpuTestContext;

TEST_CASE("Render: textures and glTF models load asynchronously through the AssetManager (#219)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    JobSystem jobs(2);
    AssetManager assets(&jobs);
    registerGraphicsAssetLoaders(assets, device);
    CHECK(assets.hasLoader<Texture2D>());
    CHECK(assets.hasLoader<GpuModel>());

    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "mge_asset_loaders";
    std::filesystem::create_directories(dir);
    REQUIRE(writePng(Image(8, 4, glm::vec4(0.5f, 0.0f, 1.0f, 1.0f)), dir / "tile.png"));
    // Minimal glTF: one triangle, buffer embedded as a data URI
    {
        std::ofstream out(dir / "tri.gltf", std::ios::binary);
        out << R"({"asset": {"version": "2.0"},
            "buffers": [{"byteLength": 36, "uri": "data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA"}],
            "bufferViews": [{"buffer": 0, "byteLength": 36}],
            "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
                           "min": [0, 0, 0], "max": [1, 1, 0]}],
            "meshes": [{"primitives": [{"attributes": {"POSITION": 0}}]}],
            "nodes": [{"mesh": 0}], "scenes": [{"nodes": [0]}], "scene": 0})";
    }

    Handle<Texture2D> texture = assets.load<Texture2D>(dir / "tile.png");
    Handle<GpuModel> model = assets.load<GpuModel>(dir / "tri.gltf");
    Handle<Texture2D> missing = assets.load<Texture2D>(dir / "nope.png");
    assets.finishAll();
    REQUIRE(texture.ready());
    CHECK(texture->width() == 8);
    CHECK(texture->height() == 4);
    REQUIRE(model.ready());
    CHECK(model->meshes.size() == 1);
    CHECK(missing.failed());
    CHECK(assets.progress().failed == 1);

    // Hot reload: a bigger image replaces the texture behind the same handle
    REQUIRE(writePng(Image(16, 16, glm::vec4(1.0f)), dir / "tile.png"));
    std::filesystem::last_write_time(dir / "tile.png", std::filesystem::last_write_time(dir / "tile.png") +
                                                           std::chrono::seconds(2));
    CHECK(assets.reloadChanged() == 1);
    assets.finishAll();
    CHECK(texture->width() == 16);
    CHECK(texture.version() == 2);

    texture = {};
    model = {};
    std::filesystem::remove_all(dir);
}

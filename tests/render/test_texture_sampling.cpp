// Mipmaps and texture samplers (#407): a high-frequency floor at a grazing angle turns smooth with mipmaps,
// repeat / mirrored / clamp wrap modes tile as asked, and glTF samplers reach the model's material
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <doctest/doctest.h>
#include <mge/gltf/GltfModel.h>
#include <mge/graphics/GpuModel.h>
#include <mge/graphics/MeshRenderer.h>
#include <mge/procgen/Image.h>
#include <mge/procgen/Primitives.h>

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    constexpr std::uint32_t kSize = 128;
    constexpr SDL_GPUTextureFormat kFormat = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;

    std::vector<std::uint8_t> checkerPixels(std::uint32_t size) {
        std::vector<std::uint8_t> rgba(std::size_t(size) * size * 4);
        for (std::uint32_t y = 0; y < size; ++y)
            for (std::uint32_t x = 0; x < size; ++x) {
                const std::uint8_t v = ((x + y) % 2) ? 255 : 0;
                std::uint8_t* p = &rgba[(std::size_t(y) * size + x) * 4];
                p[0] = p[1] = p[2] = v;
                p[3] = 255;
            }
        return rgba;
    }

    mge_test::Image render(GpuDevice& device, MeshRenderer& renderer, const GpuMesh& mesh,
                           const glm::mat4& model, const glm::mat4& viewProjection, const Texture2D& texture,
                           const MeshMaterial& material) {
        GpuTexture target = device.createRenderTarget(kSize, kSize, kFormat);
        CommandBuffer cmd = device.acquireCommandBuffer();
        REQUIRE(renderer.begin(cmd, target.get(), kSize, kSize, {0.2f, 0.2f, 0.6f, 1.0f}));
        renderer.setCamera(viewProjection, glm::vec3(0.0f));
        renderer.draw(mesh, model, &texture, MeshPass::Opaque, material);
        renderer.end();
        REQUIRE(cmd.submitAndWait());
        return mge_test::Image{kSize, kSize, device.downloadTexture(target, kSize, kSize)};
    }

    // Mean absolute difference between horizontal neighbours over rows [y0, y1): high = aliasing noise
    float roughness(const mge_test::Image& image, std::uint32_t y0, std::uint32_t y1) {
        double sum = 0.0;
        int count = 0;
        for (std::uint32_t y = y0; y < y1; ++y)
            for (std::uint32_t x = 8; x + 1 < kSize - 8; ++x) {
                sum += std::abs(int(image.pixel(x, y)[0]) - int(image.pixel(x + 1, y)[0]));
                ++count;
            }
        return float(sum / count);
    }
} // namespace

TEST_CASE("Texture2D: generated mip chain and level count (#407)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    CHECK(Texture2D::fullMipCount(1, 1) == 1);
    CHECK(Texture2D::fullMipCount(64, 64) == 7);
    CHECK(Texture2D::fullMipCount(100, 30) == 7);
    const std::vector<std::uint8_t> pixels = checkerPixels(64);
    const Texture2D plain = Texture2D::fromPixels(gpu.device(), 64, 64, pixels.data());
    const Texture2D mipped =
        Texture2D::fromPixels(gpu.device(), 64, 64, pixels.data(), TextureOptions{false, true});
    REQUIRE(plain);
    REQUIRE(mipped);
    CHECK(plain.levels() == 1);
    CHECK(mipped.levels() == 7);
    // updateRegion keeps working (and refreshes the mips)
    const std::uint8_t red[4] = {255, 0, 0, 255};
    Texture2D editable =
        Texture2D::fromPixels(gpu.device(), 64, 64, pixels.data(), TextureOptions{false, true});
    CHECK(editable.updateRegion(gpu.device(), 0, 0, 1, 1, red));
}

TEST_CASE("Render: mipmapped linear sampling removes aliasing on a grazing floor (#407)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, kFormat);
    REQUIRE(renderer.valid());

    MeshData floor = primitives::plane(40.0f, 40.0f);
    for (glm::vec2& uv : floor.uvs) uv *= 4.0f; // 4 × 64 texels over 40 m: sub-pixel checks far away
    const GpuMesh mesh = device.uploadMesh(floor);
    const std::vector<std::uint8_t> pixels = checkerPixels(64);
    const Texture2D plain = Texture2D::fromPixels(device, 64, 64, pixels.data());
    const Texture2D mipped =
        Texture2D::fromPixels(device, 64, 64, pixels.data(), TextureOptions{false, true});

    const glm::mat4 projection = glm::perspectiveRH_ZO(glm::radians(60.0f), 1.0f, 0.05f, 100.0f);
    const glm::mat4 view = glm::lookAt(glm::vec3(0, 0.6f, 0), glm::vec3(0, 0.3f, -4.0f), glm::vec3(0, 1, 0));
    MeshMaterial nearest;
    nearest.sampler.wrapU = nearest.sampler.wrapV = TextureWrap::Repeat;
    const MeshMaterial trilinear = [] {
        MeshMaterial m;
        m.sampler = TextureSampler::linearRepeat();
        return m;
    }();
    MeshMaterial anisotropic;
    anisotropic.sampler = TextureSampler::linearRepeat(8.0f);

    const mge_test::Image aliased =
        render(device, renderer, mesh, glm::mat4(1.0f), projection * view, plain, nearest);
    const mge_test::Image smooth =
        render(device, renderer, mesh, glm::mat4(1.0f), projection * view, mipped, trilinear);
    const mge_test::Image sharp =
        render(device, renderer, mesh, glm::mat4(1.0f), projection * view, mipped, anisotropic);

    // The far floor (just below the horizon) shimmers with nearest sampling, is smooth grey with mipmaps
    const std::uint32_t horizon = kSize / 2 - 4;
    const float far0 = roughness(aliased, horizon - 2, horizon + 14);
    const float far1 = roughness(smooth, horizon - 2, horizon + 14);
    MESSAGE("nearest " << far0 << ", trilinear " << far1 << ", anisotropic "
                       << roughness(sharp, horizon - 2, horizon + 14));
    CHECK(far0 > 40.0f);
    CHECK(far1 < far0 * 0.25f);
    CHECK(roughness(sharp, horizon - 2, horizon + 14) < far0 * 0.5f);
    // Mip-filtered texels average to mid grey
    const std::uint8_t* grey = smooth.pixel(kSize / 2, horizon + 6);
    CHECK(std::abs(int(grey[0]) - 128) < 40);

    const mge_test::GoldenResult result = mge_test::compareWithGolden("sampler_grazing_trilinear", smooth);
    if (!result.message.empty()) MESSAGE(result.message);
    CHECK(result.passed);
}

TEST_CASE("Render: repeat, mirrored-repeat and clamp wrap modes on UVs beyond [0, 1] (#407)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    MeshRenderer renderer(device, kFormat);
    REQUIRE(renderer.valid());

    // 2×1 texture: red | blue; a screen-filling quad with u in [0, 2]
    const std::uint8_t pixels[8] = {255, 0, 0, 255, 0, 0, 255, 255};
    const Texture2D texture = Texture2D::fromPixels(device, 2, 1, pixels);
    MeshData quad = primitives::plane(2.0f, 2.0f);
    for (glm::vec2& uv : quad.uvs) uv.x *= 2.0f;
    const GpuMesh mesh = device.uploadMesh(quad);
    // Plane on XZ facing +Y → rotate to face the camera (+Z)
    const glm::mat4 model = glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(1, 0, 0));
    const glm::mat4 viewProjection = glm::ortho(-1.0f, 1.0f, -1.0f, 1.0f, -5.0f, 5.0f);

    auto colourAt = [](const mge_test::Image& image, float u) {
        const std::uint8_t* p = image.pixel(std::uint32_t(u * kSize), kSize / 2);
        return p[0] > 128 ? 'r' : (p[2] > 128 ? 'b' : '?');
    };
    auto stripes = [&](TextureWrap wrap) {
        MeshMaterial material;
        material.sampler.wrapU = wrap;
        const mge_test::Image image =
            render(device, renderer, mesh, model, viewProjection, texture, material);
        return std::string{colourAt(image, 0.125f), colourAt(image, 0.375f), colourAt(image, 0.625f),
                           colourAt(image, 0.875f)};
    };
    CHECK(stripes(TextureWrap::Repeat) == "rbrb");
    CHECK(stripes(TextureWrap::MirroredRepeat) == "rbbr");
    CHECK(stripes(TextureWrap::ClampToEdge) == "rbbb"); // The default: as before
}

TEST_CASE("uploadModel maps glTF samplers onto the material and mipmaps those images (#407)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    Image checker(8, 8, glm::vec4(1.0f));
    GltfModel model;
    for (int i = 0; i < 2; ++i) {
        GltfImage image;
        image.encodedBytes = encodePng(checker);
        if (i == 1) image.encodedBytes.push_back(0); // A distinct image (trailing byte is ignored)
        model.images.push_back(image);
    }
    GltfSampler tiled;
    tiled.magFilter = GltfFilterMode::Linear;
    tiled.minFilter = GltfFilterMode::LinearMipmapLinear;
    tiled.wrapS = GltfWrapMode::Repeat;
    tiled.wrapT = GltfWrapMode::MirroredRepeat;
    model.samplers.push_back(tiled);
    model.textures.push_back({"tiled", 0, 0});
    model.textures.push_back({"plain", 1, -1}); // No sampler: engine default
    for (int t = 0; t < 2; ++t) {
        GltfMaterial material;
        material.baseColorTexture = t;
        model.materials.push_back(material);
        GltfPrimitive primitive;
        primitive.mesh = primitives::box(glm::vec3(1.0f));
        primitive.materialIndex = t;
        GltfMesh mesh;
        mesh.primitives.push_back(primitive);
        model.meshes.push_back(mesh);
    }

    const GpuModel uploaded = uploadModel(gpu.device(), model);
    REQUIRE(uploaded.meshes.size() == 2);
    const TextureSampler& s0 = uploaded.meshes[0].primitives.at(0).material.sampler;
    CHECK(s0.magFilter == TextureFilter::Linear);
    CHECK(s0.minFilter == TextureFilter::Linear);
    CHECK(s0.mipmaps);
    CHECK(s0.mipFilter == TextureFilter::Linear);
    CHECK(s0.wrapU == TextureWrap::Repeat);
    CHECK(s0.wrapV == TextureWrap::MirroredRepeat);
    CHECK(uploaded.meshes[1].primitives.at(0).material.sampler == TextureSampler{});
    REQUIRE(uploaded.textures.size() == 2);
    CHECK(uploaded.textures[0]->levels() == 4);
    CHECK(uploaded.textures[1]->levels() == 1);
}

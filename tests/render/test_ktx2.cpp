// KTX2 textures (#385): BC7 / ASTC / RGBA8 levels uploaded by Texture2D, the BC7 CPU fallback and
// orientation.
#include "../gpu/GpuTestContext.h"
#include "RenderTest.h"

#include <mge/graphics/MeshRenderer.h>
#include <mge/graphics/Texture2D.h>
#include <mge/procgen/Image.h>
#include <mge/procgen/Ktx2.h>

#ifdef MGE_TEST_HAS_TEXTURE_TOOLS
#include <TextureTools.h>
#endif

#include <algorithm>
#include <cstdlib>

using namespace mge;
using mge_test::GpuTestContext;

#ifdef MGE_TEST_HAS_TEXTURE_TOOLS
namespace {
    // 16×16, row 0 at top: red | green over blue | white quadrants
    Image quadrants() {
        Image image(16, 16);
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 16; ++x) {
                const bool right = x >= 8, bottom = y >= 8;
                image.set(x, y,
                          !bottom ? (right ? glm::vec4(0, 1, 0, 1) : glm::vec4(1, 0, 0, 1))
                                  : (right ? glm::vec4(1, 1, 1, 1) : glm::vec4(0, 0, 1, 1)));
            }
        return image;
    }

    MeshData fullscreenQuad() {
        MeshData quad;
        const glm::vec3 n(0.0f, 0.0f, 1.0f);
        const auto a = quad.addVertex({-1, -1, 0}, n, glm::vec4(1.0f), {0, 0});
        const auto b = quad.addVertex({1, -1, 0}, n, glm::vec4(1.0f), {1, 0});
        const auto c = quad.addVertex({1, 1, 0}, n, glm::vec4(1.0f), {1, 1});
        const auto d = quad.addVertex({-1, 1, 0}, n, glm::vec4(1.0f), {0, 1});
        quad.addQuad(a, b, c, d);
        return quad;
    }

    bool near(const std::uint8_t* pixel, int r, int g, int b, int tolerance = 12) {
        return std::abs(pixel[0] - r) <= tolerance && std::abs(pixel[1] - g) <= tolerance &&
               std::abs(pixel[2] - b) <= tolerance;
    }

    // Draws the texture fullscreen and checks each quadrant's colour (sampled away from the borders)
    void checkQuadrants(GpuDevice& device, const Texture2D& texture) {
        constexpr std::uint32_t kSize = 64;
        MeshRenderer renderer(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
        REQUIRE(renderer.valid());
        const GpuMesh quad = device.uploadMesh(fullscreenQuad());
        GpuTexture target = device.createRenderTarget(kSize, kSize);
        CommandBuffer cmd = device.acquireCommandBuffer();
        if (renderer.begin(cmd, target.get(), kSize, kSize, {0, 0, 0, 1})) {
            renderer.setCamera(glm::mat4(1.0f));
            renderer.draw(quad, glm::mat4(1.0f), &texture);
            renderer.end();
        }
        cmd.submitAndWait();
        const mge_test::Image image{kSize, kSize, device.downloadTexture(target, kSize, kSize)};
        CHECK(near(image.pixel(12, 12), 255, 0, 0));     // Top-left
        CHECK(near(image.pixel(52, 12), 0, 255, 0));     // Top-right
        CHECK(near(image.pixel(12, 52), 0, 0, 255));     // Bottom-left
        CHECK(near(image.pixel(52, 52), 255, 255, 255)); // Bottom-right
    }

    Ktx2Image encode(cli::TextureEncoding encoding) {
        cli::TextureCompressOptions options;
        options.encoding = encoding;
        options.fast = true;
        std::string error;
        std::optional<Ktx2Image> image = cli::compressTexture(quadrants(), options, &error);
        REQUIRE_MESSAGE(image, error);
        return *image;
    }

    // The same image stored top row first (KTXorientation "rd"): the engine must flip it itself
    Ktx2Image topDown(const Ktx2Image& bottomUp, cli::TextureEncoding encoding) {
        cli::TextureCompressOptions options;
        options.encoding = encoding;
        options.fast = true;
        options.mips = false;
        const Image flipped = [] {
            const Image src = quadrants();
            Image out(src.width(), src.height());
            for (int y = 0; y < 16; ++y)
                for (int x = 0; x < 16; ++x) out.set(x, 15 - y, src.get(x, y));
            return out;
        }();
        std::optional<Ktx2Image> image = cli::compressTexture(flipped, options, nullptr);
        REQUIRE(image);
        image->yUp = false;
        CHECK(image->format == bottomUp.format);
        return *image;
    }
}

TEST_CASE("Texture2D: BC7 KTX2 keeps its blocks and mip chain on the GPU, right side up") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    const Ktx2Image ktx2 = encode(cli::TextureEncoding::Bc7);
    const std::vector<std::uint8_t> bytes = writeKtx2(ktx2);

    // Through fromMemory, as Texture2D::fromFile / the asset loaders see it
    const Texture2D texture = Texture2D::fromMemory(device, bytes.data(), bytes.size(), true);
    REQUIRE(texture);
    CHECK(texture.width() == 16);
    CHECK(texture.levels() == 5);
    if (device.supportsSampledFormat(SDL_GPU_TEXTUREFORMAT_BC7_RGBA_UNORM))
        CHECK(texture.format() == SDL_GPU_TEXTUREFORMAT_BC7_RGBA_UNORM);
    CHECK(texture.originalPixels().size() == 16u * 16u * 4u); // keepCpuCopy decodes level 0
    checkQuadrants(device, texture);
}

TEST_CASE("Texture2D: fromDecoded uploads pixels and KTX2 files (asynchronous loads)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    DecodedImage image;
    image.width = image.height = 16;
    image.ktx2 = writeKtx2(encode(cli::TextureEncoding::Bc7)); // As decodeImageFile leaves it: no rgba
    const Texture2D compressed = Texture2D::fromDecoded(device, image, {});
    REQUIRE(compressed);
    CHECK(compressed.levels() == 5);
    checkQuadrants(device, compressed);

    image.ktx2.clear();
    image.rgba = quadrants().pixels();
    const Texture2D plain = Texture2D::fromDecoded(device, image, {});
    REQUIRE(plain);
    checkQuadrants(device, plain);
}

TEST_CASE("Texture2D: top-down BC7 and RGBA8 KTX2 are decoded / flipped to the same picture") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    for (cli::TextureEncoding encoding : {cli::TextureEncoding::Bc7, cli::TextureEncoding::Rgba}) {
        const Ktx2Image ktx2 = topDown(encode(encoding), encoding);
        const Texture2D texture = Texture2D::fromKtx2(device, ktx2);
        REQUIRE(texture);
        CHECK(texture.format() == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
        checkQuadrants(device, texture);
    }
}

TEST_CASE("Texture2D: ASTC KTX2 uploads where the GPU samples it and is refused otherwise") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    const Ktx2Image ktx2 = encode(cli::TextureEncoding::Astc);
    const Texture2D texture = Texture2D::fromKtx2(device, ktx2);
    if (!device.supportsSampledFormat(SDL_GPU_TEXTUREFORMAT_ASTC_4x4_UNORM)) {
        CHECK_FALSE(texture);
        return;
    }
    REQUIRE(texture);
    CHECK(texture.format() == SDL_GPU_TEXTUREFORMAT_ASTC_4x4_UNORM);
    checkQuadrants(device, texture);
}

TEST_CASE("decodeKtx2Level: BC7 decodes to RGBA8 with row 0 at the top") {
    const Ktx2Image ktx2 = encode(cli::TextureEncoding::Bc7);
    const std::optional<DecodedImage> level0 = decodeKtx2Level(ktx2, 0);
    REQUIRE(level0);
    CHECK(level0->width == 16);
    const Image source = quadrants();
    int worst = 0;
    for (std::size_t i = 0; i < level0->rgba.size(); ++i)
        worst = std::max(worst, std::abs(int(level0->rgba[i]) - int(source.pixels()[i])));
    CHECK(worst <= 8);
    const std::optional<DecodedImage> last = decodeKtx2Level(ktx2, 4);
    REQUIRE(last);
    CHECK(last->width == 1);
    CHECK_FALSE(decodeKtx2Level(ktx2, 5));
    CHECK_FALSE(decodeKtx2Level(encode(cli::TextureEncoding::Astc), 0)); // No CPU ASTC decoder at runtime
}

TEST_CASE("decodeKtx2Level: a block that isn't BC7 decodes to transparent black, as GPUs do") {
    Ktx2Image ktx2 = encode(cli::TextureEncoding::Bc7);
    std::fill_n(ktx2.levels[0].data.begin(), 16, std::uint8_t(0)); // No mode bit: reserved
    const std::optional<DecodedImage> level = decodeKtx2Level(ktx2, 0);
    REQUIRE(level);
    std::size_t transparent = 0;
    for (std::size_t i = 0; i < level->rgba.size(); i += 4)
        transparent +=
            std::all_of(&level->rgba[i], &level->rgba[i] + 4, [](std::uint8_t c) { return c == 0; });
    CHECK(transparent == 16);
}
#endif

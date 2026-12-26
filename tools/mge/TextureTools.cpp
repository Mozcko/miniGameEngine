#include "TextureTools.h"

#include <mge/core/Json.h>

#include <astcenc.h>
#include <bc7enc.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <mutex>
#include <string_view>

namespace mge::cli {

    namespace {
        std::optional<Ktx2Image> fail(std::string* error, std::string message) {
            if (error) *error = std::move(message);
            return std::nullopt;
        }

        // Rows reversed: KTXorientation "ru" stores the bottom row first
        std::vector<std::uint8_t> flipped(const Image& image) {
            const std::size_t row = std::size_t(image.width()) * 4;
            std::vector<std::uint8_t> out(image.pixels().size());
            for (std::uint32_t y = 0; y < image.height(); ++y)
                std::memcpy(&out[(image.height() - 1 - y) * row], &image.pixels()[y * row], row);
            return out;
        }

        // A 4×4 block of RGBA8 texels, edges clamped
        void gatherBlock(const std::vector<std::uint8_t>& rgba, std::uint32_t width, std::uint32_t height,
                         std::uint32_t bx, std::uint32_t by, std::uint8_t out[64]) {
            for (std::uint32_t y = 0; y < 4; ++y)
                for (std::uint32_t x = 0; x < 4; ++x) {
                    const std::uint32_t sx = std::min(bx * 4 + x, width - 1);
                    const std::uint32_t sy = std::min(by * 4 + y, height - 1);
                    std::memcpy(&out[(y * 4 + x) * 4], &rgba[(std::size_t(sy) * width + sx) * 4], 4);
                }
        }

        std::vector<std::uint8_t> encodeBc7(const std::vector<std::uint8_t>& rgba, std::uint32_t width,
                                            std::uint32_t height, const TextureCompressOptions& options) {
            static std::once_flag initialized;
            std::call_once(initialized, [] { bc7enc_compress_block_init(); });
            bc7enc_compress_block_params params;
            bc7enc_compress_block_params_init(&params);
            if (!options.srgb) bc7enc_compress_block_params_init_linear_weights(&params);
            if (options.fast)
                params.m_max_partitions = 16;
            else
                params.m_uber_level = 1;
            const std::uint32_t blocksX = (width + 3) / 4, blocksY = (height + 3) / 4;
            std::vector<std::uint8_t> out(std::size_t(blocksX) * blocksY * 16);
            std::uint8_t block[64];
            for (std::uint32_t by = 0; by < blocksY; ++by)
                for (std::uint32_t bx = 0; bx < blocksX; ++bx) {
                    gatherBlock(rgba, width, height, bx, by, block);
                    bc7enc_compress_block(&out[(std::size_t(by) * blocksX + bx) * 16], block, &params);
                }
            return out;
        }

        struct AstcContext {
            astcenc_context* context = nullptr;
            ~AstcContext() {
                if (context) astcenc_context_free(context);
            }
        };

        bool initAstc(AstcContext& ctx, bool srgb, float quality, unsigned flags, std::string* error) {
            astcenc_config config{};
            astcenc_error status = astcenc_config_init(srgb ? ASTCENC_PRF_LDR_SRGB : ASTCENC_PRF_LDR, 4, 4, 1,
                                                       quality, flags, &config);
            if (status == ASTCENC_SUCCESS) status = astcenc_context_alloc(&config, 1, &ctx.context, nullptr);
            if (status != ASTCENC_SUCCESS) {
                if (error) *error = std::string("astcenc: ") + astcenc_get_error_string(status);
                return false;
            }
            return true;
        }

        std::optional<std::vector<std::uint8_t>> encodeAstc(AstcContext& ctx, std::vector<std::uint8_t> rgba,
                                                            std::uint32_t width, std::uint32_t height,
                                                            std::string* error) {
            void* slices[1] = {rgba.data()};
            astcenc_image image{width, height, 1, ASTCENC_TYPE_U8, slices};
            const astcenc_swizzle swizzle{ASTCENC_SWZ_R, ASTCENC_SWZ_G, ASTCENC_SWZ_B, ASTCENC_SWZ_A};
            std::vector<std::uint8_t> out(ktx2LevelSize(Ktx2Format::Astc4x4, width, height));
            const astcenc_error status =
                astcenc_compress_image(ctx.context, &image, &swizzle, out.data(), out.size(), 0);
            astcenc_compress_reset(ctx.context);
            if (status != ASTCENC_SUCCESS) {
                if (error) *error = std::string("astcenc: ") + astcenc_get_error_string(status);
                return std::nullopt;
            }
            return out;
        }

        std::optional<std::vector<std::uint8_t>> readFileBytes(const std::filesystem::path& path) {
            std::ifstream in(path, std::ios::binary);
            if (!in) return std::nullopt;
            return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in),
                                             std::istreambuf_iterator<char>());
        }

        bool writeFile(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
            std::ofstream out(path, std::ios::binary);
            out.write(reinterpret_cast<const char*>(bytes.data()),
                      static_cast<std::streamsize>(bytes.size()));
            return static_cast<bool>(out);
        }

        void printHelp() {
            std::cout
                << "Usage: mge texture compress <image.png> [-o <out.ktx2>] [--format bc7|astc|rgba|auto]\n"
                << "                            [--srgb] [--no-mips] [--fast]\n"
                << "       mge texture info <file.ktx2>\n\n"
                << "compress  Encodes a PNG as KTX2: BC7 blocks for desktop GPUs (default, 'auto'), ASTC "
                   "4x4\n"
                << "          for mobile GPUs, or uncompressed RGBA8. Builds a box-filtered mip chain "
                   "unless\n"
                << "          --no-mips. Use --srgb for colour (albedo) maps, not for normal / roughness "
                   "maps.\n"
                << "          The output defaults to the input name with .ktx2.\n"
                << "info      Prints a KTX2 file's format, size and levels as JSON.\n\n"
                << "Texture2D::fromFile loads KTX2 by its content, whatever the extension; GPUs without BC7\n"
                << "get it decoded to RGBA8. ASTC loads only where the GPU samples it.\n"
                << "See also: mge pack --compress-textures.\n";
        }

        int cmdInfo(const std::filesystem::path& path) {
            const std::optional<std::vector<std::uint8_t>> bytes = readFileBytes(path);
            if (!bytes) {
                std::cerr << "Error: can't read " << path.string() << "\n";
                return 1;
            }
            std::string error;
            const std::optional<Ktx2Image> image = parseKtx2(bytes->data(), bytes->size(), &error);
            if (!image) {
                std::cerr << "Error: " << path.string() << ": " << error << "\n";
                return 1;
            }
            std::cout << "{\"format\": \"" << ktx2FormatName(image->format)
                      << "\", \"width\": " << image->width << ", \"height\": " << image->height
                      << ", \"levels\": " << image->levels.size() << ", \"orientation\": \""
                      << (image->yUp ? "ru" : "rd") << "\", \"bytes\": " << bytes->size() << "}\n";
            return 0;
        }
    } // namespace

    std::optional<TextureEncoding> parseTextureEncoding(std::string_view name) {
        if (name == "bc7" || name == "auto") return TextureEncoding::Bc7;
        if (name == "astc") return TextureEncoding::Astc;
        if (name == "rgba" || name == "rgba8") return TextureEncoding::Rgba;
        return std::nullopt;
    }

    namespace {
        // Of `mge font` (#533): not colours but distances, which the engine reads as a PNG
        bool isFontPicture(const std::filesystem::path& png) {
            std::ifstream file(std::filesystem::path(png).replace_extension(".json"), std::ios::binary);
            if (!file) return false;
            const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
            const json::ParseResult parsed = json::parse(text);
            return parsed && (*parsed.value)["atlas"]["distanceRange"].isNumber();
        }
    }

    bool stageCompressedTextures(const std::filesystem::path& source, const std::filesystem::path& staging,
                                 const TextureCompressOptions& options,
                                 const std::vector<std::string>& prefixes, int* compressed,
                                 std::string* error) {
        namespace fs = std::filesystem;
        auto failWith = [&](std::string message) {
            if (error) *error = std::move(message);
            return false;
        };
        std::error_code ec;
        if (!fs::is_directory(source, ec)) return failWith(source.string() + " is not a directory");
        fs::remove_all(staging, ec);
        fs::create_directories(staging, ec);
        if (ec) return failWith("can't create " + staging.string() + ": " + ec.message());
        int count = 0;
        for (auto it = fs::recursive_directory_iterator(source, ec);
             !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            const fs::path relative = fs::relative(it->path(), source, ec);
            const fs::path target = staging / relative;
            if (it->is_directory(ec)) {
                fs::create_directories(target, ec);
                continue;
            }
            std::string ext = it->path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(),
                           [](unsigned char c) { return char(std::tolower(c)); });
            const std::string rel = relative.generic_string();
            const bool selected =
                ext == ".png" &&
                (prefixes.empty() ||
                 std::any_of(prefixes.begin(), prefixes.end(),
                             [&](const std::string& p) { return rel.compare(0, p.size(), p) == 0; })) &&
                !isFontPicture(it->path());
            if (!selected) {
                fs::copy_file(it->path(), target, fs::copy_options::overwrite_existing, ec);
                if (ec) return failWith("can't copy " + rel + ": " + ec.message());
                continue;
            }
            std::string why;
            const std::optional<Image> image = readPng(it->path(), &why);
            if (!image) return failWith(rel + ": " + why);
            const std::optional<Ktx2Image> ktx2 = compressTexture(*image, options, &why);
            if (!ktx2) return failWith(rel + ": " + why);
            if (!writeFile(target, writeKtx2(*ktx2, "mge pack --compress-textures")))
                return failWith("can't write " + target.string());
            ++count;
        }
        if (ec) return failWith("can't read " + source.string() + ": " + ec.message());
        if (compressed) *compressed = count;
        return true;
    }

    std::vector<Image> buildMipChain(const Image& image) {
        std::vector<Image> chain{image};
        while (chain.back().width() > 1 || chain.back().height() > 1) {
            const Image& src = chain.back();
            const std::uint32_t w = std::max(1u, src.width() / 2), h = std::max(1u, src.height() / 2);
            std::vector<std::uint8_t> rgba(std::size_t(w) * h * 4);
            for (std::uint32_t y = 0; y < h; ++y)
                for (std::uint32_t x = 0; x < w; ++x)
                    for (std::uint32_t c = 0; c < 4; ++c) {
                        unsigned sum = 0;
                        for (std::uint32_t dy = 0; dy < 2; ++dy)
                            for (std::uint32_t dx = 0; dx < 2; ++dx) {
                                const std::uint32_t sx = std::min(x * 2 + dx, src.width() - 1);
                                const std::uint32_t sy = std::min(y * 2 + dy, src.height() - 1);
                                sum += src.pixels()[(std::size_t(sy) * src.width() + sx) * 4 + c];
                            }
                        rgba[(std::size_t(y) * w + x) * 4 + c] = static_cast<std::uint8_t>((sum + 2) / 4);
                    }
            chain.push_back(Image::fromPixels(w, h, std::move(rgba)));
        }
        return chain;
    }

    std::optional<Ktx2Image> compressTexture(const Image& image, const TextureCompressOptions& options,
                                             std::string* error) {
        if (image.empty()) return fail(error, "empty image");
        Ktx2Image out;
        out.width = image.width();
        out.height = image.height();
        out.yUp = true;
        switch (options.encoding) {
        case TextureEncoding::Bc7: out.format = options.srgb ? Ktx2Format::Bc7Srgb : Ktx2Format::Bc7; break;
        case TextureEncoding::Astc:
            out.format = options.srgb ? Ktx2Format::Astc4x4Srgb : Ktx2Format::Astc4x4;
            break;
        case TextureEncoding::Rgba:
            out.format = options.srgb ? Ktx2Format::Rgba8Srgb : Ktx2Format::Rgba8;
            break;
        }
        const std::vector<Image> chain = options.mips ? buildMipChain(image) : std::vector<Image>{image};

        AstcContext astc;
        if (options.encoding == TextureEncoding::Astc &&
            !initAstc(astc, options.srgb, options.fast ? ASTCENC_PRE_FAST : ASTCENC_PRE_MEDIUM, 0, error))
            return std::nullopt;

        for (const Image& level : chain) {
            Ktx2Level l;
            l.width = level.width();
            l.height = level.height();
            std::vector<std::uint8_t> rows = flipped(level);
            switch (options.encoding) {
            case TextureEncoding::Bc7: l.data = encodeBc7(rows, l.width, l.height, options); break;
            case TextureEncoding::Rgba: l.data = std::move(rows); break;
            case TextureEncoding::Astc: {
                std::optional<std::vector<std::uint8_t>> blocks =
                    encodeAstc(astc, std::move(rows), l.width, l.height, error);
                if (!blocks) return std::nullopt;
                l.data = std::move(*blocks);
                break;
            }
            }
            out.levels.push_back(std::move(l));
        }
        return out;
    }

    std::optional<std::vector<std::uint8_t>> decodeAstcLevel(const Ktx2Image& image, std::size_t level) {
        if (level >= image.levels.size() ||
            (image.format != Ktx2Format::Astc4x4 && image.format != Ktx2Format::Astc4x4Srgb))
            return std::nullopt;
        AstcContext ctx;
        if (!initAstc(ctx, image.format == Ktx2Format::Astc4x4Srgb, ASTCENC_PRE_FASTEST,
                      ASTCENC_FLG_DECOMPRESS_ONLY, nullptr))
            return std::nullopt;
        const Ktx2Level& l = image.levels[level];
        std::vector<std::uint8_t> rgba(std::size_t(l.width) * l.height * 4);
        void* slices[1] = {rgba.data()};
        astcenc_image out{l.width, l.height, 1, ASTCENC_TYPE_U8, slices};
        const astcenc_swizzle swizzle{ASTCENC_SWZ_R, ASTCENC_SWZ_G, ASTCENC_SWZ_B, ASTCENC_SWZ_A};
        if (astcenc_decompress_image(ctx.context, l.data.data(), l.data.size(), &out, &swizzle, 0) !=
            ASTCENC_SUCCESS)
            return std::nullopt;
        return rgba;
    }

    int cmdTexture(int argc, char* argv[]) {
        if (argc < 1 || std::string_view(argv[0]) == "--help" || std::string_view(argv[0]) == "-h") {
            printHelp();
            return argc < 1 ? 1 : 0;
        }
        const std::string_view sub = argv[0];
        if (sub == "info") {
            if (argc != 2) {
                std::cerr << "Usage: mge texture info <file.ktx2>\n";
                return 1;
            }
            return cmdInfo(argv[1]);
        }
        if (sub != "compress") {
            std::cerr << "Error: unknown texture command '" << sub << "' (compress, info).\n";
            return 1;
        }
        std::filesystem::path input, output;
        TextureCompressOptions options;
        for (int i = 1; i < argc; ++i) {
            const std::string_view arg = argv[i];
            if (arg == "--help" || arg == "-h") {
                printHelp();
                return 0;
            }
            if ((arg == "-o" || arg == "--output") && i + 1 < argc) {
                output = argv[++i];
            } else if (arg == "--format" && i + 1 < argc) {
                const std::optional<TextureEncoding> encoding = parseTextureEncoding(argv[++i]);
                if (!encoding) {
                    std::cerr << "Error: unknown format '" << argv[i] << "' (bc7, astc, rgba, auto).\n";
                    return 1;
                }
                options.encoding = *encoding;
            } else if (arg == "--srgb") {
                options.srgb = true;
            } else if (arg == "--no-mips") {
                options.mips = false;
            } else if (arg == "--fast") {
                options.fast = true;
            } else if (!arg.empty() && arg[0] == '-') {
                std::cerr << "Error: unknown option '" << arg << "'.\n";
                return 1;
            } else if (input.empty()) {
                input = std::filesystem::path(std::string(arg));
            } else {
                std::cerr << "Error: unexpected argument '" << arg << "'.\n";
                return 1;
            }
        }
        if (input.empty()) {
            std::cerr << "Error: no input image.\n";
            return 1;
        }
        if (output.empty()) output = std::filesystem::path(input).replace_extension(".ktx2");
        std::string error;
        const std::optional<Image> image = readPng(input, &error);
        if (!image) {
            std::cerr << "Error: " << input.string() << ": " << error << "\n";
            return 1;
        }
        const std::optional<Ktx2Image> ktx2 = compressTexture(*image, options, &error);
        if (!ktx2) {
            std::cerr << "Error: " << error << "\n";
            return 1;
        }
        const std::vector<std::uint8_t> bytes = writeKtx2(*ktx2, "mge texture compress");
        if (!writeFile(output, bytes)) {
            std::cerr << "Error: can't write " << output.string() << "\n";
            return 1;
        }
        std::cout << "Wrote " << output.string() << " (" << ktx2FormatName(ktx2->format) << ", "
                  << ktx2->width << "x" << ktx2->height << ", " << ktx2->levels.size() << " levels, "
                  << bytes.size() << " bytes)\n";
        return 0;
    }

} // namespace mge::cli

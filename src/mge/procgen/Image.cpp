#include <mge/procgen/Image.h>

#include <mge/procgen/Deflate.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <fstream>
#include <iterator>

namespace mge {

    Image::Image(std::uint32_t width, std::uint32_t height, const glm::vec4& fill)
        : m_width(width), m_height(height), m_pixels(std::size_t(width) * height * 4) {
        this->fill(fill);
    }

    glm::vec4 Image::get(int x, int y) const {
        if (x < 0 || y < 0 || x >= int(m_width) || y >= int(m_height)) return glm::vec4(0.0f);
        const std::uint8_t* p = &m_pixels[(std::size_t(y) * m_width + std::size_t(x)) * 4];
        return glm::vec4(p[0], p[1], p[2], p[3]) / 255.0f;
    }

    void Image::set(int x, int y, const glm::vec4& color) {
        if (x < 0 || y < 0 || x >= int(m_width) || y >= int(m_height)) return;
        std::uint8_t* p = &m_pixels[(std::size_t(y) * m_width + std::size_t(x)) * 4];
        for (int c = 0; c < 4; c++)
            p[c] = static_cast<std::uint8_t>(std::clamp(color[c], 0.0f, 1.0f) * 255.0f + 0.5f);
    }

    void Image::fill(const glm::vec4& color) {
        for (std::uint32_t y = 0; y < m_height; y++)
            for (std::uint32_t x = 0; x < m_width; x++) set(int(x), int(y), color);
    }

    namespace {
        std::uint32_t crc32(const std::uint8_t* data, std::size_t size, std::uint32_t crc = 0xFFFFFFFFu) {
            static const std::array<std::uint32_t, 256> kTable = [] {
                std::array<std::uint32_t, 256> t{};
                for (std::uint32_t n = 0; n < 256; n++) {
                    std::uint32_t c = n;
                    for (int k = 0; k < 8; k++) c = (c & 1u) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
                    t[n] = c;
                }
                return t;
            }();
            for (std::size_t i = 0; i < size; i++) crc = kTable[(crc ^ data[i]) & 0xFFu] ^ (crc >> 8);
            return crc;
        }

        void putU32(std::vector<std::uint8_t>& out, std::uint32_t v) {
            for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<std::uint8_t>(v >> shift));
        }

        void chunk(std::vector<std::uint8_t>& out, const char type[4],
                   const std::vector<std::uint8_t>& payload) {
            putU32(out, static_cast<std::uint32_t>(payload.size()));
            const std::size_t start = out.size();
            out.insert(out.end(), type, type + 4);
            out.insert(out.end(), payload.begin(), payload.end());
            putU32(out, crc32(&out[start], out.size() - start) ^ 0xFFFFFFFFu);
        }
    }

    Image Image::fromPixels(std::uint32_t width, std::uint32_t height, std::vector<std::uint8_t> rgba) {
        Image image;
        if (rgba.size() != std::size_t(width) * height * 4) return image;
        image.m_width = width;
        image.m_height = height;
        image.m_pixels = std::move(rgba);
        return image;
    }

    namespace {
        std::uint8_t paeth(int a, int b, int c) {
            const int p = a + b - c;
            const int pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
            if (pa <= pb && pa <= pc) return std::uint8_t(a);
            return std::uint8_t(pb <= pc ? b : c);
        }

        // Applies (encode) or removes (decode) PNG filter `type` on one row in place. `prior` = the previous
        // row after unfiltering (zeros for the first row); `bpp` = bytes per complete pixel (at least 1)
        void filterRow(int type, const std::uint8_t* row, const std::uint8_t* prior, std::uint8_t* out,
                       std::size_t length, std::size_t bpp, bool decode) {
            for (std::size_t i = 0; i < length; i++) {
                const int a = i >= bpp ? (decode ? out[i - bpp] : row[i - bpp]) : 0;
                const int b = prior[i];
                const int c = i >= bpp ? prior[i - bpp] : 0;
                int predictor = 0;
                switch (type) {
                case 1: predictor = a; break;
                case 2: predictor = b; break;
                case 3: predictor = (a + b) / 2; break;
                case 4: predictor = paeth(a, b, c); break;
                default: break;
                }
                out[i] = static_cast<std::uint8_t>(decode ? row[i] + predictor : row[i] - predictor);
            }
        }

        std::uint32_t readU32(const std::uint8_t* p) {
            return (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) | (std::uint32_t(p[2]) << 8) |
                   std::uint32_t(p[3]);
        }

        std::optional<Image> fail(std::string* error, const char* reason) {
            if (error) *error = reason;
            return std::nullopt;
        }
    }

    std::vector<std::uint8_t> encodePng(const Image& image, PngCompression compression) {
        if (image.empty()) return {};
        const std::size_t row = std::size_t(image.width()) * 4;
        std::vector<std::uint8_t> raw;
        raw.reserve((row + 1) * image.height());
        const std::vector<std::uint8_t> zeros(row, 0);
        std::vector<std::uint8_t> candidate(row), best(row);
        for (std::uint32_t y = 0; y < image.height(); y++) {
            const std::uint8_t* current = image.data() + y * row;
            if (compression == PngCompression::Stored) { // Filter "none" keeps the bytes readable
                raw.push_back(0);
                raw.insert(raw.end(), current, current + row);
                continue;
            }
            // Adaptive filtering: the filter with the smallest sum of absolute signed residuals
            const std::uint8_t* prior = y > 0 ? image.data() + (y - 1) * row : zeros.data();
            int bestType = 0;
            std::uint64_t bestScore = ~std::uint64_t(0);
            for (int type = 0; type < 5; type++) {
                filterRow(type, current, prior, candidate.data(), row, 4, false);
                std::uint64_t score = 0;
                for (std::uint8_t v : candidate) score += std::uint64_t(v < 128 ? v : 256 - v);
                if (score < bestScore) {
                    bestScore = score;
                    bestType = type;
                    best.swap(candidate);
                }
            }
            raw.push_back(static_cast<std::uint8_t>(bestType));
            raw.insert(raw.end(), best.begin(), best.end());
        }
        const std::vector<std::uint8_t> zlib =
            deflate::zlibCompress(raw.data(), raw.size(), compression == PngCompression::Deflate);

        std::vector<std::uint8_t> png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
        std::vector<std::uint8_t> header;
        putU32(header, image.width());
        putU32(header, image.height());
        header.insert(header.end(),
                      {8, 6, 0, 0, 0}); // 8-bit, RGBA, deflate, adaptive filtering, non-interlaced
        chunk(png, "IHDR", header);
        chunk(png, "IDAT", zlib);
        chunk(png, "IEND", {});
        return png;
    }

    bool writePng(const Image& image, const std::filesystem::path& path, PngCompression compression) {
        const std::vector<std::uint8_t> png = encodePng(image, compression);
        if (png.empty()) return false;
        std::ofstream file(path, std::ios::binary);
        if (!file) return false;
        file.write(reinterpret_cast<const char*>(png.data()), std::streamsize(png.size()));
        return static_cast<bool>(file);
    }

    std::optional<Image> decodePng(const std::uint8_t* data, std::size_t size, std::string* error) {
        static constexpr std::uint8_t kSignature[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
        if (size < 8 || !std::equal(kSignature, kSignature + 8, data)) return fail(error, "not a PNG file");
        std::uint32_t width = 0, height = 0;
        int depth = 0, colorType = -1, interlace = 0;
        std::vector<std::uint8_t> idat, palette, transparency;
        bool ended = false;
        for (std::size_t at = 8; at + 12 <= size && !ended;) {
            const std::uint32_t length = readU32(data + at);
            if (length > size - at - 12) return fail(error, "truncated chunk");
            const std::string type(reinterpret_cast<const char*>(data + at + 4), 4);
            const std::uint8_t* payload = data + at + 8;
            if ((crc32(data + at + 4, length + 4) ^ 0xFFFFFFFFu) != readU32(payload + length))
                return fail(error, "chunk CRC mismatch");
            if (type == "IHDR") {
                if (length != 13) return fail(error, "bad IHDR");
                width = readU32(payload);
                height = readU32(payload + 4);
                depth = payload[8];
                colorType = payload[9];
                interlace = payload[12];
                if (payload[10] != 0 || payload[11] != 0 || interlace > 1)
                    return fail(error, "unsupported compression, filter or interlace method");
            } else if (type == "PLTE") {
                palette.assign(payload, payload + length);
            } else if (type == "tRNS") {
                transparency.assign(payload, payload + length);
            } else if (type == "IDAT") {
                idat.insert(idat.end(), payload, payload + length);
            } else if (type == "IEND") {
                ended = true;
            }
            at += 12 + std::size_t(length);
        }
        if (width == 0 || height == 0 || idat.empty()) return fail(error, "missing IHDR or IDAT");
        if (std::uint64_t(width) * height > (std::uint64_t(1) << 28)) return fail(error, "image too large");
        int channels = 0;
        switch (colorType) {
        case 0: channels = 1; break;
        case 2: channels = 3; break;
        case 3: channels = 1; break;
        case 4: channels = 2; break;
        case 6: channels = 4; break;
        default: return fail(error, "unknown colour type");
        }
        const bool depthOk = depth == 8 || depth == 16 ||
                             ((colorType == 0 || colorType == 3) && (depth == 1 || depth == 2 || depth == 4));
        if (!depthOk || (colorType == 3 && (depth == 16 || palette.empty())))
            return fail(error, "unsupported bit depth");
        const std::size_t bitsPerPixel = std::size_t(channels) * std::size_t(depth);
        const std::size_t bpp = std::max<std::size_t>(1, bitsPerPixel / 8);

        // Adam7 passes (start x, start y, step x, step y); one full pass when not interlaced
        struct Pass {
            std::uint32_t x0, y0, dx, dy;
        };
        static constexpr Pass kAdam7[7] = {{0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8}, {2, 0, 4, 4},
                                           {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2}};
        static constexpr Pass kSingle[1] = {{0, 0, 1, 1}};
        const Pass* passes = interlace ? kAdam7 : kSingle;
        const int passCount = interlace ? 7 : 1;

        std::size_t expected = 0;
        for (int p = 0; p < passCount; p++) {
            const std::uint64_t pw = (width + passes[p].dx - 1 - passes[p].x0) / passes[p].dx;
            const std::uint64_t ph = (height + passes[p].dy - 1 - passes[p].y0) / passes[p].dy;
            if (pw > 0 && ph > 0) expected += std::size_t(ph * (1 + (pw * bitsPerPixel + 7) / 8));
        }
        const std::optional<std::vector<std::uint8_t>> raw =
            deflate::zlibDecompress(idat.data(), idat.size(), expected);
        if (!raw) return fail(error, "corrupt image data");
        if (raw->size() != expected) return fail(error, "image data has the wrong size");

        const int maxValue = (1 << depth) - 1;
        auto sample = [&](const std::uint8_t* row, std::size_t index) -> int {
            if (depth == 8) return row[index];
            if (depth == 16) return (row[index * 2] << 8) | row[index * 2 + 1];
            const std::size_t bit = index * std::size_t(depth);
            return (row[bit / 8] >> (8 - depth - int(bit % 8))) & maxValue;
        };
        auto to8 = [&](int value) { return std::uint8_t(depth == 16 ? value >> 8 : value * 255 / maxValue); };
        auto transparentKey = [&](int index) {
            return transparency.size() >= std::size_t(index * 2 + 2)
                       ? (transparency[std::size_t(index * 2)] << 8) |
                             transparency[std::size_t(index * 2 + 1)]
                       : -1;
        };

        std::vector<std::uint8_t> rgba(std::size_t(width) * height * 4, 0);
        std::size_t offset = 0;
        for (int p = 0; p < passCount; p++) {
            const Pass& pass = passes[p];
            const std::uint32_t pw = (width + pass.dx - 1 - pass.x0) / pass.dx;
            const std::uint32_t ph = (height + pass.dy - 1 - pass.y0) / pass.dy;
            if (pw == 0 || ph == 0) continue;
            const std::size_t rowBytes = (std::size_t(pw) * bitsPerPixel + 7) / 8;
            std::vector<std::uint8_t> prior(rowBytes, 0), current(rowBytes);
            for (std::uint32_t y = 0; y < ph; y++) {
                const int filter = (*raw)[offset];
                if (filter > 4) return fail(error, "unknown row filter");
                filterRow(filter, raw->data() + offset + 1, prior.data(), current.data(), rowBytes, bpp,
                          true);
                offset += rowBytes + 1;
                for (std::uint32_t x = 0; x < pw; x++) {
                    std::uint8_t* out =
                        &rgba[((std::size_t(pass.y0 + y * pass.dy) * width) + pass.x0 + x * pass.dx) * 4];
                    const std::size_t s = std::size_t(x) * std::size_t(channels);
                    if (colorType == 3) {
                        const std::size_t index = std::size_t(sample(current.data(), x));
                        if (index * 3 + 2 >= palette.size()) return fail(error, "palette index out of range");
                        out[0] = palette[index * 3];
                        out[1] = palette[index * 3 + 1];
                        out[2] = palette[index * 3 + 2];
                        out[3] = index < transparency.size() ? transparency[index] : 255;
                    } else if (colorType == 0 || colorType == 4) {
                        const int grey = sample(current.data(), s);
                        out[0] = out[1] = out[2] = to8(grey);
                        out[3] = colorType == 4 ? to8(sample(current.data(), s + 1))
                                                : (grey == transparentKey(0) ? 0 : 255);
                    } else {
                        int rgb[3];
                        for (int c = 0; c < 3; c++) rgb[c] = sample(current.data(), s + std::size_t(c));
                        for (int c = 0; c < 3; c++) out[c] = to8(rgb[c]);
                        if (colorType == 6) {
                            out[3] = to8(sample(current.data(), s + 3));
                        } else {
                            const bool keyed = rgb[0] == transparentKey(0) && rgb[1] == transparentKey(1) &&
                                               rgb[2] == transparentKey(2);
                            out[3] = keyed ? 0 : 255;
                        }
                    }
                }
                prior.swap(current);
            }
        }
        return Image::fromPixels(width, height, std::move(rgba));
    }

    std::optional<Image> readPng(const std::filesystem::path& path, std::string* error) {
        std::ifstream file(path, std::ios::binary);
        if (!file) return fail(error, "cannot open file");
        const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(file)),
                                              std::istreambuf_iterator<char>());
        return decodePng(bytes.data(), bytes.size(), error);
    }
}

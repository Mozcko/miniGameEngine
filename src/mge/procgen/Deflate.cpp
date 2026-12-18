#include <mge/procgen/Deflate.h>

#include <algorithm>
#include <array>

namespace mge::deflate {

    namespace {
        constexpr std::array<std::uint16_t, 29> kLengthBase = {3,  4,  5,  6,   7,   8,   9,   10,  11, 13,
                                                               15, 17, 19, 23,  27,  31,  35,  43,  51, 59,
                                                               67, 83, 99, 115, 131, 163, 195, 227, 258};
        constexpr std::array<std::uint8_t, 29> kLengthExtra = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                                               2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        constexpr std::array<std::uint16_t, 30> kDistBase = {
            1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
            193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        constexpr std::array<std::uint8_t, 30> kDistExtra = {
            0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
        constexpr std::size_t kWindow = 32768;
        constexpr int kMaxBits = 15;

        // ---- Encoder ----------------------------------------------------------------------------------
        class BitWriter {
        public:
            explicit BitWriter(std::vector<std::uint8_t>& out) : m_out(out) {}
            void bits(std::uint32_t value, int count) { // LSB first
                m_buffer |= std::uint64_t(value) << m_count;
                m_count += count;
                while (m_count >= 8) {
                    m_out.push_back(static_cast<std::uint8_t>(m_buffer & 0xFF));
                    m_buffer >>= 8;
                    m_count -= 8;
                }
            }
            void code(std::uint32_t code, int length) { // Huffman codes are sent MSB first
                std::uint32_t reversed = 0;
                for (int i = 0; i < length; i++) reversed |= ((code >> i) & 1u) << (length - 1 - i);
                bits(reversed, length);
            }
            void flush() {
                if (m_count > 0) bits(0, 8 - m_count);
            }

        private:
            std::vector<std::uint8_t>& m_out;
            std::uint64_t m_buffer = 0;
            int m_count = 0;
        };

        void fixedLiteral(BitWriter& w, int symbol) {
            if (symbol < 144)
                w.code(0x30u + std::uint32_t(symbol), 8);
            else if (symbol < 256)
                w.code(0x190u + std::uint32_t(symbol - 144), 9);
            else if (symbol < 280)
                w.code(std::uint32_t(symbol - 256), 7);
            else
                w.code(0xC0u + std::uint32_t(symbol - 280), 8);
        }

        void writeMatch(BitWriter& w, std::size_t length, std::size_t distance) {
            int li = 28;
            while (kLengthBase[std::size_t(li)] > length) li--;
            fixedLiteral(w, 257 + li);
            w.bits(std::uint32_t(length - kLengthBase[std::size_t(li)]), kLengthExtra[std::size_t(li)]);
            int di = 29;
            while (kDistBase[std::size_t(di)] > distance) di--;
            w.code(std::uint32_t(di), 5);
            w.bits(std::uint32_t(distance - kDistBase[std::size_t(di)]), kDistExtra[std::size_t(di)]);
        }

        // ---- Decoder (canonical Huffman tables, as in zlib's puff) -------------------------------------
        struct Huffman {
            std::array<std::uint16_t, kMaxBits + 1> count{};
            std::vector<std::uint16_t> symbol;
        };

        // false if the code is over-subscribed; incomplete codes are allowed (single-distance trees)
        bool buildHuffman(Huffman& h, const std::uint8_t* lengths, int n) {
            h.count.fill(0);
            h.symbol.assign(std::size_t(n), 0);
            for (int i = 0; i < n; i++) h.count[lengths[i]]++;
            if (h.count[0] == n) return true;
            int left = 1;
            for (int len = 1; len <= kMaxBits; len++) {
                left <<= 1;
                left -= h.count[std::size_t(len)];
                if (left < 0) return false;
            }
            std::array<std::uint16_t, kMaxBits + 1> offsets{};
            for (int len = 1; len < kMaxBits; len++)
                offsets[std::size_t(len + 1)] =
                    std::uint16_t(offsets[std::size_t(len)] + h.count[std::size_t(len)]);
            for (int i = 0; i < n; i++)
                if (lengths[i] != 0) h.symbol[offsets[lengths[i]]++] = std::uint16_t(i);
            return true;
        }

        class Inflater {
        public:
            Inflater(const std::uint8_t* data, std::size_t size, std::size_t maxSize)
                : m_data(data), m_size(size), m_maxSize(maxSize) {}

            std::optional<std::vector<std::uint8_t>> run() {
                bool last = false;
                while (!last) {
                    last = bits(1) == 1;
                    const int type = int(bits(2));
                    bool ok = false;
                    if (type == 0)
                        ok = stored();
                    else if (type == 1)
                        ok = fixed();
                    else if (type == 2)
                        ok = dynamic();
                    if (!ok || m_error) return std::nullopt;
                }
                return std::move(m_out);
            }
            std::size_t consumed() const { return m_pos; }

        private:
            std::uint32_t bits(int need) {
                std::uint32_t value = m_bitBuffer;
                while (m_bitCount < need) {
                    if (m_pos >= m_size) {
                        m_error = true;
                        return 0;
                    }
                    value |= std::uint32_t(m_data[m_pos++]) << m_bitCount;
                    m_bitCount += 8;
                }
                m_bitBuffer = value >> need;
                m_bitCount -= need;
                return value & ((1u << need) - 1u);
            }

            int decode(const Huffman& h) {
                int code = 0, first = 0, index = 0;
                for (int len = 1; len <= kMaxBits; len++) {
                    code |= int(bits(1));
                    if (m_error) return -1;
                    const int count = h.count[std::size_t(len)];
                    if (code - count < first) return h.symbol[std::size_t(index + (code - first))];
                    index += count;
                    first += count;
                    first <<= 1;
                    code <<= 1;
                }
                return -1;
            }

            bool stored() {
                m_bitBuffer = 0;
                m_bitCount = 0;
                if (m_pos + 4 > m_size) return false;
                const std::size_t len = m_data[m_pos] | (std::size_t(m_data[m_pos + 1]) << 8);
                const std::size_t nlen = m_data[m_pos + 2] | (std::size_t(m_data[m_pos + 3]) << 8);
                m_pos += 4;
                if (len != (~nlen & 0xFFFF) || m_pos + len > m_size || m_out.size() + len > m_maxSize)
                    return false;
                m_out.insert(m_out.end(), m_data + m_pos, m_data + m_pos + len);
                m_pos += len;
                return true;
            }

            bool codes(const Huffman& lit, const Huffman& dist) {
                for (;;) {
                    const int symbol = decode(lit);
                    if (symbol < 0) return false;
                    if (symbol < 256) {
                        if (m_out.size() >= m_maxSize) return false;
                        m_out.push_back(std::uint8_t(symbol));
                        continue;
                    }
                    if (symbol == 256) return true;
                    const int li = symbol - 257;
                    if (li >= 29) return false;
                    const std::size_t length =
                        kLengthBase[std::size_t(li)] + bits(kLengthExtra[std::size_t(li)]);
                    const int di = decode(dist);
                    if (di < 0 || di >= 30) return false;
                    const std::size_t distance =
                        kDistBase[std::size_t(di)] + bits(kDistExtra[std::size_t(di)]);
                    if (m_error || distance > m_out.size() || m_out.size() + length > m_maxSize) return false;
                    const std::size_t from = m_out.size() - distance;
                    for (std::size_t i = 0; i < length; i++) m_out.push_back(m_out[from + i]);
                }
            }

            bool fixed() {
                static const std::pair<Huffman, Huffman> kTables = [] {
                    std::array<std::uint8_t, 288> lengths{};
                    for (int i = 0; i < 288; i++)
                        lengths[std::size_t(i)] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
                    std::pair<Huffman, Huffman> t;
                    buildHuffman(t.first, lengths.data(), 288);
                    std::array<std::uint8_t, 30> distLengths{};
                    distLengths.fill(5);
                    buildHuffman(t.second, distLengths.data(), 30);
                    return t;
                }();
                return codes(kTables.first, kTables.second);
            }

            bool dynamic() {
                const int nlen = int(bits(5)) + 257;
                const int ndist = int(bits(5)) + 1;
                const int ncode = int(bits(4)) + 4;
                if (m_error || nlen > 286 || ndist > 30) return false;
                static constexpr std::array<std::uint8_t, 19> kOrder = {16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                                                        11, 4,  12, 3, 13, 2, 14, 1, 15};
                std::array<std::uint8_t, 320> lengths{};
                for (int i = 0; i < ncode; i++) lengths[kOrder[std::size_t(i)]] = std::uint8_t(bits(3));
                Huffman lencode;
                if (!buildHuffman(lencode, lengths.data(), 19)) return false;
                int index = 0;
                while (index < nlen + ndist) {
                    int symbol = decode(lencode);
                    if (symbol < 0) return false;
                    if (symbol < 16) {
                        lengths[std::size_t(index++)] = std::uint8_t(symbol);
                        continue;
                    }
                    std::uint8_t value = 0;
                    int repeat = 0;
                    if (symbol == 16) {
                        if (index == 0) return false;
                        value = lengths[std::size_t(index - 1)];
                        repeat = 3 + int(bits(2));
                    } else if (symbol == 17) {
                        repeat = 3 + int(bits(3));
                    } else {
                        repeat = 11 + int(bits(7));
                    }
                    if (index + repeat > nlen + ndist) return false;
                    while (repeat-- > 0) lengths[std::size_t(index++)] = value;
                }
                if (lengths[256] == 0) return false;
                Huffman lit, dist;
                if (!buildHuffman(lit, lengths.data(), nlen)) return false;
                if (!buildHuffman(dist, lengths.data() + nlen, ndist)) return false;
                return codes(lit, dist);
            }

            const std::uint8_t* m_data;
            std::size_t m_size;
            std::size_t m_maxSize;
            std::size_t m_pos = 0;
            std::uint32_t m_bitBuffer = 0;
            int m_bitCount = 0;
            bool m_error = false;
            std::vector<std::uint8_t> m_out;
        };
    } // namespace

    std::vector<std::uint8_t> compress(const std::uint8_t* data, std::size_t size) {
        std::vector<std::uint8_t> out;
        out.reserve(size / 4 + 64);
        BitWriter w(out);
        w.bits(1, 1); // A single final block
        w.bits(1, 2); // with the fixed Huffman code
        constexpr std::size_t kHashSize = 1u << 15;
        constexpr int kMaxChain = 64;
        constexpr std::size_t kMaxMatch = 258;
        std::vector<std::int32_t> head(kHashSize, -1);
        std::vector<std::int32_t> prev(kWindow, -1);
        auto hashAt = [&](std::size_t i) {
            const std::uint32_t v = std::uint32_t(data[i]) | (std::uint32_t(data[i + 1]) << 8) |
                                    (std::uint32_t(data[i + 2]) << 16);
            return (v * 2654435761u) >> 17;
        };
        auto insert = [&](std::size_t i) {
            if (i + 2 >= size) return;
            const std::uint32_t h = hashAt(i);
            prev[i % kWindow] = head[h];
            head[h] = std::int32_t(i);
        };
        std::size_t i = 0;
        while (i < size) {
            std::size_t bestLength = 0, bestDistance = 0;
            if (i + 2 < size) {
                std::int32_t candidate = head[hashAt(i)];
                const std::size_t limit = std::min(kMaxMatch, size - i);
                for (int chain = 0; candidate >= 0 && chain < kMaxChain; chain++) {
                    const std::size_t c = std::size_t(candidate);
                    if (i - c > kWindow - 1) break;
                    std::size_t length = 0;
                    while (length < limit && data[c + length] == data[i + length]) length++;
                    if (length > bestLength) {
                        bestLength = length;
                        bestDistance = i - c;
                        if (length == limit) break;
                    }
                    const std::int32_t next = prev[c % kWindow];
                    if (next >= candidate) break; // Overwritten slot (older than the window)
                    candidate = next;
                }
            }
            if (bestLength >= 3) {
                writeMatch(w, bestLength, bestDistance);
                for (std::size_t k = 0; k < bestLength; k++) insert(i + k);
                i += bestLength;
            } else {
                fixedLiteral(w, data[i]);
                insert(i);
                i++;
            }
        }
        fixedLiteral(w, 256);
        w.flush();
        return out;
    }

    std::optional<std::vector<std::uint8_t>> decompress(const std::uint8_t* data, std::size_t size,
                                                        std::size_t maxSize) {
        return Inflater(data, size, maxSize).run();
    }

    std::uint32_t adler32(const std::uint8_t* data, std::size_t size) {
        std::uint32_t a = 1, b = 0;
        for (std::size_t i = 0; i < size; i++) {
            a = (a + data[i]) % 65521;
            b = (b + a) % 65521;
        }
        return (b << 16) | a;
    }

    std::vector<std::uint8_t> zlibCompress(const std::uint8_t* data, std::size_t size, bool compressed) {
        std::vector<std::uint8_t> out = {0x78, 0x01};
        if (compressed) {
            const std::vector<std::uint8_t> body = compress(data, size);
            out.insert(out.end(), body.begin(), body.end());
        } else { // Stored blocks of up to 65535 bytes
            for (std::size_t offset = 0; offset < size || offset == 0;) {
                const std::size_t length = std::min<std::size_t>(65535, size - offset);
                const bool last = offset + length >= size;
                out.push_back(last ? 1 : 0);
                out.push_back(static_cast<std::uint8_t>(length & 0xFF));
                out.push_back(static_cast<std::uint8_t>(length >> 8));
                out.push_back(static_cast<std::uint8_t>(~length & 0xFF));
                out.push_back(static_cast<std::uint8_t>((~length >> 8) & 0xFF));
                out.insert(out.end(), data + offset, data + offset + length);
                offset += length;
                if (last) break;
            }
        }
        const std::uint32_t adler = adler32(data, size);
        for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<std::uint8_t>(adler >> shift));
        return out;
    }

    std::optional<std::vector<std::uint8_t>> zlibDecompress(const std::uint8_t* data, std::size_t size,
                                                            std::size_t maxSize) {
        if (size < 6 || (data[0] & 0x0F) != 8 || ((data[0] << 8) | data[1]) % 31 != 0 || (data[1] & 0x20))
            return std::nullopt;
        Inflater inflater(data + 2, size - 2, maxSize);
        std::optional<std::vector<std::uint8_t>> out = inflater.run();
        if (!out) return std::nullopt;
        const std::size_t end = 2 + inflater.consumed();
        if (end + 4 > size) return std::nullopt;
        const std::uint32_t expected = (std::uint32_t(data[end]) << 24) |
                                       (std::uint32_t(data[end + 1]) << 16) |
                                       (std::uint32_t(data[end + 2]) << 8) | std::uint32_t(data[end + 3]);
        if (adler32(out->data(), out->size()) != expected) return std::nullopt;
        return out;
    }

} // namespace mge::deflate

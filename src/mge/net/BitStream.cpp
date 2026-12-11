#include <mge/net/BitStream.h>

#include <mge/core/Log.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace mge::net {

    void BitWriter::writeBits(std::uint32_t value, int bits) {
        MGE_ASSERT(bits >= 1 && bits <= 32);
        if (bits < 1 || bits > 32) return;
        // Mask off anything above the requested width.
        if (bits < 32) value &= (1u << bits) - 1u;
        for (int i = 0; i < bits; ++i) {
            const std::size_t bit = m_bitCount++;
            if (bit % 8 == 0) m_bytes.push_back(0);
            if ((value >> i) & 1u) m_bytes.back() |= static_cast<std::uint8_t>(1u << (bit % 8));
        }
    }

    void BitWriter::writeFloat(float value) {
        std::uint32_t bits = 0;
        static_assert(sizeof(bits) == sizeof(value), "float must be 32 bits");
        std::memcpy(&bits, &value, sizeof(bits));
        writeBits(bits, 32);
    }

    void BitWriter::writeQuantized(float value, float min, float max, int bits) {
        MGE_ASSERT(bits >= 1 && bits <= 32);
        MGE_ASSERT(max > min);
        if (bits < 1 || bits > 32 || max <= min) return;
        const float clamped = std::clamp(value, min, max);
        const std::uint64_t levels = (1ull << bits) - 1ull;
        const double fraction = static_cast<double>(clamped - min) / static_cast<double>(max - min);
        const auto quantized =
            static_cast<std::uint32_t>(std::llround(fraction * static_cast<double>(levels)));
        writeBits(quantized, bits);
    }

    void BitWriter::writeQuat(const glm::quat& quat) {
        const glm::quat q = glm::normalize(quat);
        const float components[4] = {q.x, q.y, q.z, q.w};
        int largest = 0;
        for (int i = 1; i < 4; ++i) {
            if (std::fabs(components[i]) > std::fabs(components[largest])) largest = i;
        }
        // A quaternion and its negation are the same rotation: flip the sign so the
        // largest component is positive, and the reader rebuilds it as +sqrt(...).
        const float sign = components[largest] < 0.0f ? -1.0f : 1.0f;
        writeBits(static_cast<std::uint32_t>(largest), 2);
        for (int i = 0; i < 4; ++i) {
            if (i == largest) continue;
            writeQuantized(sign * components[i], -1.0f, 1.0f, 10);
        }
    }

    std::uint32_t BitReader::readBits(int bits) {
        MGE_ASSERT(bits >= 1 && bits <= 32);
        if (bits < 1 || bits > 32) return 0;
        if (m_error || m_bitPos + static_cast<std::size_t>(bits) > m_size * 8) {
            m_error = true;
            return 0;
        }
        std::uint32_t value = 0;
        for (int i = 0; i < bits; ++i) {
            const std::size_t bit = m_bitPos++;
            if ((m_data[bit / 8] >> (bit % 8)) & 1u) value |= 1u << i;
        }
        return value;
    }

    float BitReader::readFloat() {
        const std::uint32_t bits = readBits(32);
        float value = 0.0f;
        std::memcpy(&value, &bits, sizeof(value));
        return value;
    }

    float BitReader::readQuantized(float min, float max, int bits) {
        MGE_ASSERT(bits >= 1 && bits <= 32);
        MGE_ASSERT(max > min);
        if (bits < 1 || bits > 32 || max <= min) return min;
        const std::uint64_t levels = (1ull << bits) - 1ull;
        const std::uint32_t quantized = readBits(bits);
        const double fraction = static_cast<double>(quantized) / static_cast<double>(levels);
        return static_cast<float>(static_cast<double>(min) + fraction * static_cast<double>(max - min));
    }

    glm::quat BitReader::readQuat() {
        const int largest = static_cast<int>(readBits(2));
        float components[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float sumSquares = 0.0f;
        for (int i = 0; i < 4; ++i) {
            if (i == largest) continue;
            components[i] = readQuantized(-1.0f, 1.0f, 10);
            sumSquares += components[i] * components[i];
        }
        // Quantization can push the three stored components a hair past unit length.
        components[largest] = std::sqrt(std::max(0.0f, 1.0f - sumSquares));
        return glm::quat(components[3], components[0], components[1], components[2]);
    }

} // namespace mge::net

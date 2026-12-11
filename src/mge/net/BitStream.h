#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

// Bit packing and quantization helpers for network snapshots (#353, part of #340).
// Compact snapshots (#375) send components as bits instead of binary JSON: a bit
// writer/reader, quantized floats and "smallest three" quaternions.
//
//     BitWriter writer;
//     writer.writeQuantized(position.x, -100.0f, 100.0f, 16);
//     writer.writeQuat(rotation);
//     socket.send(writer.bytes());
//
//     BitReader reader(bytes);
//     const float x = reader.readQuantized(-100.0f, 100.0f, 16);
//     const glm::quat rotation = reader.readQuat();
//     if (reader.error()) { /* truncated or corrupt snapshot: drop it */ }
//
// Bits are packed LSB-first: the first bit written lands in bit 0 of byte 0.
// A reader never reads out of bounds: reading past the end sets the error flag
// and returns 0, so a truncated snapshot is detected instead of crashing.
namespace mge::net {

    class BitWriter {
    public:
        // Writes the low `bits` bits of `value` (1..32). Bits above `bits` are ignored.
        void writeBits(std::uint32_t value, int bits);
        void writeBool(bool value) { writeBits(value ? 1u : 0u, 1); }
        // Raw IEEE-754 bits, 32 bits.
        void writeFloat(float value);
        // `value` clamped to [min, max], mapped to `bits` bits. The round-trip error
        // is at most half a quantization step, (max - min) / (2^bits - 1) / 2.
        void writeQuantized(float value, float min, float max, int bits);
        // Smallest three: 2 bits for the index of the largest component + 3 x 10 bits
        // for the rest (each in [-1, 1]). The largest component is always stored
        // positive (a quaternion and its negation are the same rotation) and rebuilt
        // from the unit-length constraint. 32 bits total.
        void writeQuat(const glm::quat& quat);

        const std::vector<std::uint8_t>& bytes() const { return m_bytes; }
        std::size_t bitCount() const { return m_bitCount; }

    private:
        std::vector<std::uint8_t> m_bytes;
        std::size_t m_bitCount = 0;
    };

    class BitReader {
    public:
        BitReader(const std::uint8_t* data, std::size_t size) : m_data(data), m_size(size) {}
        explicit BitReader(const std::vector<std::uint8_t>& bytes) : BitReader(bytes.data(), bytes.size()) {}

        // Reads `bits` bits (1..32). Reading past the end sets the error flag and
        // returns 0; it never reads out of bounds.
        std::uint32_t readBits(int bits);
        bool readBool() { return readBits(1) != 0; }
        float readFloat();
        float readQuantized(float min, float max, int bits);
        glm::quat readQuat();

        // True once any read ran past the end of the buffer.
        bool error() const { return m_error; }
        std::size_t bitsRemaining() const { return m_size * 8 - m_bitPos; }

    private:
        const std::uint8_t* m_data;
        std::size_t m_size;
        std::size_t m_bitPos = 0;
        bool m_error = false;
    };

} // namespace mge::net

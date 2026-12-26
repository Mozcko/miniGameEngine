#pragma once

#include <mge/synth/AudioStream.h>
#include <mge/synth/Sample.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace mge {

    // Decodes a whole Ogg Vorbis file in memory into a float32 Sample at `targetSampleRate` (#235), converted
    // the same way as AudioModule::loadWav (mono stays mono, more than 2 channels are mixed down to stereo).
    // For sound effects: the whole file is decoded at once (music streaming is #218).
    // Returns std::nullopt (and logs) for data that is not valid Ogg Vorbis.
    std::optional<Sample> decodeOgg(const std::uint8_t* data, std::size_t size, int targetSampleRate);

    // Ogg Vorbis decoded a block at a time for AudioStream (#218): the compressed file stays in memory,
    // frames are decoded on the streaming worker and resampled (linear) to `targetSampleRate`; at most 2
    // channels.
    class VorbisStreamDecoder final : public StreamDecoder {
    public:
        // nullptr (and a log) if the data is not valid Ogg Vorbis
        static std::unique_ptr<VorbisStreamDecoder> open(std::vector<std::uint8_t> bytes,
                                                         int targetSampleRate);
        ~VorbisStreamDecoder() override;
        VorbisStreamDecoder(const VorbisStreamDecoder&) = delete;
        VorbisStreamDecoder& operator=(const VorbisStreamDecoder&) = delete;

        int channels() const override { return m_channels; }
        std::size_t read(float* out, std::size_t frames) override;
        bool rewind() override;
        int sourceSampleRate() const { return m_sourceRate; }
        float seconds() const; // How long all of it is

    private:
        VorbisStreamDecoder() = default;
        bool refill(); // Keeps the last source frame, decodes more after it

        std::vector<std::uint8_t> m_bytes;
        void* m_handle = nullptr;
        int m_channels = 0;
        int m_sourceRate = 0;
        double m_step = 1.0;         // Source frames per output frame
        std::vector<float> m_source; // Decoded source frames (interleaved, m_channels)
        std::size_t m_sourceFrames = 0;
        double m_position = 0.0; // In source frames, relative to m_source[0]
        bool m_endOfData = false;
    };

} // namespace mge

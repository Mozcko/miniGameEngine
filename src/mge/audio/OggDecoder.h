#pragma once

#include <mge/synth/Sample.h>

#include <cstddef>
#include <cstdint>
#include <optional>

namespace mge {

    // Decodes a whole Ogg Vorbis file in memory into a float32 Sample at `targetSampleRate` (#235), converted
    // the same way as AudioModule::loadWav (mono stays mono, more than 2 channels are mixed down to stereo).
    // For sound effects: the whole file is decoded at once (music streaming is #218).
    // Returns std::nullopt (and logs) for data that is not valid Ogg Vorbis.
    std::optional<Sample> decodeOgg(const std::uint8_t* data, std::size_t size, int targetSampleRate);

} // namespace mge

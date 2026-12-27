#pragma once

#include <mge/core/anim/LipSync.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// mge lipsync (#542): a recorded voice → the track of visemes that LipSync plays (.visemes.json)
namespace mge::cli {

    // Interleaved, as it was recorded
    struct Recording {
        std::vector<float> samples;
        int channels = 0;
        int sampleRate = 0;
    };

    // WAV (PCM of 8 to 32 bits, or float) or Ogg Vorbis
    std::optional<Recording> readRecording(const std::vector<std::uint8_t>& bytes,
                                           std::string* error = nullptr);

    int cmdLipSync(int argc, char* argv[]);

} // namespace mge::cli

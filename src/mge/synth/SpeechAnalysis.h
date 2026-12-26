#pragma once

#include <mge/core/anim/LipSync.h>

#include <string>
#include <string_view>
#include <vector>

// From a voice to what its mouth does (#542). What `mge lipsync` runs; a game can do it too, on a worker, for
// lines that are recorded or generated while it runs: a minute of voice takes about a tenth of a second.
namespace mge {

    struct SpeechOptions {
        // What is said. With it, the sounds are looked for in their order, and the lips close where they have
        // to; without it, they are guessed from the spectrum alone: open or not, wide or round, hiss, pause
        std::string_view text = {};
        std::string_view language = "en"; // Or "es": how the text is read
    };

    // samples: interleaved, any rate. Empty for silence
    VisemeTrack analyseSpeech(const std::vector<float>& samples, int channels, int sampleRate,
                              const SpeechOptions& options = {});

} // namespace mge

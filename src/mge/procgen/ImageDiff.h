#pragma once

#include <mge/procgen/Image.h>

#include <cstddef>

namespace mge {
    struct ImageDiffOptions {
        int channelTolerance = 2; // Difference in RGBA8 byte values allowed per channel.
        float maxDifferentFraction = 0.0f;
    };

    struct ImageDiffResult {
        bool sameSize = false;
        std::size_t differentPixels = 0;
        float differentFraction = 0.0f;
        int maxChannelDelta = 0;
        double meanAbsoluteError = 0.0; // Mean byte difference across all four channels.
        bool passed = false;
        Image diff;
    };

    // Compare RGBA8 images of equal dimensions. All channels, including alpha, count toward the result.
    ImageDiffResult diffImages(const Image& a, const Image& b, const ImageDiffOptions& options = {});
}

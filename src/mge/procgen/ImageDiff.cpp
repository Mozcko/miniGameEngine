#include <mge/procgen/ImageDiff.h>

#include <algorithm>
#include <cstdlib>

namespace mge {
    ImageDiffResult diffImages(const Image& a, const Image& b, const ImageDiffOptions& options) {
        ImageDiffResult result;
        result.sameSize =
            a.width() == b.width() && a.height() == b.height() && a.pixels().size() == b.pixels().size();
        if (!result.sameSize) return result;

        result.diff = Image(a.width(), a.height());
        if (a.empty()) {
            result.passed = true;
            return result;
        }

        const auto& reference = a.pixels();
        const auto& candidate = b.pixels();
        const int tolerance = std::clamp(options.channelTolerance, 0, 255);
        double totalDelta = 0.0;
        for (std::size_t channel = 0; channel < reference.size(); channel += 4) {
            int pixelDelta = 0;
            for (std::size_t component = 0; component < 4; ++component) {
                const int delta =
                    std::abs(int(reference[channel + component]) - int(candidate[channel + component]));
                totalDelta += delta;
                pixelDelta = std::max(pixelDelta, delta);
            }
            result.maxChannelDelta = std::max(result.maxChannelDelta, pixelDelta);
            const bool changed = pixelDelta > tolerance;
            if (changed) ++result.differentPixels;

            const float gray = 0.35f *
                               (reference[channel] + reference[channel + 1] + reference[channel + 2]) /
                               (3.0f * 255.0f);
            const glm::vec4 color = changed ? glm::vec4(float(pixelDelta) / 255.0f, 0.0f, 0.0f, 1.0f)
                                            : glm::vec4(gray, gray, gray, 1.0f);
            const std::size_t pixel = channel / 4;
            result.diff.set(int(pixel % a.width()), int(pixel / a.width()), color);
        }
        result.differentFraction = float(result.differentPixels) / float(reference.size() / 4);
        result.meanAbsoluteError = totalDelta / double(reference.size());
        result.passed = result.differentFraction <= std::clamp(options.maxDifferentFraction, 0.0f, 1.0f);
        return result;
    }
}

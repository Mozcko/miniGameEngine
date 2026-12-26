#pragma once

#include <mge/procgen/Font.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// mge font (#533): TTF or OTF → the atlas of distances that loadFontAtlas reads (.json + .png)
namespace mge::cli {

    struct FontAtlasOptions {
        float size = 40.0f; // Pixels of an em in the atlas: more keeps finer details
        float range = 6.0f; // Pixels between the distances 0 and 1: more allows wider outlines and shadows
        // Besides ASCII; what the font doesn't have is left out
        std::vector<char32_t> characters;
    };

    // latin1, latin-ext, greek, cyrillic, punctuation, vietnamese; false if there is no such set
    bool addCharacterSet(std::string_view name, std::vector<char32_t>& characters);

    std::optional<Font> makeFontAtlas(const std::vector<std::uint8_t>& ttf, const FontAtlasOptions& options,
                                      std::string* error = nullptr);

    int cmdFont(int argc, char* argv[]);

} // namespace mge::cli

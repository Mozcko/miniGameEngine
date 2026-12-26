#pragma once

#include <mge/procgen/Font.h>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

// Fonts that are sharp at any size (#533): a picture with the distances to the edges of the glyphs, and a
// .json with where they are, made by `mge font MyFont.ttf`. The layout is that of msdf-atlas-gen (types msdf,
// mtsdf and sdf), so its files work, too.
namespace mge {

    // `atlas`: the picture, with the top row first. Distances of the type msdf get theirs in alpha
    std::optional<Font> parseFontAtlas(std::string_view json, Image atlas, std::string* error = nullptr);
    std::string writeFontAtlas(const Font& font);

    // "fonts/inter.json" reads fonts/inter.png, too; relative to the asset root, also in packs. On failure an
    // error is logged and the font is invalid
    Font loadFontAtlas(const std::filesystem::path& path);

} // namespace mge

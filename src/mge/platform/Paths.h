#pragma once

#include <filesystem>
#include <string_view>

namespace mge {

    // Per-user writable folder for saves and settings (#208), created if missing: SDL_GetPrefPath(org, app),
    // e.g.
    // ~/.local/share/<org>/<app>/ on Linux, %APPDATA%\<org>\<app>\ on Windows, ~/Library/Application
    // Support/<app>/ on macOS. MGE_USER_DATA_DIR overrides it (tests, portable installs). Empty if it can't
    // be determined.
    std::filesystem::path userDataPath(std::string_view organization, std::string_view application);

} // namespace mge

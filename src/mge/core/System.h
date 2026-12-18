#pragma once

#include <cstdint>

namespace mge {

    // The process's soft limit of open files, before and after raiseOpenFileLimit (0 where there is none)
    struct OpenFileLimit {
        std::uint64_t before = 0;
        std::uint64_t after = 0;
    };

    // Raises the soft limit of open files to the hard limit (capped at OPEN_MAX on macOS). Some GPU drivers
    // keep a file descriptor per memory allocation (NVIDIA on Linux), so a game with a few hundred models
    // passes the usual default of 1024. Application::run calls it before the modules start; a no-op on
    // Windows.
    OpenFileLimit raiseOpenFileLimit();

} // namespace mge

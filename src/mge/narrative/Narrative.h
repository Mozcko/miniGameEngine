#pragma once

// mge_narrative (#405, ADR 0014): headless toolkit for 3D narrative and investigative games – framed room
// cameras, shot direction, hotspots and inspection, clue journals, stealth and chapter saves. Opt-in: nothing
// else in the engine depends on it. C++ only (exempt from the C API / binding parity of M14).

namespace mge::narrative {

    // Version of the module's JSON data formats (shots, chapters, saves, traces); bumped on breaking changes
    inline constexpr int kDataFormatVersion = 1;

    // "mge_narrative": lets tests and tools check that the module is linked
    const char* moduleName();

} // namespace mge::narrative

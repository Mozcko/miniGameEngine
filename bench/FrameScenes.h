#pragma once

#include "Bench.h"

namespace mge::bench {

    // Whole frames of small games (#493): an Application without a window, on a ManualClock, so every run
    // simulates the same thing. Each scene gives one row for the frame and one for each phase, system and
    // profiler scope in it.
    void registerFrameBenchmarks(BenchRunner& runner);

} // namespace mge::bench

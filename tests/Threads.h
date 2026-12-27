#pragma once

#include <mge/core/Jobs.h>

#include <doctest/doctest.h>

namespace mge::test {

    // TEST_CASE("name" * mge::test::needsThreads()): for tests of what several threads do at the same time.
    // Skipped in WebAssembly without them (#386), where they would wait for ever.
    inline doctest::skip needsThreads() {
        return doctest::skip(!JobSystem::kHasThreads);
    }
}

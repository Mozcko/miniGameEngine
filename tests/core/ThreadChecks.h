#pragma once

#include <chrono>
#include <thread>

#if defined(__linux__)
#include <sys/resource.h>
#endif

// Helpers for tests with several threads (#495)
namespace mge::test {

    // False if it takes too long, so that a mistake fails a test instead of hanging it
    template <typename Done> bool waitUntil(const Done& done) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while (!done()) {
            if (std::chrono::steady_clock::now() > end) return false;
            std::this_thread::yield();
        }
        return true;
    }

    inline void keepBusy(std::chrono::microseconds time) {
        const auto end = std::chrono::steady_clock::now() + time;
        while (std::chrono::steady_clock::now() < end) {}
    }

    // How many times the threads of this program have gone to sleep, for tests of what shouldn't wake them
    // up. Always 0 where the system isn't Linux.
    inline long timesAsleep() {
#if defined(__linux__)
        rusage usage{};
        getrusage(RUSAGE_SELF, &usage);
        return usage.ru_nvcsw;
#else
        return 0;
#endif
    }
}

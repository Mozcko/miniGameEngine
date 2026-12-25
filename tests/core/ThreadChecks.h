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

    // How many times the threads of this program have gone to sleep, and how long all of them have been
    // running: for what shouldn't wake them up, or keep them awake. Both are 0 if the system isn't Linux.
    struct ThreadUse {
        long sleeps = 0;
        std::chrono::microseconds running{0};
    };
    inline ThreadUse threadUse() {
#if defined(__linux__)
        rusage usage{};
        getrusage(RUSAGE_SELF, &usage);
        return {usage.ru_nvcsw,
                std::chrono::seconds(usage.ru_utime.tv_sec + usage.ru_stime.tv_sec) +
                    std::chrono::microseconds(usage.ru_utime.tv_usec + usage.ru_stime.tv_usec)};
#else
        return {};
#endif
    }

    // Runs fn while the workers of a JobSystem sleep, and returns how many of them it has woken up: they go
    // to sleep again afterwards. More if the threads wait for each other.
    template <typename F> long workersWokenBy(const F& fn) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        const long before = threadUse().sleeps;
        fn();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        return threadUse().sleeps - before - 1; // Without this thread
    }
}

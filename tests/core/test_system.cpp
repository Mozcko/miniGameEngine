#include <doctest/doctest.h>

#include <mge/core/System.h>

#if (defined(__unix__) || defined(__APPLE__)) && !defined(__EMSCRIPTEN__)
#include <sys/resource.h>

TEST_CASE("raiseOpenFileLimit lifts the soft limit to the hard one") {
    rlimit original{};
    REQUIRE(getrlimit(RLIMIT_NOFILE, &original) == 0);
    if (original.rlim_max != RLIM_INFINITY && original.rlim_max <= 64) return; // Nothing to raise here

    rlimit low = original;
    low.rlim_cur = 64;
    REQUIRE(setrlimit(RLIMIT_NOFILE, &low) == 0);

    const mge::OpenFileLimit limit = mge::raiseOpenFileLimit();
    CHECK(limit.before == 64);
    CHECK(limit.after > 64);
    rlimit now{};
    REQUIRE(getrlimit(RLIMIT_NOFILE, &now) == 0);
    CHECK(static_cast<std::uint64_t>(now.rlim_cur) == limit.after);

    // Already raised: nothing changes
    const mge::OpenFileLimit again = mge::raiseOpenFileLimit();
    CHECK(again.before == again.after);

    setrlimit(RLIMIT_NOFILE, &original);
}
#else
TEST_CASE("raiseOpenFileLimit is a no-op without POSIX limits") {
    const mge::OpenFileLimit limit = mge::raiseOpenFileLimit();
    CHECK(limit.before == limit.after);
}
#endif

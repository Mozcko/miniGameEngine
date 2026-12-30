#include <doctest/doctest.h>
#include <mge/Version.h>

#include <string_view>

TEST_CASE("version: version macros and constants match") {
    CHECK(MGE_VERSION_MAJOR == 2);
    CHECK(MGE_VERSION_MINOR == 1);
    CHECK(MGE_VERSION_PATCH == 1);

    CHECK(mge::kVersion.major == 2);
    CHECK(mge::kVersion.minor == 1);
    CHECK(mge::kVersion.patch == 1);

    CHECK(std::string_view(MGE_VERSION_STRING) == "2.1.1");
    CHECK(std::string_view(mge::kVersionString) == "2.1.1");
}

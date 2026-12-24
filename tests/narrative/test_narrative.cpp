#include <doctest/doctest.h>

#include <mge/narrative/Narrative.h>

#include <cstring>

TEST_CASE("mge_narrative links headless and reports its data format (#406)") {
    CHECK(std::strcmp(mge::narrative::moduleName(), "mge_narrative") == 0);
    CHECK(mge::narrative::kDataFormatVersion >= 1);
}

// Entry point for unit tests
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <cstdio>
#include <cstring>

int main(int argc, char** argv) {
    // CTest keeps the names in a CMake list: a ";" splits one into filters that match nothing, and "pass"
    for (const doctest::detail::TestCase& test : doctest::detail::getRegisteredTests()) {
        if (std::strchr(test.m_name, ';')) {
            std::fprintf(stderr, "%s:%u: test names can't have a ';': \"%s\"\n", test.m_file.c_str(),
                         test.m_line, test.m_name);
            return 1;
        }
    }
    return doctest::Context(argc, argv).run();
}

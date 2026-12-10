// userDataPath (#208): MGE_USER_DATA_DIR overrides SDL_GetPrefPath and the folder is created
#include <doctest/doctest.h>
#include <mge/platform/Paths.h>

#include <cstdlib>
#include <filesystem>

TEST_CASE("userDataPath: the override is created and returned; SDL gives a writable folder otherwise") {
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() / "mge_user_data_test" / "nested";
    std::filesystem::remove_all(dir.parent_path());
#ifdef _WIN32
    _putenv_s("MGE_USER_DATA_DIR", dir.string().c_str());
#else
    setenv("MGE_USER_DATA_DIR", dir.c_str(), 1);
#endif
    CHECK(mge::userDataPath("miniGameEngine", "tests") == dir);
    CHECK(std::filesystem::is_directory(dir));
#ifdef _WIN32
    _putenv_s("MGE_USER_DATA_DIR", "");
#else
    unsetenv("MGE_USER_DATA_DIR");
#endif
    const std::filesystem::path pref = mge::userDataPath("miniGameEngine", "tests");
    if (!pref.empty()) CHECK(std::filesystem::is_directory(pref));
    std::filesystem::remove_all(dir.parent_path());
}

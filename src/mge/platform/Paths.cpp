#include <mge/platform/Paths.h>

#include <mge/core/Log.h>

#include <SDL3/SDL.h>

#include <cstdlib>
#include <string>
#include <system_error>

namespace mge {

    std::filesystem::path userDataPath(std::string_view organization, std::string_view application) {
        if (const char* env = std::getenv("MGE_USER_DATA_DIR"); env && *env) {
            std::error_code error;
            std::filesystem::create_directories(env, error);
            return std::filesystem::path(env);
        }
        const std::string org(organization);
        const std::string app(application);
        char* path = SDL_GetPrefPath(org.c_str(), app.c_str());
        if (!path) {
            MGE_LOG_ERROR("Platform", "No user data folder: ", SDL_GetError());
            return {};
        }
        std::filesystem::path result = std::filesystem::u8path(path);
        SDL_free(path);
        return result;
    }

} // namespace mge

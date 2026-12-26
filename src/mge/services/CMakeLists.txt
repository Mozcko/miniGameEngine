# What a store gives a game (#538), headless: achievements, statistics, leaderboards, cloud files. Local files, and
# Steam with the SDK of Steamworks, which isn't part of the engine: -DMGE_STEAMWORKS_SDK=<folder of the SDK>
add_library(mge_services STATIC
    LocalServices.cpp
    PlatformServices.h PlatformServices.cpp
)
add_library(mge::services ALIAS mge_services)
set_target_properties(mge_services PROPERTIES EXPORT_NAME services)
target_include_directories(mge_services PUBLIC
    $<BUILD_INTERFACE:${miniGameEngine_SOURCE_DIR}/src>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(mge_services PUBLIC mge_core)
mge_set_warnings(mge_services)

if(MGE_STEAMWORKS_SDK)
    if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(steam_link "win64/steam_api64.lib")
        set(steam_runtime "win64/steam_api64.dll")
    elseif(WIN32)
        set(steam_link "steam_api.lib")
        set(steam_runtime "steam_api.dll")
    elseif(APPLE)
        set(steam_link "osx/libsteam_api.dylib")
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
        set(steam_link "linuxarm64/libsteam_api.so")
    else()
        set(steam_link "linux64/libsteam_api.so")
    endif()
    if(NOT steam_runtime)
        set(steam_runtime "${steam_link}")
    endif()
    file(REAL_PATH "${MGE_STEAMWORKS_SDK}" steam_sdk BASE_DIRECTORY "${CMAKE_SOURCE_DIR}")
    foreach(steam_file "public/steam/steam_api.h" "redistributable_bin/${steam_link}")
        if(NOT EXISTS "${steam_sdk}/${steam_file}")
            message(FATAL_ERROR "MGE_STEAMWORKS_SDK: there is no ${steam_sdk}/${steam_file}")
        endif()
    endforeach()
    target_sources(mge_services PRIVATE SteamServices.cpp)
    target_include_directories(mge_services SYSTEM PRIVATE "${steam_sdk}/public")
    target_link_libraries(mge_services PRIVATE "${steam_sdk}/redistributable_bin/${steam_link}")
    # mge_add_game() copies it next to the games that use the module
    set(MGE_STEAM_RUNTIME "${steam_sdk}/redistributable_bin/${steam_runtime}" CACHE INTERNAL "")
else()
    target_sources(mge_services PRIVATE NoSteam.cpp)
    unset(MGE_STEAM_RUNTIME CACHE)
endif()

# For <mge/mge.h>: targets linking this module see MGE_HAS_SERVICES
target_compile_definitions(mge_services INTERFACE MGE_HAS_SERVICES=1)

mge_install_headers(services
    PlatformServices.h
)

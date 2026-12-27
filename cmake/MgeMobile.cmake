# Android and iOS (#387, docs/MOBILE.md). Included for every build; does nothing in the others. On Android each game is
# a shared library that SDL's Java code loads, inside of the Gradle project of `mge android`; on iOS, an app.

if(NOT ANDROID AND NOT IOS)
    return()
endif()

foreach(option MGE_BUILD_CLI MGE_BUILD_TESTS MGE_BUILD_BENCHMARKS MGE_BUILD_PYTHON MGE_BUILD_C_SHARED MGE_SHADER_HOT_RELOAD)
    if(${option})
        message(STATUS "Mobile: ${option} turned off")
        set(${option} OFF CACHE BOOL "Not on phones" FORCE)
    endif()
endforeach()
set(MGE_SOURCE_ASSET_FALLBACK OFF CACHE BOOL "The source tree isn't on the phone" FORCE)

if(ANDROID)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON) # Everything ends in a shared library
    # Android 15 has phones with memory pages of 16 KiB: older NDKs align for 4 KiB
    add_link_options(-Wl,-z,max-page-size=16384)
endif()

include("${CMAKE_CURRENT_LIST_DIR}/MgeGlm.cmake")

set(MGE_IOS_PLIST "${CMAKE_CURRENT_LIST_DIR}/ios/Info.plist.in" CACHE INTERNAL "")

# Downloads a file unless it is there already. The server sometimes refuses for a moment, to a CI machine above all:
# tries again, each time after a longer pause
function(mge_download url file sha256)
    foreach(pause 0 2 5 15 30)
        if(EXISTS "${file}")
            file(SHA256 "${file}" found)
            if(found STREQUAL sha256)
                return()
            endif()
        endif()
        execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep ${pause})
        file(DOWNLOAD "${url}" "${file}" STATUS status)
        list(GET status 0 code)
        if(code EQUAL 0)
            file(SHA256 "${file}" found)
            if(found STREQUAL sha256)
                return()
            endif()
            set(status "its SHA-256 is ${found}, not ${sha256}")
        endif()
        file(REMOVE "${file}")
        message(STATUS "Download of ${url} failed: ${status}")
    endforeach()
    message(FATAL_ERROR "Can't download ${url}: ${status}")
endfunction()

# <stb/stb_image.h> and <stb/stb_truetype.h>, for the same reason as GLM
if(NOT MGE_STB_INCLUDE_DIR)
    set(stb_folder "${CMAKE_BINARY_DIR}/_deps/stb")
    set(stb_commit f056911)
    foreach(header
            stb_image.h=594c2fe35d49488b4382dbfaec8f98366defca819d916ac95becf3e75f4200b3
            stb_truetype.h=ecd30b05e0dd4fea3a13c26810dd9e1992dc379049482c393d5a19e6b5090aab)
        string(REPLACE "=" ";" header "${header}")
        list(GET header 0 name)
        list(GET header 1 hash)
        mge_download("https://raw.githubusercontent.com/nothings/stb/${stb_commit}/${name}"
            "${stb_folder}/stb/${name}" ${hash})
    endforeach()
    set(MGE_STB_INCLUDE_DIR "${stb_folder}" CACHE PATH "Folder with stb/stb_image.h" FORCE)
endif()

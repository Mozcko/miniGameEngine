# GLM for builds for another system: their compilers only look for headers in their own folders, so not for the GLM of
# this computer. -DMGE_GLM_INCLUDE_DIR=<folder> uses another one.
if(NOT MGE_GLM_INCLUDE_DIR)
    include(FetchContent)
    FetchContent_Declare(glm
        URL https://github.com/g-truc/glm/archive/refs/tags/1.0.1.tar.gz
        URL_HASH SHA256=9f3174561fd26904b23f0db5e560971cbf9b3cbda0b280f04d5c379d03bf234c
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SOURCE_SUBDIR do-not-configure) # Only headers
    FetchContent_MakeAvailable(glm)
    set(MGE_GLM_INCLUDE_DIR "${glm_SOURCE_DIR}" CACHE PATH "GLM, header-only" FORCE)
endif()

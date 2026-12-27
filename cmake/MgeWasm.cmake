# WebAssembly with Emscripten (#386, ADR 0016, docs/BUILDING.md "WebAssembly"): the headless part of the engine, for
# Node.js and for browsers. Included for every build; does nothing in the others.

if(NOT EMSCRIPTEN)
    return()
endif()

option(MGE_WASM_THREADS "Threads in WebAssembly. A page needs the COOP and COEP headers for them; without them, jobs run where they are added" OFF)

foreach(option MGE_BUILD_MODULES MGE_BUILD_CLI MGE_WITH_JOLT MGE_BUILD_PYTHON MGE_BUILD_C_SHARED)
    if(${option})
        message(STATUS "WebAssembly: ${option} turned off (only the headless libraries have a web build)")
        set(${option} OFF CACHE BOOL "Not in WebAssembly" FORCE)
    endif()
endforeach()

# In every file, dependencies too: exceptions and threads change how code is generated
add_compile_options(-fwasm-exceptions)
add_link_options(-fwasm-exceptions
    -sALLOW_MEMORY_GROWTH=1
    -sSTACK_SIZE=1MB # 64 KB by default, too little for a recursive parser
    -sEXIT_RUNTIME=1 # When main() returns, the program has ended: its result is that of the process
    "--pre-js=${CMAKE_CURRENT_LIST_DIR}/wasm/environment.js")
if(MGE_WASM_THREADS)
    add_compile_options(-pthread)
    # Memory that grows makes JavaScript slower when it is shared; the engine hardly runs any
    add_link_options(-pthread -sPROXY_TO_PTHREAD=1 -Wno-pthreads-mem-growth)
endif()

# The compiler only looks for headers in its own folder, so not for the GLM of the computer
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

# For programs that only run in Node.js, such as the tests: the files of the computer instead of some in memory
function(mge_wasm_node_files target)
    get_target_property(type ${target} TYPE)
    if(type STREQUAL "INTERFACE_LIBRARY") # For all that link it
        target_link_options(${target} INTERFACE -sNODERAWFS=1)
    else()
        target_link_options(${target} PRIVATE -sNODERAWFS=1)
    endif()
endfunction()

configure_file("${CMAKE_CURRENT_LIST_DIR}/wasm/run.html" "${CMAKE_BINARY_DIR}/run.html" COPYONLY)

# Faster builds than plain Release, all optional (#504, docs/BUILDING.md "Faster builds"): MGE_LTO, MGE_PGO, MGE_NATIVE.
# mge_set_speed_flags() puts them on the engine's and the games' own targets, not on SDL, glslang or Jolt.

option(MGE_LTO "Link-time optimization of the engine and the games" OFF)
option(MGE_NATIVE "Use every instruction of this machine's CPU: the binaries may not run on others" OFF)
set(MGE_PGO "OFF" CACHE STRING "Profile-guided optimization: OFF, GENERATE (record a profile) or USE (build with it)")
set_property(CACHE MGE_PGO PROPERTY STRINGS OFF GENERATE USE)
# In the build folder, and the same folder for GENERATE and USE: GCC finds each profile by the path of its object file
set(MGE_PGO_DIR "${miniGameEngine_BINARY_DIR}/pgo" CACHE PATH "Folder of the recorded profile")

string(TOUPPER "${MGE_PGO}" MGE_PGO_MODE)
if(NOT MGE_PGO_MODE)
    set(MGE_PGO_MODE OFF)
endif()
if(NOT MGE_PGO_MODE MATCHES "^(OFF|GENERATE|USE)$")
    message(FATAL_ERROR "MGE_PGO=${MGE_PGO}: use OFF, GENERATE or USE")
endif()
if((MGE_PGO_MODE OR MGE_NATIVE) AND (MSVC OR NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang"))
    message(FATAL_ERROR "MGE_PGO and MGE_NATIVE need GCC or Clang")
endif()

set(MGE_SPEED_COMPILE_OPTIONS "")
set(MGE_SPEED_LINK_OPTIONS "")

if(MGE_NATIVE)
    # Without fused multiply-add: it rounds differently, and worlds, physics and replays would not be those of the
    # portable build any more
    list(APPEND MGE_SPEED_COMPILE_OPTIONS -march=native -ffp-contract=off)
endif()

if(MGE_PGO_MODE STREQUAL "GENERATE")
    # Atomic: JobSystem threads count in the same functions
    list(APPEND MGE_SPEED_COMPILE_OPTIONS "-fprofile-generate=${MGE_PGO_DIR}" -fprofile-update=atomic)
    list(APPEND MGE_SPEED_LINK_OPTIONS "-fprofile-generate=${MGE_PGO_DIR}")
elseif(MGE_PGO_MODE STREQUAL "USE")
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        file(GLOB_RECURSE MGE_PGO_FILES "${MGE_PGO_DIR}/*.gcda")
        # What the benchmarks didn't run is optimized as usual, not for size (partial training). And more code counts
        # as hot than by default (99.9 % of what ran, not 99 %): each benchmark is a small part of the whole run
        list(APPEND MGE_SPEED_COMPILE_OPTIONS "-fprofile-use=${MGE_PGO_DIR}" -fprofile-partial-training
            --param=hot-bb-count-ws-permille=999 -Wno-missing-profile)
    else()
        set(MGE_PGO_FILES "${MGE_PGO_DIR}/merged.profdata")
        if(NOT EXISTS "${MGE_PGO_FILES}")
            set(MGE_PGO_FILES "")
        endif()
        list(APPEND MGE_SPEED_COMPILE_OPTIONS "-fprofile-use=${MGE_PGO_DIR}/merged.profdata"
            -Wno-profile-instr-unprofiled -Wno-profile-instr-out-of-date
            -Wno-backend-plugin) # Every program has another main(): those that didn't run go without a profile
    endif()
    if(NOT MGE_PGO_FILES)
        message(FATAL_ERROR "MGE_PGO=USE: no profile in ${MGE_PGO_DIR}. Run scripts/pgo.sh, which records one first")
    endif()
    # In the command line, so that everything is compiled again with a new profile and never half with an old one
    set(MGE_PGO_HASHES "")
    foreach(file IN LISTS MGE_PGO_FILES)
        file(SHA256 "${file}" MGE_PGO_HASH)
        string(APPEND MGE_PGO_HASHES "${MGE_PGO_HASH}")
    endforeach()
    string(SHA256 MGE_PGO_HASH "${MGE_PGO_HASHES}")
    string(SUBSTRING "${MGE_PGO_HASH}" 0 12 MGE_PGO_HASH)
    list(APPEND MGE_SPEED_COMPILE_OPTIONS "-DMGE_PGO_PROFILE=${MGE_PGO_HASH}")
endif()

if(MGE_INSTALL AND (MGE_LTO OR MGE_PGO_MODE OR MGE_NATIVE))
    message(WARNING "MGE_INSTALL with MGE_LTO, MGE_PGO or MGE_NATIVE: the installed libraries only work with this "
        "compiler version, or on this CPU")
endif()

if(MGE_LTO)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT MGE_LTO_SUPPORTED OUTPUT MGE_LTO_ERROR)
    if(NOT MGE_LTO_SUPPORTED)
        message(WARNING "MGE_LTO: this compiler can't, going on without it: ${MGE_LTO_ERROR}")
    endif()
endif()

function(mge_set_speed_flags target)
    target_compile_options(${target} PRIVATE ${MGE_SPEED_COMPILE_OPTIONS})
    # A static library passes them on to whoever links it
    target_link_options(${target} PUBLIC ${MGE_SPEED_LINK_OPTIONS})
    if(MGE_LTO AND MGE_LTO_SUPPORTED)
        set_target_properties(${target} PROPERTIES INTERPROCEDURAL_OPTIMIZATION ON)
    endif()
endfunction()

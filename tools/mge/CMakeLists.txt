# Engine command-line tool (mge CLI)

# meshoptimizer (MIT) for mge mesh optimize / lod (#384): CLI only, never linked into the runtime libraries.
# Local builds without network: -DFETCHCONTENT_SOURCE_DIR_MESHOPTIMIZER=<clone>
include(FetchContent)
set(MESHOPT_INSTALL OFF CACHE BOOL "" FORCE)
set(MESHOPT_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(meshoptimizer
    GIT_REPOSITORY https://github.com/zeux/meshoptimizer.git
    GIT_TAG v1.3
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(meshoptimizer)
# Its headers are third-party: system includes, so warnings and clang-tidy's naming checks skip them
get_target_property(_mge_meshopt_includes meshoptimizer INTERFACE_INCLUDE_DIRECTORIES)
set_target_properties(meshoptimizer PROPERTIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${_mge_meshopt_includes}")

# msdfgen (MIT) for mge font (#533): CLI only, too, and only its core, which needs nothing else.
# Local builds without network: -DFETCHCONTENT_SOURCE_DIR_MSDFGEN=<clone>
set(MSDFGEN_CORE_ONLY ON CACHE BOOL "" FORCE)
set(MSDFGEN_BUILD_STANDALONE OFF CACHE BOOL "" FORCE)
set(MSDFGEN_USE_VCPKG OFF CACHE BOOL "" FORCE)
set(MSDFGEN_USE_SKIA OFF CACHE BOOL "" FORCE)
set(MSDFGEN_INSTALL OFF CACHE BOOL "" FORCE)
set(MSDFGEN_DYNAMIC_RUNTIME ON CACHE BOOL "" FORCE) # MSVC: the same as the engine
FetchContent_Declare(msdfgen
    GIT_REPOSITORY https://github.com/Chlumsky/msdfgen.git
    GIT_TAG v1.13.1
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(msdfgen)
get_target_property(_mge_msdfgen_includes msdfgen-core INTERFACE_INCLUDE_DIRECTORIES)
set_target_properties(msdfgen-core PROPERTIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${_mge_msdfgen_includes}")

add_library(mge_cli_core STATIC
    Process.h Process.cpp
    Colors.h
    Project.h Project.cpp
    Doctor.h Doctor.cpp
    Inspect.h Inspect.cpp
    Android.h Android.cpp
    Crash.h Crash.cpp
    Replay.h Replay.cpp
    Validate.h Validate.cpp
    Snapshot.h Snapshot.cpp
    TextureTools.h TextureTools.cpp
    FontTools.h FontTools.cpp
    LipSyncTools.h LipSyncTools.cpp
    ${miniGameEngine_SOURCE_DIR}/third_party/stb_vorbis/stb_vorbis_impl.c
    ${miniGameEngine_SOURCE_DIR}/third_party/bc7enc/bc7enc.cpp
    MeshTools.h MeshTools.cpp
    Commands.h Commands.cpp
    wizard/WizardModel.h wizard/WizardModel.cpp
    wizard/TerminalView.h wizard/TerminalView.cpp
)

target_include_directories(mge_cli_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${miniGameEngine_SOURCE_DIR}/src
    ${miniGameEngine_BINARY_DIR}/generated/include
)

target_compile_definitions(mge_cli_core PUBLIC
    MGE_SOURCE_TEMPLATES_DIR="${miniGameEngine_SOURCE_DIR}/templates"
    $<$<BOOL:${MSVC}>:_CRT_SECURE_NO_WARNINGS>
)

if(MSVC)
    target_compile_options(mge_cli_core PUBLIC /utf-8)
endif()

target_link_libraries(mge_cli_core PUBLIC mge_core mge_physics mge_gameplay mge_narrative) # validate: components, shots, chapters
target_link_libraries(mge_cli_core PUBLIC mge_core mge_procgen mge_synth)
target_link_libraries(mge_cli_core PRIVATE meshoptimizer msdfgen-core)
target_include_directories(mge_cli_core SYSTEM PRIVATE ${miniGameEngine_SOURCE_DIR}/third_party/stb_truetype)
mge_set_warnings(mge_cli_core)

# mge lipsync reads Ogg Vorbis (#542) with the decoder of mge_audio, which needs SDL
set_source_files_properties(${miniGameEngine_SOURCE_DIR}/third_party/stb_vorbis/stb_vorbis_impl.c PROPERTIES
    COMPILE_OPTIONS "$<IF:$<C_COMPILER_ID:MSVC>,/w,-w>")

# Texture encoders for mge texture compress (#385): vendored bc7enc (BC7) and Arm's astcenc (ASTC 4x4), both
# compiled without the engine's warnings. astcenc is built portable (no SIMD) so one binary runs everywhere.
set_source_files_properties(${miniGameEngine_SOURCE_DIR}/third_party/bc7enc/bc7enc.cpp PROPERTIES
    COMPILE_OPTIONS "$<IF:$<CXX_COMPILER_ID:MSVC>,/w,-w>")
target_include_directories(mge_cli_core SYSTEM PRIVATE ${miniGameEngine_SOURCE_DIR}/third_party/bc7enc)
include(FetchContent)
set(ASTCENC_ISA_NONE ON CACHE BOOL "" FORCE)
set(ASTCENC_CLI OFF CACHE BOOL "" FORCE)
set(ASTCENC_WERROR OFF CACHE BOOL "" FORCE)
set(ASTCENC_UNIVERSAL_BUILD OFF CACHE BOOL "" FORCE)
set(ASTCENC_UNITTEST OFF CACHE BOOL "" FORCE)
FetchContent_Declare(astcenc
    GIT_REPOSITORY https://github.com/ARM-software/astc-encoder.git
    GIT_TAG 5.7.1
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(astcenc)
get_target_property(_mge_astcenc_includes astcenc-none-static INTERFACE_INCLUDE_DIRECTORIES)
if(_mge_astcenc_includes)
    set_target_properties(astcenc-none-static PROPERTIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${_mge_astcenc_includes}")
endif()
target_link_libraries(mge_cli_core PRIVATE astcenc-none-static)

add_executable(mge Main.cpp)
target_link_libraries(mge PRIVATE mge_cli_core)
set_target_properties(mge PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
mge_set_warnings(mge)

if(MGE_INSTALL)
    install(TARGETS mge RUNTIME DESTINATION bin)
endif()

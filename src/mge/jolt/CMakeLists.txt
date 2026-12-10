# Optional full rigid-body dynamics (#222, ADR 0010): Jolt Physics behind an engine API. Headless (no SDL/GPU).
# Enabled with -DMGE_WITH_JOLT=ON; Jolt is fetched and built as a private static library.
include(FetchContent)
set(JOLT_OPTIONS
    USE_ASSERTS=OFF DOUBLE_PRECISION=OFF GENERATE_DEBUG_SYMBOLS=OFF OVERRIDE_CXX_FLAGS=OFF
    CROSS_PLATFORM_DETERMINISTIC=ON INTERPROCEDURAL_OPTIMIZATION=OFF FLOATING_POINT_EXCEPTIONS_ENABLED=OFF
    ENABLE_ALL_WARNINGS=OFF DEBUG_RENDERER_IN_DEBUG_AND_RELEASE=OFF PROFILER_IN_DEBUG_AND_RELEASE=OFF
    ENABLE_OBJECT_STREAM=OFF ENABLE_INSTALL=OFF JPH_BUILD_SHARED_LIBS=OFF
    JPH_USE_DX12=OFF JPH_USE_VK=OFF JPH_USE_MTL=OFF JPH_USE_CPU_COMPUTE=OFF)
foreach(option IN LISTS JOLT_OPTIONS)
    string(REPLACE "=" ";" pair "${option}")
    list(GET pair 0 name)
    list(GET pair 1 value)
    set(${name} ${value} CACHE BOOL "Jolt option (set by mge_jolt)" FORCE)
endforeach()
FetchContent_Declare(JoltPhysics
    GIT_REPOSITORY https://github.com/jrouwe/JoltPhysics.git
    GIT_TAG v5.7.0
    GIT_SHALLOW TRUE
    SOURCE_SUBDIR Build
)
FetchContent_MakeAvailable(JoltPhysics)
if(MGE_PIC)
    set_target_properties(Jolt PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()

add_library(mge_jolt STATIC
    JoltWorld.h JoltWorld.cpp
    JoltBody.h JoltBody.cpp
    Ragdoll.h Ragdoll.cpp
)
add_library(mge::jolt ALIAS mge_jolt)
set_target_properties(mge_jolt PROPERTIES EXPORT_NAME jolt)
target_include_directories(mge_jolt PUBLIC $<BUILD_INTERFACE:${miniGameEngine_SOURCE_DIR}/src>)
target_link_libraries(mge_jolt PUBLIC mge_core mge_procgen PRIVATE Jolt)
mge_set_warnings(mge_jolt)
# Jolt is built without RTTI; the file that subclasses its interfaces must match
if(MSVC)
    set_source_files_properties(JoltWorld.cpp PROPERTIES COMPILE_OPTIONS "/GR-")
else()
    set_source_files_properties(JoltWorld.cpp PROPERTIES COMPILE_OPTIONS "-fno-rtti")
endif()
# For <mge/mge.h>: targets linking this module see MGE_HAS_JOLT
target_compile_definitions(mge_jolt INTERFACE MGE_HAS_JOLT=1)

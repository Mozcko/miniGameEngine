# Optional Lua scripting (#188, ADR 0012): Lua 5.4 embedded in C++ games. Headless (no SDL/GPU); enabled with
# -DMGE_LUA=ON. Lua is fetched from its official GitHub mirror and built as a private static C library.
include(FetchContent)
FetchContent_Declare(lua
    GIT_REPOSITORY https://github.com/lua/lua.git
    GIT_TAG v5.4.7
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(lua) # No CMakeLists upstream: this only downloads
set(MGE_LUA_SOURCES)
foreach(name lapi lcode lctype ldebug ldo ldump lfunc lgc llex lmem lobject lopcodes lparser lstate lstring ltable
             ltm lundump lvm lzio lauxlib lbaselib lcorolib ldblib liolib lmathlib loadlib loslib lstrlib ltablib
             lutf8lib linit)
    list(APPEND MGE_LUA_SOURCES "${lua_SOURCE_DIR}/${name}.c")
endforeach()
add_library(mge_lua_runtime STATIC ${MGE_LUA_SOURCES})
set_target_properties(mge_lua_runtime PROPERTIES LINKER_LANGUAGE C POSITION_INDEPENDENT_CODE ${MGE_PIC})
target_include_directories(mge_lua_runtime SYSTEM PUBLIC $<BUILD_INTERFACE:${lua_SOURCE_DIR}>)
if(UNIX)
    target_compile_definitions(mge_lua_runtime PRIVATE LUA_USE_POSIX)
    target_link_libraries(mge_lua_runtime PRIVATE m)
endif()

add_library(mge_lua STATIC
    LuaScripting.h LuaScripting.cpp
)
add_library(mge::lua ALIAS mge_lua)
set_target_properties(mge_lua PROPERTIES EXPORT_NAME lua)
target_include_directories(mge_lua PUBLIC $<BUILD_INTERFACE:${miniGameEngine_SOURCE_DIR}/src>)
target_link_libraries(mge_lua PUBLIC mge_core PRIVATE mge_lua_runtime)
mge_set_warnings(mge_lua)
# For <mge/mge.h>: targets linking this module see MGE_HAS_LUA
target_compile_definitions(mge_lua INTERFACE MGE_HAS_LUA=1)

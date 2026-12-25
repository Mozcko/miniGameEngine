# Gameplay building blocks (#505), headless: attributes and what changes them. No SDL or GPU.
add_library(mge_gameplay STATIC
    Attributes.h Attributes.cpp
    GameplayReflection.h GameplayReflection.cpp
)
add_library(mge::gameplay ALIAS mge_gameplay)
set_target_properties(mge_gameplay PROPERTIES EXPORT_NAME gameplay)
target_include_directories(mge_gameplay PUBLIC
    $<BUILD_INTERFACE:${miniGameEngine_SOURCE_DIR}/src>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(mge_gameplay PUBLIC mge_core)
mge_set_warnings(mge_gameplay)

# For <mge/mge.h>: targets linking this module see MGE_HAS_GAMEPLAY
target_compile_definitions(mge_gameplay INTERFACE MGE_HAS_GAMEPLAY=1)

mge_install_headers(gameplay
    Attributes.h
    GameplayReflection.h
)

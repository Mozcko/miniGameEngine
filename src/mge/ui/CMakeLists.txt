# Immediate-mode UI (#207, ADR 0008), headless: layout, widgets, focus navigation and a draw list. Drawn by
# mge_graphics (drawUi with Renderer2D); tested without a window.
add_library(mge_ui STATIC
    TextLayout.h TextLayout.cpp
    Ui.h Ui.cpp Glyphs.cpp TouchControls.cpp
    DialogueBox.h DialogueBox.cpp
    Subtitles.h Subtitles.cpp
    TouchGamepad.h TouchGamepad.cpp
)
add_library(mge::ui ALIAS mge_ui)
set_target_properties(mge_ui PROPERTIES EXPORT_NAME ui)
target_include_directories(mge_ui PUBLIC
    $<BUILD_INTERFACE:${miniGameEngine_SOURCE_DIR}/src>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(mge_ui PUBLIC mge_core mge_procgen)
mge_set_warnings(mge_ui)

# For <mge/mge.h>: targets linking this module see MGE_HAS_UI
target_compile_definitions(mge_ui INTERFACE MGE_HAS_UI=1)

mge_install_headers(ui
    DialogueBox.h
    Subtitles.h
    TextLayout.h
    TouchGamepad.h
    Ui.h
)

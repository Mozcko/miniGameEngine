# Video files (#532), headless: MPEG-1 video with MP2 sound, decoded on the job system; the sound goes through
# the mge_synth mixer. VideoTexture.h puts it on the GPU for those that link mge_graphics, too.
add_library(mge_video STATIC
    VideoDecoder.h VideoDecoder.cpp
    VideoPlayer.h VideoPlayer.cpp
    VideoTexture.h # Only for those that link mge_graphics, too
    ${miniGameEngine_SOURCE_DIR}/third_party/pl_mpeg/pl_mpeg_impl.c
)
# Vendored third-party code: compiled without the engine's warnings (it is not ours to fix)
set_source_files_properties(${miniGameEngine_SOURCE_DIR}/third_party/pl_mpeg/pl_mpeg_impl.c PROPERTIES
    COMPILE_OPTIONS "$<IF:$<C_COMPILER_ID:MSVC>,/w,-w>")
add_library(mge::video ALIAS mge_video)
set_target_properties(mge_video PROPERTIES EXPORT_NAME video)
target_include_directories(mge_video PUBLIC
    $<BUILD_INTERFACE:${miniGameEngine_SOURCE_DIR}/src>
    $<INSTALL_INTERFACE:include>
)
target_include_directories(mge_video SYSTEM PRIVATE
    $<BUILD_INTERFACE:${miniGameEngine_SOURCE_DIR}/third_party/pl_mpeg>)
target_link_libraries(mge_video PUBLIC mge_core mge_synth)
mge_set_warnings(mge_video)

# For <mge/mge.h>: targets linking this module see MGE_HAS_VIDEO
target_compile_definitions(mge_video INTERFACE MGE_HAS_VIDEO=1)

mge_install_headers(video
    VideoDecoder.h
    VideoPlayer.h
    VideoTexture.h
)

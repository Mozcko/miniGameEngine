# CPU procedural generation (headless: core + GLM only). Always built, even without modules.
add_library(mge_procgen STATIC
    MeshData.h MeshData.cpp
    Image.h Image.cpp
    Ktx2.h Ktx2.cpp
    Deflate.h Deflate.cpp
    ImageDiff.h ImageDiff.cpp
    TextureGen.h TextureGen.cpp
    Font.h Font.cpp BitmapFont8x8.cpp
    FontAtlas.h FontAtlas.cpp
    Primitives.h Primitives.cpp
    MeshOps.h MeshOps.cpp
    Brdf.h Brdf.cpp
    Heightfield.h Heightfield.cpp
    SplatMap.h SplatMap.cpp
    TerrainLod.h TerrainLod.cpp
    Noise.h Noise.cpp NoiseBatch.cpp
    Sdf.h Sdf.cpp
    detail/MeshBuilding.h detail/MeshBuilding.cpp
    detail/Simd.h
)
add_library(mge::procgen ALIAS mge_procgen)
set_target_properties(mge_procgen PROPERTIES EXPORT_NAME procgen)
target_include_directories(mge_procgen PUBLIC
    $<BUILD_INTERFACE:${miniGameEngine_SOURCE_DIR}/src>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(mge_procgen PUBLIC mge_core)
mge_set_warnings(mge_procgen)
if(NOT MGE_SIMD)
    target_compile_definitions(mge_procgen PRIVATE MGE_NO_SIMD=1)
endif()
# The same noise on every CPU, one by one and in batches (#501): without this, GCC and Clang fuse a * b + c
# into one operation, with other rounding, wherever the CPU has it
if(NOT MSVC)
    set_source_files_properties(Noise.cpp NoiseBatch.cpp PROPERTIES COMPILE_OPTIONS -ffp-contract=off)
endif()

# For <mge/mge.h>: targets linking this module see MGE_HAS_PROCGEN
target_compile_definitions(mge_procgen INTERFACE MGE_HAS_PROCGEN=1)

mge_install_headers(procgen
    Brdf.h
    Font.h
    FontAtlas.h
    Heightfield.h
    SplatMap.h
    TerrainLod.h
    Image.h
    Ktx2.h
    Deflate.h
    ImageDiff.h
    MeshData.h
    MeshOps.h
    Noise.h
    Primitives.h
    Sdf.h
    TextureGen.h
    detail/MeshBuilding.h
)

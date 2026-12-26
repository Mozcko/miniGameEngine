# High-level renderer on top of mge_gpu (SDL3 GPU): textures, mesh drawing with camera and depth.
# Shaders are GLSL compiled to SPIR-V during the build and embedded (mge_add_shaders).
add_library(mge_graphics STATIC
    Texture2D.h Texture2D.cpp
    TextureCache.h TextureCache.cpp
    AssetLoaders.h AssetLoaders.cpp
    MeshRenderer.h MeshRenderer.cpp
    LightClusters.h LightClusters.cpp
    DecalSet.h DecalSet.cpp
    detail/MaterialLayers.h detail/MaterialLayers.cpp
    detail/MeshFragment.h
    Terrain.h Terrain.cpp
    detail/EnvironmentFilter.h detail/EnvironmentFilter.cpp
    SceneCopy.h SceneCopy.cpp
    VolumetricFog.h VolumetricFog.cpp
    ReflectionProbes.h ReflectionProbes.cpp
    Water.h
    GpuScene.h GpuScene.cpp
    GpuParticles.h GpuParticles.cpp
    InspectRenderer.h InspectRenderer.cpp
    RenderTexture.h RenderTexture.cpp
    SceneViews.h SceneViews.cpp
    JointPalette.h JointPalette.cpp
    MorphTargets.h MorphTargets.cpp
    InstanceBuffer.h InstanceBuffer.cpp
    DynamicMesh.h DynamicMesh.cpp
    ShadowMap.h ShadowMap.cpp
    MotionVectors.h MotionVectors.cpp
    PostProcess.h PostProcess.cpp
    RenderQueue.h RenderQueue.cpp
    Lighting.h
    DebugDraw.h DebugDraw.cpp
    TtfFont.h TtfFont.cpp
    Batch2D.h Batch2D.cpp
    ParticleDraw.h ParticleDraw.cpp
    Renderer2D.h Renderer2D.cpp
    UiDraw.h UiDraw.cpp
    TilemapDraw.h TilemapDraw.cpp
    RigDraw.h RigDraw.cpp
    DebugOverlay.h DebugOverlay.cpp
    DayNight.h DayNight.cpp
    Sky.h Sky.cpp
    Environment.h Environment.cpp
    SdfRenderer.h SdfRenderer.cpp
    GpuModel.h GpuModel.cpp
    ${miniGameEngine_SOURCE_DIR}/third_party/bc7enc/bc7decomp.cpp
)
# Vendored BC7 decoder (#385): compiled without the engine's warnings (it is not ours to fix)
set_source_files_properties(${miniGameEngine_SOURCE_DIR}/third_party/bc7enc/bc7decomp.cpp PROPERTIES
    COMPILE_OPTIONS "$<IF:$<CXX_COMPILER_ID:MSVC>,/w,-w>")
add_library(mge::graphics ALIAS mge_graphics)
set_target_properties(mge_graphics PROPERTIES EXPORT_NAME graphics)
target_include_directories(mge_graphics PUBLIC
    $<BUILD_INTERFACE:${miniGameEngine_SOURCE_DIR}/src>
    $<INSTALL_INTERFACE:include>
)
# stb headers (<stb/stb_image.h>, <stb/stb_truetype.h>): pick up non-default roots (e.g. Homebrew)
find_path(MGE_STB_INCLUDE_DIR stb/stb_image.h)
if(MGE_STB_INCLUDE_DIR AND NOT MGE_STB_INCLUDE_DIR STREQUAL "/usr/include")
    target_include_directories(mge_graphics SYSTEM PRIVATE $<BUILD_INTERFACE:${MGE_STB_INCLUDE_DIR}>)
endif()
target_include_directories(mge_graphics SYSTEM PRIVATE $<BUILD_INTERFACE:${miniGameEngine_SOURCE_DIR}/third_party/bc7enc>)
target_link_libraries(mge_graphics PUBLIC mge_gpu mge_procgen mge_gltf mge_ui)
mge_set_warnings(mge_graphics)
mge_add_shaders(mge_graphics SHADERS shaders/mesh.vert shaders/mesh_skinned.vert shaders/mesh_morph.vert shaders/mesh_skinned_morph.vert shaders/mesh.frag shaders/mesh_cutout.frag
    shaders/debug_lines.vert shaders/debug_lines.frag shaders/ui.vert shaders/ui.frag
    shaders/ui_lit.vert shaders/ui_lit.frag
    shaders/sky.vert shaders/sky.frag shaders/mesh_instanced.vert shaders/mesh_skinned_instanced.vert shaders/particle.vert shaders/particle.frag
    shaders/shadow.frag shaders/shadow_cutout.frag
    shaders/post.vert shaders/post_bloom_down.frag shaders/post_bloom_up.frag shaders/post_composite.frag
    shaders/post_fxaa.frag shaders/post_ssao.frag shaders/post_ssao_blur.frag shaders/post_dof.frag
    shaders/post_smaa_edges.frag shaders/post_smaa_weights.frag shaders/post_smaa_blend.frag
    shaders/env_sky.comp shaders/env_equirect.comp shaders/env_irradiance.comp shaders/env_specular.comp
    shaders/env_brdf_lut.comp shaders/light_clusters.comp shaders/decal_pack.frag
    shaders/fog_scatter.comp shaders/fog_integrate.comp
    shaders/scene_copy.comp shaders/probe_face.comp shaders/water.vert shaders/water.frag
    shaders/terrain.vert shaders/terrain.frag
    shaders/mesh_scene.vert shaders/mesh_scene.frag shaders/mesh_scene_cutout.frag
    shaders/scene_cull.comp shaders/scene_count.comp shaders/scene_list.comp shaders/scene_commands.comp
    shaders/scene_depth.comp shaders/scene_pyramid.comp
    shaders/particles_simulate.comp shaders/particles_sort.comp shaders/particles_gpu.vert
    shaders/motion.vert shaders/motion_skinned.vert shaders/motion_morph.vert shaders/motion_skinned_morph.vert
    shaders/motion.frag shaders/motion_cutout.frag shaders/motion_camera.frag
    shaders/post_taa.frag shaders/post_motion_tiles.frag shaders/post_motion_spread.frag shaders/post_motion_blur.frag)

# For <mge/mge.h>: anything linking this module sees MGE_HAS_GRAPHICS
target_compile_definitions(mge_graphics INTERFACE MGE_HAS_GRAPHICS=1)

mge_install_headers(graphics
    UiDraw.h
    AssetLoaders.h
    Batch2D.h
    JointPalette.h
    MorphTargets.h
    DayNight.h
    DebugDraw.h
    DebugOverlay.h
    Environment.h
    GpuModel.h
    Lighting.h
    MeshRenderer.h
    LightClusters.h
    DecalSet.h
    detail/MaterialLayers.h
    Terrain.h
    SceneCopy.h
    VolumetricFog.h
    ReflectionProbes.h
    Water.h
    GpuScene.h
    GpuParticles.h
    InspectRenderer.h
    RenderTexture.h
    SceneViews.h
    Renderer2D.h
    RenderQueue.h
    SdfRenderer.h
    Sky.h
    TilemapDraw.h
    RigDraw.h
    Texture2D.h
    TextureCache.h
    TtfFont.h
    ParticleDraw.h
    DynamicMesh.h
    InstanceBuffer.h
    ShadowMap.h
    MotionVectors.h
    PostProcess.h
)

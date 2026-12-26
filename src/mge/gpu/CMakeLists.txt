# Low-level GPU on the SDL3 GPU API (Vulkan/Metal/D3D12), see ADR 0001.
# RAII wrappers, GpuModule (device + window swapchain), and MeshData upload.
add_library(mge_gpu STATIC
    Handles.h
    Shader.h
    Pipeline.h
    ColorVisionFilter.h ColorVisionFilter.cpp
    GpuDevice.h GpuDevice.cpp
    CommandBuffer.h CommandBuffer.cpp
    FrameCapture.h FrameCapture.cpp
    GpuMesh.h GpuMesh.cpp
    GpuModule.h GpuModule.cpp
    GpuNoiseField.h GpuNoiseField.cpp
    GpuResourceTracker.h
    GpuTimer.h GpuTimer.cpp
    ShaderHotReload.h ShaderHotReload.cpp
    Swapchain.h Swapchain.cpp
)
add_library(mge::gpu ALIAS mge_gpu)
set_target_properties(mge_gpu PROPERTIES EXPORT_NAME gpu)
target_include_directories(mge_gpu PUBLIC
    $<BUILD_INTERFACE:${miniGameEngine_SOURCE_DIR}/src>
    $<INSTALL_INTERFACE:include>
)
mge_add_shaders(mge_gpu SHADERS shaders/noise.comp shaders/color_vision.vert shaders/color_vision.frag)
target_link_libraries(mge_gpu PUBLIC mge_core mge_procgen mge_platform SDL3::SDL3)
# GPU validation (Vulkan layers) enabled by default in Debug
target_compile_definitions(mge_gpu PRIVATE
    $<$<CONFIG:Debug>:MGE_GPU_DEBUG_DEFAULT=1>
    $<$<BOOL:${MGE_SHADERS_MSL}>:MGE_SHADERS_MSL=1>
)
if(MGE_SHADER_HOT_RELOAD)
    # The glslang the build uses compiles edited shaders at runtime (#361); no library is linked
    target_compile_definitions(mge_gpu PRIVATE "MGE_SHADER_COMPILER=\"${MGE_GLSLANG_COMMAND}\"")
endif()
mge_set_warnings(mge_gpu)

# For <mge/mge.h>: anyone linking this module sees MGE_HAS_GPU
target_compile_definitions(mge_gpu INTERFACE MGE_HAS_GPU=1)

mge_install_headers(gpu
    ColorVisionFilter.h
    CommandBuffer.h
    FrameCapture.h
    GpuDevice.h
    GpuMesh.h
    GpuModule.h
    GpuNoiseField.h
    GpuResourceTracker.h
    GpuTimer.h
    Handles.h
    Pipeline.h
    Shader.h
    ShaderHotReload.h
    Swapchain.h
)

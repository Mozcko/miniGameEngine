#pragma once

#include <mge/gpu/Shader.h>

#include <cstdint>
#include <string>
#include <vector>

// Shader hot reload (#361): recompiles GLSL at runtime with the glslang executable the build used, in
// MGE_SHADER_HOT_RELOAD builds. GpuDevice::reloadChangedShaders and GpuModule (every 0.5 s) use it.
namespace mge {

    struct ShaderCompileResult {
        bool ok = false;
        std::vector<std::uint8_t> spirv;
        std::vector<std::string> errors; // Compiler messages, one per line ("ERROR: file:line: ...")
    };

    // glslang executable: MGE_GLSLANG if set, else the one the build used. Empty when hot reload is
    // compiled out (MGE_SHADER_HOT_RELOAD=OFF)
    std::string shaderCompilerPath();

    // Compiles a .vert/.frag/.comp file to SPIR-V with the same flags as mge_add_shaders (Vulkan 1.0, `-I`
    // per
    // ';'-separated include directory). Blocks while glslang runs (tens of milliseconds)
    ShaderCompileResult compileShaderFile(const std::string& path, ShaderStage stage,
                                          const std::string& includeDirs = {});

} // namespace mge

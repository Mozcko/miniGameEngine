#include "GpuTestContext.h"

#include <mge/gpu/CommandBuffer.h>
#include <mge/gpu/Pipeline.h>
#include <mge/gpu/ShaderHotReload.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace mge;
using mge_test::GpuTestContext;

namespace {
    namespace fs = std::filesystem;

    // Writes a file and moves its write time forward, so a reload sees it as changed even within the
    // file system's timestamp granularity
    void writeFile(const fs::path& path, const std::string& text) {
        static int bump = 0;
        const bool existed = fs::exists(path);
        const auto before = existed ? fs::last_write_time(path) : fs::file_time_type{};
        std::ofstream(path, std::ios::binary) << text;
        if (existed) fs::last_write_time(path, before + std::chrono::seconds(2 + bump++));
    }

    const char* kVertex = R"(#version 450
const vec2 kPositions[3] = vec2[](vec2(-1.0, -1.0), vec2(3.0, -1.0), vec2(-1.0, 3.0));
void main() { gl_Position = vec4(kPositions[gl_VertexIndex], 0.0, 1.0); }
)";

    const char* kFragment = R"(#version 450
#extension GL_GOOGLE_include_directive : require
#include "shade.glsl"
layout(location = 0) out vec4 outColor;
void main() { outColor = shade(); }
)";

    std::string shade(const char* rgb) {
        return std::string("vec4 shade() { return vec4(") + rgb + ", 1.0); }\n";
    }

    // Draws the pipeline over a 8×8 target and returns the centre pixel's RGB
    std::vector<std::uint8_t> draw(GpuDevice& device, const GpuGraphicsPipeline& pipeline) {
        GpuTexture target = device.createRenderTarget(8, 8);
        CommandBuffer cmd = device.acquireCommandBuffer();
        {
            ColorTarget clear;
            clear.texture = target.get();
            clear.clearColor = {0.0f, 0.0f, 0.0f, 1.0f};
            RenderPass pass = cmd.beginRenderPass(clear);
            SDL_BindGPUGraphicsPipeline(pass.get(), pipeline.get());
            SDL_DrawGPUPrimitives(pass.get(), 3, 1, 0, 0);
        }
        REQUIRE(cmd.submitAndWait());
        const std::vector<std::uint8_t> pixels = device.downloadTexture(target, 8, 8);
        return {pixels[(4 * 8 + 4) * 4], pixels[(4 * 8 + 4) * 4 + 1], pixels[(4 * 8 + 4) * 4 + 2]};
    }
}

TEST_CASE("GPU: shader hot reload swaps edited shaders in and keeps the old code on errors (#361)") {
    GpuTestContext gpu;
    if (!gpu.available()) return;
    GpuDevice& device = gpu.device();
    if (!device.shaderHotReload()) {
        MESSAGE("Shader hot reload is off (MGE_SHADER_HOT_RELOAD=OFF build or no SPIR-V): skipped");
        return;
    }

    const fs::path dir = fs::temp_directory_path() / "mge_test_hot_reload";
    fs::remove_all(dir);
    fs::create_directories(dir / "include");
    const fs::path vertexPath = dir / "fill.vert", fragmentPath = dir / "fill.frag";
    const fs::path includePath = dir / "include" / "shade.glsl";
    const std::string includeDirs = (dir / "include").string();
    writeFile(vertexPath, kVertex);
    writeFile(fragmentPath, kFragment);
    writeFile(includePath, shade("1.0, 0.0, 0.0"));

    // Build both stages the way mge_add_shaders would, with the source paths recorded
    const ShaderCompileResult vs = compileShaderFile(vertexPath.string(), ShaderStage::Vertex);
    const ShaderCompileResult fsCode =
        compileShaderFile(fragmentPath.string(), ShaderStage::Fragment, includeDirs);
    REQUIRE_MESSAGE(vs.ok, (vs.errors.empty() ? "" : vs.errors.front()));
    REQUIRE_MESSAGE(fsCode.ok, (fsCode.errors.empty() ? "" : fsCode.errors.front()));
    const std::string vertexSource = vertexPath.string(), fragmentSource = fragmentPath.string();
    ShaderCode vertexCode{vs.spirv.data(), vs.spirv.size(), ShaderStage::Vertex};
    vertexCode.sourcePath = vertexSource.c_str();
    ShaderCode fragmentCode{fsCode.spirv.data(), fsCode.spirv.size(), ShaderStage::Fragment};
    fragmentCode.sourcePath = fragmentSource.c_str();
    fragmentCode.includeDirs = includeDirs.c_str();

    GpuGraphicsPipeline pipeline;
    {
        const GpuShader vertex = device.createShader(vertexCode);
        const GpuShader fragment = device.createShader(fragmentCode);
        GraphicsPipelineDesc desc;
        desc.vertexShader = &vertex;
        desc.fragmentShader = &fragment;
        desc.gpuVertexInput = false;
        desc.cullMode = SDL_GPU_CULLMODE_NONE;
        pipeline = device.createGraphicsPipeline(desc);
    } // The shaders go away: the device rebuilds them from the files
    REQUIRE(pipeline);
    CHECK(device.hotReloadPipelineCount() == 1);
    CHECK(draw(device, pipeline) == std::vector<std::uint8_t>{255, 0, 0});

    // Nothing changed
    ShaderReloadResult result = device.reloadChangedShaders();
    CHECK(result.compiled == 0);
    CHECK(result.pipelines == 0);

    // An edited include rebuilds the pipeline in place
    SDL_GPUGraphicsPipeline* before = pipeline.get();
    writeFile(includePath, shade("0.0, 1.0, 0.0"));
    result = device.reloadChangedShaders();
    CHECK(result.compiled == 1);
    CHECK(result.failed == 0);
    CHECK(result.pipelines == 1);
    CHECK(pipeline.get() != before);
    CHECK(draw(device, pipeline) == std::vector<std::uint8_t>{0, 255, 0});

    // A broken edit is reported and the last good pipeline keeps drawing
    writeFile(fragmentPath,
              "#version 450\nlayout(location = 0) out vec4 outColor;\nvoid main() { outColor = nope; }\n");
    result = device.reloadChangedShaders();
    CHECK(result.failed == 1);
    CHECK(result.pipelines == 0);
    CHECK(draw(device, pipeline) == std::vector<std::uint8_t>{0, 255, 0});
    CHECK(device.reloadChangedShaders().failed == 0); // Not retried until the next save

    // Fixed: picks up the file's new code
    writeFile(fragmentPath, "#version 450\nlayout(location = 0) out vec4 outColor;\nvoid main() { outColor = "
                            "vec4(0, 0, 1, 1); }\n");
    result = device.reloadChangedShaders();
    CHECK(result.compiled == 1);
    CHECK(draw(device, pipeline) == std::vector<std::uint8_t>{0, 0, 255});

    // Released pipelines are forgotten
    pipeline.reset();
    CHECK(device.hotReloadPipelineCount() == 0);
    writeFile(vertexPath, kVertex);
    CHECK(device.reloadChangedShaders().pipelines == 0);
    fs::remove_all(dir);
}

TEST_CASE("Shader hot reload: compile errors carry file and line (#361)") {
    if (shaderCompilerPath().empty()) {
        MESSAGE("MGE_SHADER_HOT_RELOAD=OFF build: skipped");
        return;
    }
    const fs::path path = fs::temp_directory_path() / "mge_test_broken.frag";
    std::ofstream(path) << "#version 450\nvoid main() {\n  undefinedThing = 1;\n}\n";
    const ShaderCompileResult result = compileShaderFile(path.string(), ShaderStage::Fragment);
    CHECK_FALSE(result.ok);
    CHECK(result.spirv.empty());
    bool located = false;
    for (const std::string& line : result.errors)
        located = located || line.find(path.string() + ":3:") != std::string::npos;
    CHECK_MESSAGE(located, (result.errors.empty() ? std::string("no output") : result.errors.front()));
    fs::remove(path);
}

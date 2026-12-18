#include <mge/gpu/ShaderHotReload.h>

#include <SDL3/SDL_process.h>
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_stdinc.h>

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

namespace mge {

    std::string shaderCompilerPath() {
        if (const char* env = std::getenv("MGE_GLSLANG"); env && *env) return env;
#ifdef MGE_SHADER_COMPILER
        return MGE_SHADER_COMPILER;
#else
        return {};
#endif
    }

    ShaderCompileResult compileShaderFile(const std::string& path, ShaderStage stage,
                                          const std::string& includeDirs) {
        ShaderCompileResult result;
        const std::string compiler = shaderCompilerPath();
        if (compiler.empty()) {
            result.errors.emplace_back("shader hot reload is not compiled in (MGE_SHADER_HOT_RELOAD=OFF)");
            return result;
        }
        static std::atomic<unsigned> counter{0};
        const std::filesystem::path output =
            std::filesystem::temp_directory_path() /
            ("mge_shader_" + std::to_string(SDL_GetTicksNS()) + "_" + std::to_string(counter++) + ".spv");

        std::vector<std::string> args = {compiler, "-V", "-S"};
        args.emplace_back(stage == ShaderStage::Vertex     ? "vert"
                          : stage == ShaderStage::Fragment ? "frag"
                                                           : "comp");
        args.insert(args.end(), {"--target-env", "vulkan1.0", "--quiet"});
        std::stringstream dirs(includeDirs);
        for (std::string dir; std::getline(dirs, dir, ';');)
            if (!dir.empty()) args.push_back("-I" + dir);
        args.insert(args.end(), {"-o", output.string(), path});
        std::vector<const char*> argv;
        for (const std::string& arg : args) argv.push_back(arg.c_str());
        argv.push_back(nullptr);

        const SDL_PropertiesID props = SDL_CreateProperties();
        SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
        SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
        SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
        SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
        SDL_Process* process = SDL_CreateProcessWithProperties(props);
        SDL_DestroyProperties(props);
        if (!process) {
            result.errors.push_back("cannot run " + compiler + ": " + SDL_GetError());
            return result;
        }
        std::size_t size = 0;
        int exitCode = -1;
        void* text = SDL_ReadProcess(process, &size, &exitCode); // stdout + stderr, waits for the exit
        std::stringstream lines(text ? std::string(static_cast<const char*>(text), size) : std::string());
        SDL_free(text);
        SDL_DestroyProcess(process);
        for (std::string line; std::getline(lines, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            // glslang echoes the file name on its own line; keep the messages
            if (!line.empty() && line != path) result.errors.push_back(line);
        }

        std::ifstream in(output, std::ios::binary);
        if (exitCode == 0 && in) {
            result.spirv.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            result.ok = result.spirv.size() >= 20 && result.spirv.size() % 4 == 0;
        }
        in.close();
        std::error_code ec;
        std::filesystem::remove(output, ec);
        if (!result.ok && result.errors.empty())
            result.errors.push_back(compiler + " exited with code " + std::to_string(exitCode));
        return result;
    }

} // namespace mge

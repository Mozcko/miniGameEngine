#include <mge/core/Inspect.h>

#include <mge/core/Application.h>
#include <mge/core/Log.h>
#include <mge/core/serial/Reflection.h>
#include <mge/core/serial/Scene.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <string>

namespace mge {

    std::optional<InspectRequest> parseInspectRequest(std::string_view spec) {
        const std::size_t colon = spec.find(':');
        if (colon == std::string_view::npos || colon == 0 || colon + 1 >= spec.size()) return std::nullopt;
        InspectRequest request;
        for (const char c : spec.substr(0, colon)) {
            if (c < '0' || c > '9') return std::nullopt;
            request.frame = request.frame * 10 + std::uint64_t(c - '0');
        }
        request.file = std::filesystem::path(std::string(spec.substr(colon + 1)));
        return request;
    }

    std::optional<CaptureRequest> parseCaptureRequest(std::string_view spec) {
        const std::size_t colon = spec.find(':');
        if (colon == std::string_view::npos || colon == 0 || colon + 1 >= spec.size()) return std::nullopt;
        CaptureRequest request;
        std::uint64_t value = 0;
        bool digits = false;
        for (const char c : spec.substr(0, colon + 1)) {
            if (c >= '0' && c <= '9') {
                value = value * 10 + std::uint64_t(c - '0');
                digits = true;
            } else if (c == ',' || c == ':') {
                if (!digits || value == 0) return std::nullopt; // Empty item or frame 0
                request.frames.push_back(value);
                value = 0;
                digits = false;
            } else {
                return std::nullopt;
            }
        }
        std::sort(request.frames.begin(), request.frames.end());
        request.frames.erase(std::unique(request.frames.begin(), request.frames.end()), request.frames.end());
        request.dir = std::filesystem::path(std::string(spec.substr(colon + 1)));
        return request;
    }

    bool envFlag(const char* name) {
        const char* value = std::getenv(name);
        return value && std::string_view(value) == "1";
    }

    json::Value inspectApplication(Application& app) {
        json::Value::Object root;
        root["format"] = "mge-inspect";
        root["version"] = 1;
        root["frame"] = double(app.getFrameCount());

        json::Value::Object time;
        time["elapsed"] = app.time().elapsed();
        time["delta"] = double(app.time().delta());
        time["fixedDelta"] = double(app.time().fixedDelta());
        time["timeScale"] = double(app.time().timeScale());
        root["time"] = std::move(time);

        if (const Reflection* reflection = app.reflection()) {
            root["world"] = dumpWorld(app.world().registry(), *reflection);
        } else {
            Reflection core;
            registerCoreComponents(core);
            root["world"] = dumpWorld(app.world().registry(), core);
        }

        json::Value::Array profiler;
        for (const Profiler::Entry& entry : app.profiler().entries()) {
            json::Value::Object scope;
            scope["name"] = entry.name;
            scope["depth"] = entry.depth;
            scope["lastMs"] = double(entry.lastMs);
            scope["meanMs"] = double(entry.averageMs);
            scope["maxMs"] = double(entry.maxMs);
            scope["calls"] = double(entry.calls);
            if (countsAllocations()) scope["allocations"] = double(entry.allocations);
            profiler.emplace_back(std::move(scope));
        }
        root["profiler"] = std::move(profiler);
        if (countsAllocations()) {
            json::Value::Object allocations;
            allocations["count"] = double(app.profiler().frameAllocations().count);
            allocations["bytes"] = double(app.profiler().frameAllocations().bytes);
            root["frameAllocations"] = std::move(allocations);
        }

        json::Value::Array modules;
        for (const std::string& name : app.moduleNames()) modules.emplace_back(name);
        root["modules"] = std::move(modules);

        json::Value::Object sections;
        for (const auto& [name, section] : app.inspectSections()) sections[name] = section();
        root["sections"] = std::move(sections);
        return root;
    }

    bool writeInspectFile(Application& app, const std::filesystem::path& file) {
        const std::string text = json::write(inspectApplication(app), 2);
        std::error_code error;
        if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), error);
        std::ofstream out(file, std::ios::binary);
        if (!(out << text << '\n')) {
            MGE_LOG_ERROR("Inspect", "Could not write ", file.string());
            return false;
        }
        MGE_LOG_INFO("Inspect", "Wrote ", file.string(), " (frame ", app.getFrameCount(), ")");
        return true;
    }

} // namespace mge

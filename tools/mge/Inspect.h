#pragma once

#include <mge/core/Json.h>

#include <string>

namespace mge::cli {

    // mge inspect [--frame N] [--out file] [--json] [--preset p] [--binary exe] [-- game args] (#360)
    int cmdInspect(int argc, char* argv[]);

    // Human-readable summary of an inspection file (mge-inspect format): frame, modules, entity and component
    // counts, the slowest profiler scopes (top `maxScopes` by mean) and the extra sections
    std::string inspectSummary(const json::Value& inspection, std::size_t maxScopes = 10);

} // namespace mge::cli

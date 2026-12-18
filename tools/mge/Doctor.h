#pragma once

#include <string>
#include <vector>

namespace mge::cli {

    struct DoctorItem {
        std::string name;
        bool required{true};
        bool ok{false};
        std::string detail;
        std::string hint;
    };

    // Runs system dependency checks and returns their status
    std::vector<DoctorItem> runDoctorChecks();

    // Runs dependency checks for Python projects
    std::vector<DoctorItem> runPythonDoctorChecks();

    // True when every required check passed (the exit code of 'mge doctor' is 0 exactly then)
    bool doctorChecksPassed(const std::vector<DoctorItem>& items);

    // Machine-readable report (#345): {"ok": bool, "checks": [{"name", "ok", "required", "detail", "hint"}]}
    std::string doctorJson(const std::vector<DoctorItem>& items);

    // Interactive 'mge doctor' command that formats and prints results
    // --json prints doctorJson() (one line) and nothing else on stdout; same exit code as the text mode
    int cmdDoctor(int argc = 0, char* argv[] = nullptr);

} // namespace mge::cli

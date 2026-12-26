// Crash reports for Python (#539)
#include "Base.h"

#include <mge/core/CrashReport.h>
#include <mge/platform/Paths.h>

#include <string>
#include <vector>

namespace mge::python {

    namespace nb = nanobind;

    namespace {
        // Exceptions that nobody catches get a report with their traceback, and then go where they went
        // before
        void addExceptHook() {
            const nb::module_ sys = nb::module_::import_("sys");
            const nb::object previous = sys.attr("excepthook");
            if (nb::hasattr(previous, "mge_crash_reports")) return;
            nb::object hook = nb::cpp_function(
                [](const nb::object& type, const nb::object& value, const nb::object& traceback) {
                    const nb::module_ traceModule = nb::module_::import_("traceback");
                    if (nb::cast<std::string>(type.attr("__name__")) != "KeyboardInterrupt") {
                        const nb::object lines = traceModule.attr("format_exception")(type, value, traceback);
                        writeCrashReport(nb::cast<std::string>(nb::str("").attr("join")(lines)));
                    }
                    nb::module_::import_("sys").attr("__excepthook__")(type, value, traceback);
                });
            const nb::object wrapper = nb::module_::import_("functools").attr("partial")(hook);
            wrapper.attr("mge_crash_reports") = true;
            sys.attr("excepthook") = wrapper;
        }
    } // namespace

    void initCrashReports(nb::module_& m) {
        m.def(
            "user_data_path",
            [](const std::string& organization, const std::string& application) {
                return userDataPath(organization, application).string();
            },
            nb::arg("organization"), nb::arg("application"),
            "The folder of the player for saves and settings, created if missing.");
        m.def(
            "install_crash_reports",
            [](const std::string& directory, const std::string& application, int maxReports, bool signals) {
                if (!installCrashReports({directory, application, maxReports, signals}))
                    throw nb::value_error("directory: a folder is needed");
                addExceptHook();
            },
            nb::arg("directory"), nb::arg("application") = "", nb::arg("max_reports") = 10,
            nb::arg("signals") = true,
            "As early as possible: when the program dies, for an exception that nobody caught or in native "
            "code, "
            "a text file is left in directory with the reason, the stack, the last log messages and the "
            "notes of "
            "the game. signals=False: not for native code, for programs with handlers of their own, like "
            "faulthandler.");
        m.def("remove_crash_reports", &removeCrashReports);
        m.def(
            "set_crash_note",
            [](const std::string& key, const std::string& value) { setCrashNote(key, value); },
            nb::arg("key"), nb::arg("value"),
            "A line of the report: the level, the seed... Up to 32 keys; an empty value removes one.");
        m.def(
            "write_crash_report", [](const std::string& reason) { return writeCrashReport(reason).string(); },
            nb::arg("reason"),
            "Writes one now, for errors that the game catches. Its path; empty if they aren't installed.");
        m.def(
            "find_crash_reports",
            [](const std::string& directory) {
                std::vector<std::string> paths;
                for (const auto& path : findCrashReports(directory)) paths.push_back(path.string());
                return paths;
            },
            nb::arg("directory"), "Those in a directory, the newest first, to tell the player about them.");
    }

} // namespace mge::python

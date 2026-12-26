// NOLINTBEGIN(readability-identifier-naming)
// C API: crash reports (#539) and the folder of the player
#include <mge/c/mge_c_internal.h>

#include <mge/core/CrashReport.h>
#include <mge/platform/Paths.h>

#include <string>

namespace {
    // Valid until the next call on this thread
    const char* keep(const std::filesystem::path& path) {
        thread_local std::string text;
        text = path.string();
        return text.empty() ? nullptr : text.c_str();
    }
} // namespace

extern "C" {

const char* mge_user_data_path(const char* organization, const char* application) {
    if (!organization || !application || !*application) return nullptr;
    return keep(mge::userDataPath(organization, application));
}

mge_result mge_crash_reports_install(const char* directory, const char* application, int max_reports,
                                     bool signals) {
    if (!directory || !*directory) {
        mge::c_impl::setLastError("mge_crash_reports_install: no directory");
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    mge::CrashReportSettings settings;
    settings.directory = directory;
    settings.application = application ? application : "";
    settings.maxReports = max_reports;
    settings.signals = signals;
    return mge::installCrashReports(settings) ? MGE_OK : MGE_ERROR_INVALID_ARGUMENT;
}

void mge_crash_reports_remove(void) {
    mge::removeCrashReports();
}

void mge_crash_reports_note(const char* key, const char* value) {
    if (key) mge::setCrashNote(key, value ? value : "");
}

const char* mge_crash_reports_write(const char* reason) {
    return keep(mge::writeCrashReport(reason ? reason : ""));
}

const char* mge_crash_reports_newest(const char* directory) {
    if (!directory) return nullptr;
    const auto reports = mge::findCrashReports(directory);
    return reports.empty() ? nullptr : keep(reports.front());
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)

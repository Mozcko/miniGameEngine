// Dies in the way that it's asked to, for test_crash_report.cpp (#539)
#include <mge/core/CrashReport.h>
#include <mge/core/Log.h>

#include <cstdlib>
#include <stdexcept>
#include <string>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#endif

namespace {
    // Volatile and through the return value: the compiler can't see what happens, nor inline it
    volatile int s_depth = 0;
    int* volatile s_nowhere = nullptr;

    int overflowStack(int value) {
        if (s_depth < 0) return value; // Never
        volatile char space[4096] = {};
        space[value % 4096] = 1;
        s_depth = s_depth + 1;
        return overflowStack(value + 1) + space[0];
    }
    void writeNowhere() {
        *s_nowhere = 1;
    }
} // namespace

int main(int argc, char** argv) {
    if (argc < 3) return 2;
#ifdef _WIN32
    // No windows that wait for somebody
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#ifdef _MSC_VER
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
#endif
    const std::string how = argv[2];
    if (!mge::installCrashReports({argv[1], "Child 1.0", 3})) return 3;
    mge::setCrashNote("level", "first");
    mge::setCrashNote("seed", "42");
    mge::setCrashNote("level", "The Cave");
    for (int i = 0; i < 100; i++) MGE_LOG_INFO("Child", "message ", i);

    if (how == "memory") writeNowhere();
    if (how == "abort") std::abort();
    if (how == "throw") throw std::runtime_error("the bridge is out");
    if (how == "stack") return overflowStack(0);
    if (how == "thread") std::thread(writeNowhere).join();
    if (how == "fatal") {
        MGE_LOG_FATAL("Child", "no more disk");
        MGE_LOG_FATAL("Child", "a consequence");
        std::abort();
    }
    if (how == "removed") {
        mge::removeCrashReports();
        std::abort();
    }
    return 0;
}

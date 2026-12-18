#include <mge/core/System.h>

#if defined(__unix__) || defined(__APPLE__)
#include <sys/resource.h>
#endif
#if defined(__APPLE__)
#include <climits> // OPEN_MAX
#endif

namespace mge {

    OpenFileLimit raiseOpenFileLimit() {
        OpenFileLimit result;
#if defined(__unix__) || defined(__APPLE__)
        rlimit limit{};
        if (getrlimit(RLIMIT_NOFILE, &limit) != 0) return result;
        result.before = result.after = static_cast<std::uint64_t>(limit.rlim_cur);
        rlim_t target = limit.rlim_max;
#if defined(__APPLE__)
        if (target == RLIM_INFINITY || target > static_cast<rlim_t>(OPEN_MAX)) target = OPEN_MAX;
#endif
        if (limit.rlim_cur != RLIM_INFINITY && limit.rlim_cur < target) {
            limit.rlim_cur = target;
            if (setrlimit(RLIMIT_NOFILE, &limit) == 0) result.after = static_cast<std::uint64_t>(target);
        }
#endif
        return result;
    }

} // namespace mge

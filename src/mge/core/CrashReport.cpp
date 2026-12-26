#include <mge/Version.h>
#include <mge/core/CrashReport.h>
#include <mge/core/Log.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <exception>
#include <mutex>
#include <system_error>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#if __has_include(<execinfo.h>) && !defined(__ANDROID__)
#include <dlfcn.h>
#include <execinfo.h>
#define MGE_HAS_BACKTRACE 1
#endif
#if defined(__linux__) && defined(MGE_HAS_BACKTRACE)
#include <link.h>
#endif
#endif

namespace mge {

    namespace {
        // Everything that a signal handler needs is in fixed memory, prepared before: it can't allocate, lock
        // or use the standard library (the crash may have been inside of them).
        constexpr std::size_t kLogLines = 64;
        constexpr std::size_t kLineSize = 256;
        constexpr std::size_t kNotes = 32;
        constexpr std::size_t kPathSize = 1024;
        constexpr int kMaxFrames = 64;
        constexpr double kSameDeath = 2.0; // Seconds: a fatal error and the abort() after it are one report

        struct CrashState {
            std::array<std::array<char, kLineSize>, kLogLines> lines{};
            std::atomic<std::uint32_t> nextLine{0};
            std::array<std::array<char, kLineSize>, kNotes> notes{}; // "key: value"
            std::array<char, kPathSize> directory{};
            std::array<char, kLineSize> application{};
            std::array<char, kPathSize> program{}; // Of a relative path in the stack: how it was started
            std::atomic<bool> installed{false};
            std::atomic<bool> writing{false}; // A crash inside the handler ends there
            std::atomic<bool> fatalReported{false};
            std::atomic<std::int64_t> reportedAt{-1}; // Milliseconds since start
            std::atomic<int> count{0};
            std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
            std::terminate_handler oldTerminate = nullptr;
            bool signals = false;
        };

        CrashState& state() {
            static CrashState s;
            return s;
        }
        std::mutex& noteMutex() {
            static std::mutex m;
            return m;
        }

        std::int64_t elapsedMs() {
            return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() -
                                                                         state().start)
                .count();
        }

        template <std::size_t N> void copyText(std::array<char, N>& to, std::string_view text) {
            const std::size_t size = std::min(text.size(), N - 1);
            std::memcpy(to.data(), text.data(), size);
            to[size] = '\0';
        }

        // --- Writing without the standard library ---

#ifdef _WIN32
        using File = HANDLE;
        bool isOpen(File file) {
            return file != INVALID_HANDLE_VALUE;
        }
        File openFile(const char* path) {
            return CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
        }
        void writeBytes(File file, const char* data, std::size_t size) {
            DWORD written = 0;
            WriteFile(file, data, static_cast<DWORD>(size), &written, nullptr);
        }
        void closeFile(File file) {
            CloseHandle(file);
        }
        void makeDirectory(const char* path) {
            CreateDirectoryA(path, nullptr);
        }
        unsigned long processId() {
            return GetCurrentProcessId();
        }
        bool isSeparator(char c) {
            return c == '/' || c == '\\';
        }
#else
        using File = int;
        bool isOpen(File file) {
            return file >= 0;
        }
        File openFile(const char* path) {
            return ::open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644); // NOLINT(*-vararg)
        }
        void writeBytes(File file, const char* data, std::size_t size) {
            while (size > 0) {
                const ssize_t written = ::write(file, data, size);
                if (written < 0 && errno == EINTR) continue;
                if (written <= 0) return;
                data += written;
                size -= static_cast<std::size_t>(written);
            }
        }
        void closeFile(File file) {
            ::close(file);
        }
        void makeDirectory(const char* path) {
            ::mkdir(path, 0755);
        }
        unsigned long processId() {
            return static_cast<unsigned long>(::getpid());
        }
        bool isSeparator(char c) {
            return c == '/';
        }
#endif

        // Text in fixed memory; what doesn't fit is cut
        template <std::size_t N> class Text {
        public:
            Text& operator<<(const char* text) {
                while (text && *text && m_size + 1 < N) m_data[m_size++] = *text++;
                m_data[m_size] = '\0';
                return *this;
            }
            Text& number(std::uint64_t value, int digits = 1) {
                std::array<char, 24> out{};
                std::size_t at = out.size() - 1;
                do {
                    out[--at] = static_cast<char>('0' + value % 10);
                    value /= 10;
                } while (value > 0 || static_cast<int>(out.size() - 1 - at) < digits);
                return *this << &out[at];
            }
            Text& hex(std::uint64_t value) {
                std::array<char, 24> out{};
                std::size_t at = out.size() - 1;
                do {
                    out[--at] = "0123456789abcdef"[value & 15U];
                    value >>= 4U;
                } while (value > 0);
                return *this << "0x" << &out[at];
            }
            const char* data() const { return m_data.data(); }
            char* data() { return m_data.data(); }
            std::size_t size() const { return m_size; }

        private:
            std::array<char, N> m_data{};
            std::size_t m_size = 0;
        };

        struct UtcTime {
            int year, month, day, hour, minute, second;
        };
        UtcTime utcNow() {
            // std::gmtime isn't allowed in a signal handler. Days to a date:
            // howardhinnant.github.io/date_algorithms
            const auto now = static_cast<std::int64_t>(std::time(nullptr));
            const std::int64_t shifted = now / 86400 + 719468; // Since 0000-03-01
            const std::int64_t era = shifted / 146097;
            const auto dayOfEra = static_cast<int>(shifted - era * 146097);
            const int yearOfEra = (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
            const int dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
            const int shiftedMonth = (5 * dayOfYear + 2) / 153;
            const int month = shiftedMonth < 10 ? shiftedMonth + 3 : shiftedMonth - 9;
            const auto seconds = static_cast<int>(now % 86400);
            return {static_cast<int>(yearOfEra + era * 400) + (month <= 2 ? 1 : 0),
                    month,
                    dayOfYear - (153 * shiftedMonth + 2) / 5 + 1,
                    seconds / 3600,
                    seconds / 60 % 60,
                    seconds % 60};
        }

        // --- The parts of a report ---

        const char* buildInfo() {
            return "miniGameEngine " MGE_VERSION_STRING
#ifdef NDEBUG
                   ", release"
#else
                   ", debug"
#endif
#if defined(_WIN32)
                   ", Windows"
#elif defined(__ANDROID__)
                   ", Android"
#elif defined(__APPLE__)
                   ", Apple"
#elif defined(__linux__)
                   ", Linux"
#endif
#if defined(__x86_64__) || defined(_M_X64)
                   " x86_64"
#elif defined(__aarch64__) || defined(_M_ARM64)
                   " arm64"
#endif
#if defined(__VERSION__)
                   ", compiler " __VERSION__
#elif defined(_MSC_VER)
                   ", compiler MSVC"
#endif
                ;
        }

        // "  3 /path/of/the/program +0x1234 name": the address in the file, as addr2line, atos and lld want
        // it
        void writeFrame(File file, int index, const void* address) {
            Text<kPathSize + 512> line;
            line << (index < 10 ? "  " : " ");
            line.number(static_cast<std::uint64_t>(index)) << " ";
#if defined(_WIN32)
            HMODULE module = nullptr;
            std::array<char, kPathSize> name{};
            const auto at = reinterpret_cast<std::uintptr_t>(address);
            if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                       GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                   static_cast<LPCSTR>(address), &module) &&
                GetModuleFileNameA(module, name.data(), static_cast<DWORD>(name.size() - 1)) > 0)
                line << name.data() << " +";
            else
                line << "? ";
            line.hex(at - reinterpret_cast<std::uintptr_t>(module));
#elif defined(MGE_HAS_BACKTRACE)
            Dl_info info{};
            const auto at = reinterpret_cast<std::uintptr_t>(address);
            if (::dladdr(address, &info) != 0 && info.dli_fname) {
                auto base = reinterpret_cast<std::uintptr_t>(info.dli_fbase);
#if defined(__linux__)
                // Programs that aren't position independent have their addresses as they are
                if (static_cast<const ElfW(Ehdr)*>(info.dli_fbase)->e_type == ET_EXEC) base = 0;
#endif
                const bool relative = info.dli_fname[0] != '/' && state().program[0] != '\0';
                line << (relative ? state().program.data() : info.dli_fname) << " +";
                line.hex(at - base);
                if (info.dli_sname) line << " " << info.dli_sname;
            } else {
                line << "? ";
                line.hex(at);
            }
#else
            line.hex(reinterpret_cast<std::uintptr_t>(address));
#endif
            line << "\n";
            writeBytes(file, line.data(), line.size());
        }

        void writeStack(File file) {
            std::array<void*, kMaxFrames> frames{};
            int count = 0;
#if defined(_WIN32)
            count = CaptureStackBackTrace(0, kMaxFrames, frames.data(), nullptr);
#elif defined(MGE_HAS_BACKTRACE)
            count = ::backtrace(frames.data(), kMaxFrames);
#endif
            if (count == 0) {
                constexpr std::string_view kNone = "  (not available on this platform)\n";
                writeBytes(file, kNone.data(), kNone.size());
            }
            for (int i = 0; i < count; i++) writeFrame(file, i, frames[static_cast<std::size_t>(i)]);
        }

        // Also from signal handlers. path: where it was written
        bool writeReport(std::string_view reason, Text<kPathSize>& path) {
            CrashState& s = state();
            const UtcTime utc = utcNow();
            path << s.directory.data();
            // The folder and those above it
            for (std::size_t i = 1; i <= path.size(); i++) {
                char& c = path.data()[i];
                if (c != '\0' && !isSeparator(c)) continue;
                const char separator = c;
                c = '\0';
                makeDirectory(path.data());
                c = separator;
            }
            const auto part = [](int value) { return static_cast<std::uint64_t>(value); };
            path << "/crash-";
            path.number(part(utc.year), 4).number(part(utc.month), 2).number(part(utc.day), 2) << "-";
            path.number(part(utc.hour), 2).number(part(utc.minute), 2).number(part(utc.second), 2) << "-";
            path.number(processId()) << "-";
            path.number(part(s.count.fetch_add(1)), 2) << ".txt";
            const File file = openFile(path.data());
            if (!isOpen(file)) return false;

            Text<2048> head;
            head << "Crash report of " << (s.application[0] ? s.application.data() : "a game")
                 << "\n\nReason: ";
            writeBytes(file, head.data(), head.size());
            writeBytes(file, reason.data(), reason.size());
            const auto milliseconds = static_cast<std::uint64_t>(std::max<std::int64_t>(elapsedMs(), 0));
            Text<2048> facts;
            facts << "\nTime: ";
            facts.number(part(utc.year), 4) << "-";
            facts.number(part(utc.month), 2) << "-";
            facts.number(part(utc.day), 2) << " ";
            facts.number(part(utc.hour), 2) << ":";
            facts.number(part(utc.minute), 2) << ":";
            facts.number(part(utc.second), 2) << " UTC, ";
            facts.number(milliseconds / 1000) << ".";
            facts.number(milliseconds % 1000, 3) << " s after the start\nBuild: " << buildInfo() << "\n";
            writeBytes(file, facts.data(), facts.size());
            for (const auto& note : s.notes) {
                if (note[0] == '\0') continue;
                writeBytes(file, note.data(), std::strlen(note.data()));
                writeBytes(file, "\n", 1);
            }

            constexpr std::string_view kStack = "\nStack:\n";
            writeBytes(file, kStack.data(), kStack.size());
            writeStack(file);

            constexpr std::string_view kMessages = "\nLast messages:\n";
            writeBytes(file, kMessages.data(), kMessages.size());
            const std::uint32_t next = s.nextLine.load();
            for (std::uint32_t i = next < kLogLines ? 0 : next - kLogLines; i != next; i++) {
                const auto& line = s.lines[i % kLogLines];
                writeBytes(file, line.data(), ::strnlen(line.data(), kLineSize));
                writeBytes(file, "\n", 1);
            }
            closeFile(file);
            s.reportedAt = elapsedMs();
            return true;
        }

        bool justReported() {
            const std::int64_t at = state().reportedAt;
            return at >= 0 && static_cast<double>(elapsedMs() - at) < kSameDeath * 1000.0;
        }

        void tellWhere(const char* path) {
            Text<kPathSize + 64> text;
            text << "Crash report: " << path << "\n";
#ifdef _WIN32
            writeBytes(GetStdHandle(STD_ERROR_HANDLE), text.data(), text.size());
#else
            writeBytes(STDERR_FILENO, text.data(), text.size());
#endif
        }

        // --- What ends a program ---

        void reportCrash(std::string_view reason) {
            if (state().writing.exchange(true)) return;
            Text<kPathSize> path;
            if (writeReport(reason, path)) tellWhere(path.data());
            state().writing = false;
        }

        struct SignalName {
            int number;
            const char* name;
        };
#ifdef _WIN32
        LPTOP_LEVEL_EXCEPTION_FILTER oldFilter = nullptr;

        constexpr DWORD kCppException = 0xE06D7363; // Of the Visual C++ runtime

        // What a C++ exception that nobody caught says; nullptr if it isn't a std::exception. The runtime of
        // Visual C++ gets here before std::terminate(), where std::current_exception() would tell. It
        // describes the type of the exception with these tables, whose addresses are relative to the module.
        const char* whatOf(const EXCEPTION_RECORD& record) {
            struct ThrowInfo {
                std::uint32_t attributes, unwind, forwardCompatible, types;
            };
            struct Type {
                std::uint32_t properties, descriptor;
                std::int32_t offset, virtualBase, virtualOffset;
            };
            if (record.NumberParameters < 3) return nullptr;
            const ULONG_PTR module = record.NumberParameters > 3 ? record.ExceptionInformation[3] : 0;
            const auto* info = reinterpret_cast<const ThrowInfo*>(record.ExceptionInformation[2]);
            if (!info || info->types == 0) return nullptr;
            // How many, and that many addresses: the type itself and those it derives from
            const auto* types = reinterpret_cast<const std::uint32_t*>(module + info->types);
            for (std::uint32_t i = 0; i < types[0]; i++) {
                const auto* type = reinterpret_cast<const Type*>(module + types[i + 1]);
                const char* name =
                    reinterpret_cast<const char*>(module + type->descriptor + 2 * sizeof(void*));
                if (std::strcmp(name, ".?AVexception@std@@") != 0 || type->virtualBase >= 0) continue;
                const auto* object =
                    reinterpret_cast<const char*>(record.ExceptionInformation[1]) + type->offset;
                return reinterpret_cast<const std::exception*>(object)->what();
            }
            return nullptr;
        }

        LONG WINAPI onSystemException(EXCEPTION_POINTERS* exception) {
            const EXCEPTION_RECORD& record = *exception->ExceptionRecord;
            if (record.ExceptionCode == kCppException) {
                Text<512> reason;
                const char* what = whatOf(record);
                reason << "exception that nobody caught" << (what ? ": " : ", not a std::exception");
                if (what) reason << what;
                if (!justReported()) reportCrash({reason.data(), reason.size()});
                return oldFilter ? oldFilter(exception) : EXCEPTION_CONTINUE_SEARCH;
            }
            Text<256> reason;
            reason << "exception ";
            reason.hex(record.ExceptionCode);
            switch (record.ExceptionCode) {
            case EXCEPTION_ACCESS_VIOLATION: reason << " (invalid memory access)"; break;
            case EXCEPTION_STACK_OVERFLOW: reason << " (stack overflow)"; break;
            case EXCEPTION_INT_DIVIDE_BY_ZERO: reason << " (division by zero)"; break;
            case EXCEPTION_ILLEGAL_INSTRUCTION: reason << " (illegal instruction)"; break;
            default: break;
            }
            if (record.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record.NumberParameters >= 2) {
                reason << " at ";
                reason.hex(record.ExceptionInformation[1]);
            }
            if (!justReported()) reportCrash({reason.data(), reason.size()});
            return oldFilter ? oldFilter(exception) : EXCEPTION_CONTINUE_SEARCH;
        }

        void(__cdecl* oldAbort)(int) = SIG_DFL;
        void __cdecl onAbort(int number) {
            if (!justReported()) reportCrash("abort()");
            std::signal(SIGABRT, oldAbort); // abort() goes on after this returns
            if (oldAbort != SIG_DFL && oldAbort != SIG_IGN) oldAbort(number);
        }

        void installSignals() {
            oldFilter = SetUnhandledExceptionFilter(onSystemException);
            ULONG reserve = 64 * 1024; // For the report of a stack overflow
            SetThreadStackGuarantee(&reserve);
            oldAbort = std::signal(SIGABRT, onAbort);
        }
        void removeSignals() {
            SetUnhandledExceptionFilter(oldFilter);
            std::signal(SIGABRT, oldAbort);
        }
#else
        constexpr std::array<SignalName, 5> kSignals{{{SIGSEGV, "SIGSEGV, invalid memory access"},
                                                      {SIGBUS, "SIGBUS, invalid memory access"},
                                                      {SIGILL, "SIGILL, illegal instruction"},
                                                      {SIGFPE, "SIGFPE, invalid arithmetic"},
                                                      {SIGABRT, "SIGABRT, abort()"}}};
        std::array<struct sigaction, kSignals.size()> oldActions{};
        // The report of a stack overflow can't use the stack (of the main thread; others have none)
        alignas(16) std::array<char, 64 * 1024> signalStack{};

        void onSignal(int number, siginfo_t* info, void* /*context*/) {
            const int error = errno;
            std::size_t index = 0;
            while (index + 1 < kSignals.size() && kSignals[index].number != number) index++;
            Text<256> reason;
            reason << "signal ";
            reason.number(static_cast<std::uint64_t>(number)) << " (" << kSignals[index].name << ")";
            const bool fault =
                info && info->si_code > 0 && number != SIGABRT; // Not sent by kill() or raise()
            if (fault) {
                reason << " at ";
                reason.hex(reinterpret_cast<std::uintptr_t>(info->si_addr));
            }
            if (!(number == SIGABRT && justReported())) reportCrash({reason.data(), reason.size()});
            // As if nobody had been here: the same instruction fails again with the handler of before
            ::sigaction(number, &oldActions[index], nullptr);
            errno = error;
            if (!fault) ::raise(number);
        }

        void installSignals() {
#ifdef MGE_HAS_BACKTRACE
            void* frame = nullptr;
            ::backtrace(&frame, 1); // The first call loads a library, which a signal handler can't do
#endif
            stack_t current{};
            if (::sigaltstack(nullptr, &current) == 0 && (current.ss_flags & SS_DISABLE) != 0) {
                stack_t stack{};
                stack.ss_sp = signalStack.data();
                stack.ss_size = signalStack.size();
                ::sigaltstack(&stack, nullptr);
            }
            struct sigaction action{};
            action.sa_sigaction = onSignal;
            action.sa_flags = SA_SIGINFO | SA_ONSTACK;
            sigemptyset(&action.sa_mask);
            for (std::size_t i = 0; i < kSignals.size(); i++)
                ::sigaction(kSignals[i].number, &action, &oldActions[i]);
        }
        void removeSignals() {
            for (std::size_t i = 0; i < kSignals.size(); i++)
                ::sigaction(kSignals[i].number, &oldActions[i], nullptr);
        }
#endif

        void onTerminate() {
            std::string reason = "std::terminate";
            if (const std::exception_ptr exception = std::current_exception()) {
                try {
                    std::rethrow_exception(exception);
                } catch (const std::exception& e) {
                    reason = std::string("exception that nobody caught: ") + e.what();
                } catch (...) {
                    reason = "exception that nobody caught, not a std::exception";
                }
            }
            if (!justReported()) reportCrash(reason);
            if (state().oldTerminate) state().oldTerminate();
            std::abort();
        }

        // --- The last messages ---

        void onLog(const LogRecord& record) { // With the log's mutex
            CrashState& s = state();
            Text<kLineSize> line;
            const auto milliseconds = static_cast<std::uint64_t>(std::max(record.seconds, 0.0) * 1000.0);
            line << "[";
            line.number(milliseconds / 1000) << ".";
            line.number(milliseconds % 1000, 3) << "] [" << Log::levelName(record.level) << "] [";
            const auto add = [&line](std::string_view text) {
                std::array<char, kLineSize> part{};
                copyText(part, text);
                line << part.data();
            };
            add(record.category);
            line << "] ";
            add(record.message);
            const std::uint32_t at = s.nextLine.load();
            std::memcpy(s.lines[at % kLogLines].data(), line.data(), line.size() + 1);
            s.nextLine = at + 1;

            // Only the first one: those after it are often its consequences
            if (record.level != LogLevel::Fatal || s.fatalReported.exchange(true)) return;
            if (s.writing.exchange(true)) return;
            Text<kPathSize> path;
            const std::string reason = std::string("fatal error: ") + std::string(record.message);
            if (writeReport(reason, path)) tellWhere(path.data());
            s.writing = false;
        }

        std::string safePath(const std::filesystem::path& path) {
            std::error_code error;
            const std::filesystem::path absolute =
                std::filesystem::absolute(path, error); // The game may change it
            return (error ? path : absolute).string();
        }

        void deleteOld(const std::filesystem::path& directory, int keep) {
            const std::vector<std::filesystem::path> reports = findCrashReports(directory);
            for (std::size_t i = static_cast<std::size_t>(keep); i < reports.size(); i++) {
                std::error_code error;
                std::filesystem::remove(reports[i], error);
            }
        }
    } // namespace

    bool installCrashReports(const CrashReportSettings& settings) {
        std::filesystem::path directory = settings.directory;
        if (const char* env = std::getenv("MGE_CRASH_DIR"); env && *env) directory = env;
        if (directory.empty()) return false;
        std::string text = safePath(directory);
        while (text.size() > 1 && isSeparator(text.back())) text.pop_back();
        if (text.size() + 64 > kPathSize) {
            MGE_LOG_WARN("Crash", "The path for crash reports is too long: ", text);
            return false;
        }
        removeCrashReports();
        CrashState& s = state();
        copyText(s.directory, text);
        copyText(s.application, settings.application);
#ifdef __linux__
        std::error_code error;
        copyText(s.program, std::filesystem::read_symlink("/proc/self/exe", error).string());
#endif
        s.fatalReported = false;
        s.reportedAt = -1;
        if (settings.maxReports > 0) deleteOld(directory, settings.maxReports);
        s.oldTerminate = std::set_terminate(onTerminate);
        s.signals = settings.signals;
        if (s.signals) installSignals();
        Log::setObserver(onLog);
        s.installed = true;
        return true;
    }

    void removeCrashReports() {
        CrashState& s = state();
        if (!s.installed.exchange(false)) return;
        Log::setObserver(nullptr);
        if (s.signals) removeSignals();
        std::set_terminate(s.oldTerminate);
        s.nextLine = 0;
    }

    bool crashReportsInstalled() {
        return state().installed;
    }

    void setCrashNote(std::string_view key, std::string_view value) {
        if (key.empty()) return;
        const std::lock_guard<std::mutex> lock(noteMutex());
        const std::string start = std::string(key) + ": ";
        std::array<char, kLineSize>* free = nullptr;
        for (auto& note : state().notes) {
            if (std::string_view(note.data()).substr(0, start.size()) == start) {
                free = &note;
                break;
            }
            if (note[0] == '\0' && !free) free = &note;
        }
        if (!free) return;
        std::string line = value.empty() ? std::string() : start + std::string(value);
        std::replace(line.begin(), line.end(), '\n', ' ');
        copyText(*free, line);
    }

    std::filesystem::path writeCrashReport(std::string_view reason) {
        CrashState& s = state();
        if (!s.installed || s.writing.exchange(true)) return {};
        Text<kPathSize> path;
        const bool written = writeReport(reason, path);
        s.writing = false;
        if (!written) return {};
        MGE_LOG_INFO("Crash", "Report: ", path.data());
        return path.data();
    }

    std::vector<std::filesystem::path> findCrashReports(const std::filesystem::path& directory) {
        std::vector<std::filesystem::path> found;
        std::error_code error;
        for (std::filesystem::directory_iterator it(directory, error), end; !error && it != end;
             it.increment(error)) {
            const std::string name = it->path().filename().string();
            if (name.rfind("crash-", 0) == 0 && it->path().extension() == ".txt") found.push_back(it->path());
        }
        std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return b < a; });
        return found;
    }

} // namespace mge

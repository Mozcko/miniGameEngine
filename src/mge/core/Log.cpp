#include <mge/core/Log.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>

#ifdef __ANDROID__
#include <android/log.h>
#endif

namespace mge {

    namespace {
        // Global logger state. Always accessed under the mutex.
        struct LogState {
            std::mutex mutex;
#ifdef NDEBUG
            LogLevel minLevel = LogLevel::Info;
#else
            LogLevel minLevel = LogLevel::Trace;
#endif
            LogFormat format = LogFormat::Text;
            LogSink sink;
            void (*observer)(const LogRecord&) = nullptr;
            AssertHandler assertHandler;
            std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();

            // The MGE_LOG_FORMAT environment variable is read once, at startup.
            LogState() {
                if (const char* env = std::getenv("MGE_LOG_FORMAT");
                    env != nullptr && std::string(env) == "json")
                    format = LogFormat::Json;
            }
        };

        LogState& state() {
            static LogState s; // Constructed on first use (avoids static initialization order issues)
            return s;
        }

        const char* levelNameLower(LogLevel level) {
            switch (level) {
            case LogLevel::Trace: return "trace";
            case LogLevel::Debug: return "debug";
            case LogLevel::Info: return "info";
            case LogLevel::Warn: return "warn";
            case LogLevel::Error: return "error";
            case LogLevel::Fatal: return "fatal";
            case LogLevel::Off: return "off";
            }
            return "?";
        }

        // Appends s as a JSON string literal: quotes, backslashes and control characters are
        // escaped, everything else (including UTF-8) is copied as is. Hand-written instead of
        // mge::json::write to keep headless binaries small (size budget).
        void appendJsonString(std::string& out, std::string_view s) {
            out += '"';
            for (const char c : s) {
                switch (c) {
                case '"': out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                default:
                    if (static_cast<unsigned char>(c) < 0x20) {
                        char escaped[8];
                        std::snprintf(escaped, sizeof(escaped), "\\u%04x", static_cast<unsigned>(c));
                        out += escaped;
                    } else {
                        out += c;
                    }
                }
            }
            out += '"';
        }

        // One JSON object per line, keys in sorted order: category, level, message, t.
        std::string formatJsonRecord(const LogRecord& record) {
            std::string line = "{\"category\":";
            appendJsonString(line, record.category);
            line.append(",\"level\":\"").append(levelNameLower(record.level)).append("\",\"message\":");
            appendJsonString(line, record.message);
            char seconds[40];
            std::snprintf(seconds, sizeof(seconds), ",\"t\":%.17g}", record.seconds);
            line += seconds;
            return line;
        }

        std::string formatTextRecord(const LogRecord& record) {
            // snprintf instead of iostreams keeps headless binaries small (size budget).
            char prefix[48];
            const int length = std::snprintf(prefix, sizeof(prefix), "[%9.3f] [%-5s] [", record.seconds,
                                             Log::levelName(record.level));
            const std::size_t used =
                length > 0 ? std::min(static_cast<std::size_t>(length), sizeof(prefix) - 1) : 0;
            std::string line(prefix, used);
            line.append(record.category).append("] ").append(record.message);
            return line;
        }

        // Caller must hold the log mutex.
        std::string formatRecordLocked(const LogRecord& record) {
            return state().format == LogFormat::Json ? formatJsonRecord(record) : formatTextRecord(record);
        }

#ifdef __ANDROID__
        // Nobody sees the stderr of an app: `adb logcat -s mge` shows this
        void writeToStderr(const LogRecord& record) {
            int priority = ANDROID_LOG_DEBUG;
            switch (record.level) {
            case LogLevel::Trace: priority = ANDROID_LOG_VERBOSE; break;
            case LogLevel::Info: priority = ANDROID_LOG_INFO; break;
            case LogLevel::Warn: priority = ANDROID_LOG_WARN; break;
            case LogLevel::Error: priority = ANDROID_LOG_ERROR; break;
            case LogLevel::Fatal: priority = ANDROID_LOG_FATAL; break;
            case LogLevel::Debug:
            case LogLevel::Off: break;
            }
            __android_log_write(priority, "mge", formatRecordLocked(record).c_str());
        }
#else
        void writeToStderr(const LogRecord& record) {
            std::fprintf(stderr, "%s\n", formatRecordLocked(record).c_str());
            std::fflush(stderr);
        }
#endif
    }

    void Log::setMinLevel(LogLevel level) {
        std::lock_guard<std::mutex> lock(state().mutex);
        state().minLevel = level;
    }

    LogLevel Log::getMinLevel() {
        std::lock_guard<std::mutex> lock(state().mutex);
        return state().minLevel;
    }

    bool Log::isEnabled(LogLevel level) {
        return level != LogLevel::Off && level >= getMinLevel();
    }

    void Log::setSink(LogSink sink) {
        std::lock_guard<std::mutex> lock(state().mutex);
        state().sink = std::move(sink);
    }

    void Log::setObserver(void (*observer)(const LogRecord&)) {
        std::lock_guard<std::mutex> lock(state().mutex);
        state().observer = observer;
    }

    void Log::setLogFormat(LogFormat format) {
        std::lock_guard<std::mutex> lock(state().mutex);
        state().format = format;
    }

    LogFormat Log::getLogFormat() {
        std::lock_guard<std::mutex> lock(state().mutex);
        return state().format;
    }

    std::string Log::formatRecord(const LogRecord& record) {
        std::lock_guard<std::mutex> lock(state().mutex);
        return formatRecordLocked(record);
    }

    void Log::write(LogLevel level, std::string_view category, std::string_view message) {
        std::lock_guard<std::mutex> lock(state().mutex);
        std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - state().start;
        LogRecord record{level, category, message, elapsed.count()};
        if (state().sink)
            state().sink(record);
        else
            writeToStderr(record);
        if (state().observer) state().observer(record);
    }

    const char* Log::levelName(LogLevel level) {
        switch (level) {
        case LogLevel::Trace: return "TRACE";
        case LogLevel::Debug: return "DEBUG";
        case LogLevel::Info: return "INFO";
        case LogLevel::Warn: return "WARN";
        case LogLevel::Error: return "ERROR";
        case LogLevel::Fatal: return "FATAL";
        case LogLevel::Off: return "OFF";
        }
        return "?";
    }

    void Log::setAssertHandler(AssertHandler handler) {
        std::lock_guard<std::mutex> lock(state().mutex);
        state().assertHandler = std::move(handler);
    }

    void Log::assertFailed(const char* expression, const char* file, int line, const std::string& message) {
        write(LogLevel::Fatal, "Assert",
              format("Assertion failed '", expression, "' at ", file, ":", line, message.empty() ? "" : " - ",
                     message));

        AssertHandler handler;
        {
            std::lock_guard<std::mutex> lock(state().mutex);
            handler = state().assertHandler;
        }
        if (handler)
            handler(expression, file, line, message);
        else
            std::abort();
    }

    bool Log::verify(bool condition, const char* expression, const char* file, int line,
                     const std::string& message) {
        if (!condition) {
            write(LogLevel::Error, "Verify",
                  format("Failed '", expression, "' at ", file, ":", line, message.empty() ? "" : " - ",
                         message));
        }
        return condition;
    }
}

#include <mge/core/Log.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>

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

        // Same escaping as mge::json::write (kept local so every binary that logs doesn't
        // link the JSON parser/writer): quotes, backslashes and control characters are
        // escaped, valid UTF-8 is kept as is.
        void appendJsonString(std::string& out, std::string_view s) {
            out += '"';
            for (const char c : s) {
                switch (c) {
                case '"': out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                case '\b': out += "\\b"; break;
                case '\f': out += "\\f"; break;
                default:
                    if (static_cast<unsigned char>(c) < 0x20) {
                        char buf[8];
                        std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                        out += buf;
                    } else {
                        out += c;
                    }
                }
            }
            out += '"';
        }

        // One JSON object per line, keys in the same (sorted) order json::write uses.
        std::string formatJsonRecord(const LogRecord& record) {
            std::string out = "{\"category\":";
            appendJsonString(out, record.category);
            out += ",\"level\":\"";
            out += levelNameLower(record.level);
            out += "\",\"message\":";
            appendJsonString(out, record.message);
            char seconds[32];
            std::snprintf(seconds, sizeof(seconds), ",\"t\":%.17g}", record.seconds);
            out += seconds;
            return out;
        }

        std::string formatTextRecord(const LogRecord& record) {
            char prefix[64];
            std::snprintf(prefix, sizeof(prefix), "[%9.3f] [%-5s] [", record.seconds,
                          Log::levelName(record.level));
            std::string out = prefix;
            out += record.category;
            out += "] ";
            out += record.message;
            return out;
        }

        // Caller must hold the log mutex.
        std::string formatRecordLocked(const LogRecord& record) {
            return state().format == LogFormat::Json ? formatJsonRecord(record) : formatTextRecord(record);
        }

        void writeToStderr(const LogRecord& record) {
            std::fprintf(stderr, "%s\n", formatRecordLocked(record).c_str());
            std::fflush(stderr);
        }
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

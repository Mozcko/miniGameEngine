#pragma once

#include <mge/core/Json.h>

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace mge::narrative {

    // Bounded playtest trace for bug reports (#415): the last `capacity` story events. Each entry is one JSON
    // object with the keys of MGE_LOG_FORMAT=json records (t, level, category, message) plus "kind" and
    // "data", so the two streams can be merged and sorted by t.
    class NarrativeTrace {
    public:
        struct Entry {
            double t = 0.0;
            std::string kind; // "yarn.set", "yarn.line", "camera.cut", "hotspot.rejected", "audio.cue", …
            std::string message;
            json::Value data;
        };

        explicit NarrativeTrace(std::size_t capacity = 512) : m_capacity(capacity == 0 ? 1 : capacity) {}

        void record(double t, std::string kind, std::string message, json::Value data = {});
        // Shorthands for the common events
        void yarnVariable(double t, const std::string& name, const json::Value& value);
        void yarnLine(double t, const std::string& node, const std::string& lineId);
        void cameraCut(double t, const std::string& zone);
        void hotspotRejected(double t, const std::string& hotspot, const std::string& reason);
        void audioCue(double t, const std::string& id);

        std::size_t size() const { return m_count; }
        std::size_t capacity() const { return m_capacity; }
        std::size_t dropped() const { return m_dropped; } // Overwritten by newer entries
        std::vector<Entry> entries() const;               // Oldest first
        void clear();

        static json::Value toJson(const Entry& entry);
        std::string toJsonLines() const; // One object per line, oldest first
        bool writeFile(const std::filesystem::path& path) const;

    private:
        std::size_t m_capacity;
        std::vector<Entry> m_ring;
        std::size_t m_next = 0;
        std::size_t m_count = 0;
        std::size_t m_dropped = 0;
    };

} // namespace mge::narrative

#include <mge/narrative/NarrativeTrace.h>

#include <fstream>

namespace mge::narrative {

    void NarrativeTrace::record(double t, std::string kind, std::string message, json::Value data) {
        Entry entry{t, std::move(kind), std::move(message), std::move(data)};
        if (m_ring.size() < m_capacity) {
            m_ring.push_back(std::move(entry));
        } else {
            m_ring[m_next] = std::move(entry);
            ++m_dropped;
        }
        m_next = (m_next + 1) % m_capacity;
        if (m_count < m_capacity) ++m_count;
    }

    void NarrativeTrace::yarnVariable(double t, const std::string& name, const json::Value& value) {
        record(t, "yarn.set", "$" + name + " = " + json::write(value),
               json::Value::Object{{"name", name}, {"value", value}});
    }
    void NarrativeTrace::yarnLine(double t, const std::string& node, const std::string& lineId) {
        record(t, "yarn.line", node + " " + lineId, json::Value::Object{{"node", node}, {"line", lineId}});
    }
    void NarrativeTrace::cameraCut(double t, const std::string& zone) {
        record(t, "camera.cut", "cut to " + zone, json::Value::Object{{"zone", zone}});
    }
    void NarrativeTrace::hotspotRejected(double t, const std::string& hotspot, const std::string& reason) {
        record(t, "hotspot.rejected", hotspot + ": " + reason,
               json::Value::Object{{"hotspot", hotspot}, {"reason", reason}});
    }
    void NarrativeTrace::audioCue(double t, const std::string& id) {
        record(t, "audio.cue", id, json::Value::Object{{"id", id}});
    }

    std::vector<NarrativeTrace::Entry> NarrativeTrace::entries() const {
        std::vector<Entry> out;
        out.reserve(m_count);
        const std::size_t start = m_ring.size() < m_capacity ? 0 : m_next;
        for (std::size_t i = 0; i < m_ring.size(); ++i) out.push_back(m_ring[(start + i) % m_ring.size()]);
        return out;
    }

    void NarrativeTrace::clear() {
        m_ring.clear();
        m_next = m_count = m_dropped = 0;
    }

    json::Value NarrativeTrace::toJson(const Entry& entry) {
        json::Value::Object o;
        o["t"] = entry.t;
        o["level"] = "trace";
        o["category"] = "Narrative";
        o["kind"] = entry.kind;
        o["message"] = entry.message;
        if (!entry.data.isNull()) o["data"] = entry.data;
        return o;
    }

    std::string NarrativeTrace::toJsonLines() const {
        std::string out;
        for (const Entry& entry : entries()) {
            out += json::write(toJson(entry));
            out += '\n';
        }
        return out;
    }

    bool NarrativeTrace::writeFile(const std::filesystem::path& path) const {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        if (!file) return false;
        file << toJsonLines();
        return static_cast<bool>(file);
    }

} // namespace mge::narrative

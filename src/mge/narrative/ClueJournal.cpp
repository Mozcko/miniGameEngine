#include <mge/narrative/ClueJournal.h>

#include <algorithm>

namespace mge::narrative {

    namespace {
        bool contains(const std::vector<std::string>& list, const std::string& id) {
            return std::find(list.begin(), list.end(), id) != list.end();
        }
        std::vector<std::string> sortedUnique(std::vector<std::string> ids) {
            std::sort(ids.begin(), ids.end());
            ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
            return ids;
        }
    } // namespace

    void ClueJournal::defineClue(ClueDesc clue) {
        for (ClueDesc& existing : m_clues)
            if (existing.id == clue.id) {
                existing = std::move(clue);
                return;
            }
        m_clues.push_back(std::move(clue));
    }

    void ClueJournal::defineDeduction(DeductionDesc deduction) {
        deduction.clues = sortedUnique(std::move(deduction.clues));
        for (DeductionDesc& existing : m_deductionDefs)
            if (existing.id == deduction.id) {
                existing = std::move(deduction);
                return;
            }
        m_deductionDefs.push_back(std::move(deduction));
    }

    const ClueDesc* ClueJournal::clue(const std::string& id) const {
        for (const ClueDesc& c : m_clues)
            if (c.id == id) return &c;
        return nullptr;
    }

    const DeductionDesc* ClueJournal::deduction(const std::string& id) const {
        for (const DeductionDesc& d : m_deductionDefs)
            if (d.id == id) return &d;
        return nullptr;
    }

    bool ClueJournal::discover(const std::string& clueId) {
        const ClueDesc* c = clue(clueId);
        if (!c || !allowed(c->protagonist) || hasClue(clueId)) return false;
        m_discovered.push_back(clueId);
        return true;
    }

    bool ClueJournal::hasClue(const std::string& clueId) const {
        return contains(m_discovered, clueId);
    }

    bool ClueJournal::hasDeduction(const std::string& deductionId) const {
        return contains(m_deductions, deductionId);
    }

    std::optional<std::string> ClueJournal::combine(const std::vector<std::string>& clueIds) {
        const std::vector<std::string> wanted = sortedUnique(clueIds);
        for (const std::string& id : wanted)
            if (!hasClue(id)) return std::nullopt;
        for (const DeductionDesc& d : m_deductionDefs) {
            if (d.clues != wanted || !allowed(d.protagonist)) continue;
            if (!hasDeduction(d.id)) m_deductions.push_back(d.id);
            return d.id;
        }
        return std::nullopt;
    }

    std::vector<std::string> ClueJournal::availableDeductions() const {
        std::vector<std::string> out;
        for (const DeductionDesc& d : m_deductionDefs) {
            if (hasDeduction(d.id) || !allowed(d.protagonist) || d.clues.empty()) continue;
            if (std::all_of(d.clues.begin(), d.clues.end(), [&](const std::string& c) { return hasClue(c); }))
                out.push_back(d.id);
        }
        return out;
    }

    json::Value ClueJournal::toJson() const {
        json::Value::Object object;
        object["format"] = "mge-clue-journal";
        object["version"] = 1;
        object["protagonist"] = m_protagonist;
        json::Value::Array clues(m_discovered.begin(), m_discovered.end());
        json::Value::Array deductions(m_deductions.begin(), m_deductions.end());
        object["clues"] = std::move(clues);
        object["deductions"] = std::move(deductions);
        return object;
    }

    bool ClueJournal::fromJson(const json::Value& value) {
        if (!value.isObject() || value.string("format") != "mge-clue-journal") return false;
        clearProgress();
        m_protagonist = value.string("protagonist");
        for (const json::Value& c : value["clues"].asArray())
            if (c.isString() && clue(c.asString()) && !hasClue(c.asString()))
                m_discovered.push_back(c.asString());
        for (const json::Value& d : value["deductions"].asArray())
            if (d.isString() && deduction(d.asString()) && !hasDeduction(d.asString()))
                m_deductions.push_back(d.asString());
        return true;
    }

    void ClueJournal::clearProgress() {
        m_discovered.clear();
        m_deductions.clear();
    }

} // namespace mge::narrative

#pragma once

#include <mge/core/Json.h>

#include <optional>
#include <string>
#include <vector>

namespace mge::narrative {

    // A clue the player can find. `protagonist` limits it to one playable character ("david", "rivas"…);
    // empty = any.
    struct ClueDesc {
        std::string id;
        std::string title;
        std::string description;
        std::string protagonist;
    };

    // A deduction made by combining clues (order does not matter; the set must match exactly)
    struct DeductionDesc {
        std::string id;
        std::string title;
        std::vector<std::string> clues;
        std::string protagonist; // Empty = any
    };

    // Discovered clues and deductions for an investigation (#412). Deterministic and headless; the
    // definitions are data the game registers, the progress is saved with toJson/fromJson.
    class ClueJournal {
    public:
        void defineClue(ClueDesc clue);
        void defineDeduction(DeductionDesc deduction);
        const ClueDesc* clue(const std::string& id) const;
        const DeductionDesc* deduction(const std::string& id) const;

        // Active protagonist: clues and deductions of other protagonists can't be discovered or made
        void setProtagonist(std::string protagonist) { m_protagonist = std::move(protagonist); }
        const std::string& protagonist() const { return m_protagonist; }

        // Returns true when the clue is newly discovered (unknown ids, other protagonists' clues: false)
        bool discover(const std::string& clueId);
        bool hasClue(const std::string& clueId) const;
        const std::vector<std::string>& discovered() const { return m_discovered; } // In discovery order

        // Tries a combination of discovered clues: the matching deduction's id (also when already made), or
        // nothing. A newly made deduction is appended to deductions().
        std::optional<std::string> combine(const std::vector<std::string>& clueIds);
        bool hasDeduction(const std::string& deductionId) const;
        const std::vector<std::string>& deductions() const { return m_deductions; }
        // Deductions whose clues are all discovered but which have not been made yet (hint systems)
        std::vector<std::string> availableDeductions() const;

        // Progress only (protagonist, discovered clues, deductions), not the definitions
        json::Value toJson() const;
        // Restores progress; unknown ids are dropped. Returns false if `value` is not a journal object.
        bool fromJson(const json::Value& value);
        void clearProgress();

    private:
        bool allowed(const std::string& protagonist) const {
            return protagonist.empty() || protagonist == m_protagonist;
        }

        std::vector<ClueDesc> m_clues;
        std::vector<DeductionDesc> m_deductionDefs;
        std::string m_protagonist;
        std::vector<std::string> m_discovered;
        std::vector<std::string> m_deductions;
    };

} // namespace mge::narrative

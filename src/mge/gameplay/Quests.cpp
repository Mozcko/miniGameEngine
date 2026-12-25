#include <mge/gameplay/Quests.h>

#include <mge/core/EventBus.h>
#include <mge/core/Log.h>
#include <mge/core/ecs/World.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <optional>
#include <utility>

namespace mge {

    namespace {
        constexpr std::array<const char*, 5> kStateNames{"inactive", "active", "done", "failed", "skipped"};
        constexpr float kLastBit = 1e-3f; // Of a step: what is left of a time after many of them

        std::optional<QuestState> stateFromName(std::string_view name) {
            const auto found = std::find(kStateNames.begin(), kStateNames.end(), name);
            return found == kStateNames.end()
                       ? std::nullopt
                       : std::optional(static_cast<QuestState>(found - kStateNames.begin()));
        }

        bool over(QuestState state) {
            return state != QuestState::Inactive && state != QuestState::Active;
        }

        // The objectives of the data, with what was there of each
        void align(QuestProgress& quest, const QuestDef& def) {
            std::vector<ObjectiveProgress> all;
            all.reserve(def.objectives.size());
            for (const ObjectiveDef& objective : def.objectives) {
                const ObjectiveProgress* before = quest.objective(objective.name);
                ObjectiveProgress& now = all.emplace_back(before ? *before : ObjectiveProgress{});
                now.name = objective.name;
                now.count = objective.count ? std::clamp(now.count, 0, objective.count->times) : 0;
                now.failures =
                    objective.failCount ? std::clamp(now.failures, 0, objective.failCount->times) : 0;
                now.left = std::clamp(now.left, 0.0f, objective.timeLimit);
                if (before && now.state == QuestState::Active && objective.timeLimit > 0.0f &&
                    now.left <= 0.0f) {
                    now.left = objective.timeLimit; // It didn't have one before
                }
            }
            quest.objectives = std::move(all);
        }

        bool anyHolds(const std::vector<QuestCondition>& conditions,
                      const std::map<std::string, DialogueValue, std::less<>>& variables) {
            return std::any_of(conditions.begin(), conditions.end(),
                               [&](const QuestCondition& condition) { return condition.holds(variables); });
        }
        bool allHold(const std::vector<QuestCondition>& conditions,
                     const std::map<std::string, DialogueValue, std::less<>>& variables) {
            return std::all_of(conditions.begin(), conditions.end(),
                               [&](const QuestCondition& condition) { return condition.holds(variables); });
        }

        json::Value toJson(const DialogueValue& value) {
            switch (value.type) {
            case DialogueValue::Type::Bool: return value.boolean;
            case DialogueValue::Type::String: return value.string;
            case DialogueValue::Type::Number: break;
            }
            return value.number;
        }
    } // namespace

    const char* questStateName(QuestState state) {
        return kStateNames[static_cast<std::size_t>(state)];
    }

    const ObjectiveProgress* QuestProgress::objective(std::string_view objective) const {
        const auto found =
            std::find_if(objectives.begin(), objectives.end(),
                         [objective](const ObjectiveProgress& other) { return other.name == objective; });
        return found == objectives.end() ? nullptr : &*found;
    }

    // --- The data ---

    void QuestLog::use(QuestLibrary library) {
        m_library = std::move(library);
        m_library.merge(m_added);
        refresh();
    }

    void QuestLog::use(Handle<QuestLibrary> library) {
        m_asset = std::move(library);
        m_assetVersion = 0;
        update(0.0f);
    }

    void QuestLog::add(const QuestLibrary& library) {
        m_added.merge(library);
        m_library.merge(library);
        refresh();
    }

    // From here on, the objectives of an active quest that the library has are those of the library
    void QuestLog::refresh() {
        for (QuestProgress& quest : m_quests) {
            const QuestDef* def = m_library.quest(quest.name);
            if (def && quest.state == QuestState::Active) {
                align(quest, *def);
            }
        }
        settle();
    }

    // --- What happens ---

    QuestProgress* QuestLog::active(std::string_view quest) {
        const auto found =
            std::find_if(m_quests.begin(), m_quests.end(), [quest](const QuestProgress& other) {
                return other.name == quest && other.state == QuestState::Active;
            });
        return found == m_quests.end() ? nullptr : &*found;
    }

    void QuestLog::emit(QuestEvent::Kind kind, const QuestProgress& quest,
                        const ObjectiveProgress* objective) {
        if (!m_events) {
            return;
        }
        QuestEvent event;
        event.kind = kind;
        event.quest = quest.name;
        if (objective) {
            event.objective = objective->name;
            const QuestDef* def = m_library.quest(quest.name);
            const ObjectiveDef* of = def ? def->objective(objective->name) : nullptr;
            event.count = objective->count;
            event.times = of && of->count ? of->count->times : 0;
        }
        m_events->emit(std::move(event));
    }

    void QuestLog::move(const QuestProgress& quest, ObjectiveProgress& objective, QuestState state) {
        using Kind = QuestEvent::Kind;
        const bool waited = objective.state == QuestState::Inactive;
        objective.state = state;
        switch (state) {
        case QuestState::Active: emit(Kind::Started, quest, &objective); break;
        case QuestState::Done: emit(Kind::Done, quest, &objective); break;
        case QuestState::Failed: emit(Kind::Failed, quest, &objective); break;
        case QuestState::Skipped:
            if (!waited) { // Nobody has heard of the others
                emit(Kind::Skipped, quest, &objective);
            }
            break;
        case QuestState::Inactive: break;
        }
    }

    void QuestLog::begin(const QuestDef& def) {
        QuestProgress& quest = m_quests.emplace_back();
        quest.name = def.name;
        align(quest, def);
        emit(QuestEvent::Kind::Started, quest, nullptr);
    }

    void QuestLog::end(QuestProgress& quest, QuestState state) {
        for (ObjectiveProgress& objective : quest.objectives) {
            if (!over(objective.state)) {
                move(quest, objective, QuestState::Skipped);
            }
        }
        quest.state = state;
        emit(state == QuestState::Done ? QuestEvent::Kind::Done : QuestEvent::Kind::Failed, quest, nullptr);
    }

    // Takes an objective further. True if something changed
    bool QuestLog::step(const ObjectiveDef& def, QuestProgress& quest, ObjectiveProgress& objective) {
        if (objective.state == QuestState::Inactive) {
            std::size_t right = 0; // As it has to be
            std::size_t wrong = 0; // It will never be
            const auto look = [&](const std::vector<std::string>& names, QuestState wanted) {
                for (const std::string& name : names) {
                    const ObjectiveProgress* before = quest.objective(name);
                    const QuestState now = before ? before->state : QuestState::Skipped;
                    right += now == wanted ? 1 : 0;
                    wrong += now != wanted && over(now) ? 1 : 0;
                }
            };
            look(def.after, QuestState::Done);
            look(def.afterFailed, QuestState::Failed);
            const std::size_t all = def.after.size() + def.afterFailed.size();
            if (right == all || (def.any && right > 0)) {
                objective.left = def.timeLimit;
                move(quest, objective, QuestState::Active);
                return true;
            }
            if (def.any ? wrong == all : wrong > 0) {
                move(quest, objective, QuestState::Skipped);
                return true;
            }
            return false;
        }
        if (objective.state != QuestState::Active) {
            return false;
        }
        if (anyHolds(def.failWhen, m_variables) ||
            (def.failCount && objective.failures >= def.failCount->times)) {
            move(quest, objective, QuestState::Failed);
            return true;
        }
        if ((def.count || !def.when.empty()) && (!def.count || objective.count >= def.count->times) &&
            allHold(def.when, m_variables)) {
            move(quest, objective, QuestState::Done);
            return true;
        }
        return false;
    }

    // Takes a quest as far as it goes. True if that is its end
    bool QuestLog::settle(const QuestDef& def, QuestProgress& quest) {
        const auto objectiveOf = [&quest](std::string_view name) {
            return const_cast<ObjectiveProgress*>(std::as_const(quest).objective(name));
        };
        if (anyHolds(def.failWhen, m_variables)) {
            end(quest, QuestState::Failed);
            return true;
        }
        for (bool more = true; more;) {
            more = false;
            for (std::size_t i = 0; i < def.objectives.size(); ++i) {
                const ObjectiveDef& objective = def.objectives[i];
                more |= step(objective, quest, quest.objectives[i]);
                if (quest.objectives[i].state != QuestState::Done) {
                    continue;
                }
                for (const std::string& name : objective.cancels) {
                    ObjectiveProgress* other = objectiveOf(name);
                    if (other && !over(other->state)) {
                        move(quest, *other, QuestState::Skipped);
                        more = true;
                    }
                }
            }
        }
        // Another way after a failure, that can still be taken or was
        const auto hasWayOut = [&](const std::string& failed) {
            for (std::size_t i = 0; i < def.objectives.size(); ++i) {
                const std::vector<std::string>& after = def.objectives[i].afterFailed;
                if (quest.objectives[i].state != QuestState::Skipped &&
                    std::find(after.begin(), after.end(), failed) != after.end()) {
                    return true;
                }
            }
            return false;
        };
        bool left = false;
        bool done = false;
        for (std::size_t i = 0; i < def.objectives.size(); ++i) {
            const QuestState state = quest.objectives[i].state;
            if (def.objectives[i].optional) {
                continue;
            }
            if (state == QuestState::Failed && !hasWayOut(def.objectives[i].name)) {
                end(quest, QuestState::Failed);
                return true;
            }
            left |= !over(state);
            done |= state == QuestState::Done;
        }
        if (!left) { // With nothing done, there was no way through
            end(quest, done ? QuestState::Done : QuestState::Failed);
        }
        return !left;
    }

    // Everything that follows from how things are now
    void QuestLog::settle() {
        for (bool more = true; more;) { // A quest starts or ends each time
            more = false;
            for (const auto& def : m_library.quests) {
                if (def.second.automatic && canStart(def.first)) {
                    begin(def.second);
                    more = true;
                }
            }
            for (QuestProgress& quest : m_quests) {
                const QuestDef* def =
                    quest.state == QuestState::Active ? m_library.quest(quest.name) : nullptr;
                more |= def && settle(*def, quest);
            }
        }
    }

    bool QuestLog::canStart(std::string_view quest) const {
        const QuestDef* def = m_library.quest(quest);
        return def && !find(quest) &&
               std::all_of(def->after.begin(), def->after.end(),
                           [this](const std::string& name) { return state(name) == QuestState::Done; }) &&
               allHold(def->when, m_variables);
    }

    bool QuestLog::start(std::string_view quest) {
        const QuestDef* def = m_library.quest(quest);
        if (!def) {
            MGE_LOG_WARN("Gameplay", "QuestLog::start: there is no quest \"", quest, "\"");
        }
        if (!canStart(quest)) {
            return false;
        }
        begin(*def);
        settle();
        return true;
    }

    bool QuestLog::finish(std::string_view quest, std::string_view objective, QuestState state) {
        QuestProgress* found = active(quest);
        if (!found) {
            return false;
        }
        if (objective.empty()) {
            end(*found, state);
        } else {
            auto* part = const_cast<ObjectiveProgress*>(std::as_const(*found).objective(objective));
            if (!part || part->state != QuestState::Active) {
                return false;
            }
            move(*found, *part, state);
        }
        settle();
        return true;
    }

    bool QuestLog::complete(std::string_view quest, std::string_view objective) {
        return finish(quest, objective, QuestState::Done);
    }

    bool QuestLog::fail(std::string_view quest, std::string_view objective) {
        return finish(quest, objective, QuestState::Failed);
    }

    bool QuestLog::reset(std::string_view quest) {
        const auto found = std::find_if(m_quests.begin(), m_quests.end(),
                                        [quest](const QuestProgress& other) { return other.name == quest; });
        if (found == m_quests.end()) {
            return false;
        }
        m_quests.erase(found);
        settle(); // It may start by itself
        return true;
    }

    int QuestLog::report(std::string_view event, std::string_view subject, int times) {
        int heard = 0;
        for (QuestProgress& quest : m_quests) {
            const QuestDef* def = quest.state == QuestState::Active ? m_library.quest(quest.name) : nullptr;
            for (std::size_t i = 0; def && times > 0 && i < def->objectives.size(); ++i) {
                const ObjectiveDef& objective = def->objectives[i];
                ObjectiveProgress& progress = quest.objectives[i];
                if (progress.state != QuestState::Active) {
                    continue;
                }
                bool counted = false;
                if (objective.count && progress.count < objective.count->times &&
                    objective.count->matches(event, subject)) {
                    progress.count += std::min(times, objective.count->times - progress.count);
                    emit(QuestEvent::Kind::Progress, quest, &progress);
                    counted = true;
                }
                if (objective.failCount && objective.failCount->matches(event, subject)) {
                    progress.failures += std::min(times, objective.failCount->times - progress.failures);
                    counted = true;
                }
                heard += counted ? 1 : 0;
            }
        }
        if (heard > 0) {
            settle();
        }
        return heard;
    }

    void QuestLog::set(std::string_view variable, DialogueValue value) {
        const auto found = m_variables.find(variable);
        if (found == m_variables.end()) {
            m_variables.emplace(variable, std::move(value));
        } else if (found->second.type == value.type && found->second == value) {
            return;
        } else {
            found->second = std::move(value);
        }
        settle();
    }

    DialogueValue QuestLog::get(std::string_view variable) const {
        const auto found = m_variables.find(variable);
        return found == m_variables.end() ? DialogueValue(false) : found->second;
    }

    const QuestProgress* QuestLog::find(std::string_view quest) const {
        const auto found = std::find_if(m_quests.begin(), m_quests.end(),
                                        [quest](const QuestProgress& other) { return other.name == quest; });
        return found == m_quests.end() ? nullptr : &*found;
    }

    QuestState QuestLog::state(std::string_view quest) const {
        const QuestProgress* found = find(quest);
        return found ? found->state : QuestState::Inactive;
    }

    QuestState QuestLog::state(std::string_view quest, std::string_view objective) const {
        const QuestProgress* found = find(quest);
        const ObjectiveProgress* part = found ? found->objective(objective) : nullptr;
        return part ? part->state : QuestState::Inactive;
    }

    void QuestLog::update(float dt) {
        if (m_asset.ready() && m_asset.version() != m_assetVersion) {
            m_assetVersion = m_asset.version();
            use(*m_asset);
        }
        bool late = false;
        for (QuestProgress& quest : m_quests) {
            const QuestDef* def = quest.state == QuestState::Active ? m_library.quest(quest.name) : nullptr;
            for (std::size_t i = 0; def && dt > 0.0f && i < def->objectives.size(); ++i) {
                ObjectiveProgress& objective = quest.objectives[i];
                if (def->objectives[i].timeLimit <= 0.0f || objective.state != QuestState::Active) {
                    continue;
                }
                objective.left -= dt;
                if (objective.left < dt * kLastBit) {
                    objective.left = 0.0f;
                    move(quest, objective, QuestState::Failed);
                    late = true;
                }
            }
        }
        if (late) {
            settle();
        }
    }

    // --- Saves ---

    json::Value QuestLog::save() const {
        json::Value::Array quests;
        for (const QuestProgress& quest : m_quests) {
            json::Value::Array objectives;
            for (const ObjectiveProgress& objective : quest.objectives) {
                json::Value::Object saved{{"name", objective.name},
                                          {"state", questStateName(objective.state)}};
                if (objective.count > 0) {
                    saved["count"] = objective.count;
                }
                if (objective.failures > 0) {
                    saved["failures"] = objective.failures;
                }
                if (objective.left > 0.0f && objective.state == QuestState::Active) {
                    saved["left"] = static_cast<double>(objective.left);
                }
                objectives.push_back(std::move(saved));
            }
            quests.push_back(json::Value::Object{{"name", quest.name},
                                                 {"state", questStateName(quest.state)},
                                                 {"objectives", std::move(objectives)}});
        }
        json::Value::Object variables;
        for (const auto& variable : m_variables) {
            variables[variable.first] = toJson(variable.second);
        }
        return json::Value::Object{{"quests", std::move(quests)}, {"variables", std::move(variables)}};
    }

    bool QuestLog::load(const json::Value& state) {
        if (!state["quests"].isArray() || !state["variables"].isObject()) {
            return false;
        }
        std::vector<QuestProgress> quests;
        for (const json::Value& saved : state["quests"].asArray()) {
            QuestProgress& quest = quests.emplace_back();
            quest.name = saved.string("name");
            const auto now = stateFromName(saved.string("state"));
            const bool twice =
                std::any_of(quests.begin(), quests.end() - 1,
                            [&quest](const QuestProgress& other) { return other.name == quest.name; });
            if (quest.name.empty() || twice || !now || *now == QuestState::Inactive ||
                *now == QuestState::Skipped) {
                return false;
            }
            quest.state = *now;
            for (const json::Value& part : saved["objectives"].asArray()) {
                ObjectiveProgress& objective = quest.objectives.emplace_back();
                objective.name = part.string("name");
                const auto partState = stateFromName(part.string("state"));
                if (!partState) {
                    return false;
                }
                objective.state = *partState;
                objective.count = std::max(part.integer("count"), 0);
                objective.failures = std::max(part.integer("failures"), 0);
                const auto left = static_cast<float>(part.number("left"));
                objective.left = std::isfinite(left) ? std::max(left, 0.0f) : 0.0f;
            }
        }
        std::map<std::string, DialogueValue, std::less<>> variables;
        for (const auto& saved : state["variables"].asObject()) {
            const json::Value& value = saved.second;
            if (value.isBool()) {
                variables[saved.first] = value.asBool();
            } else if (value.isNumber()) {
                variables[saved.first] = value.asNumber();
            } else if (value.isString()) {
                variables[saved.first] = value.asString();
            }
        }
        m_quests = std::move(quests);
        m_variables = std::move(variables);
        refresh();
        return true;
    }

    void addQuestSystem(World& world, QuestLog& log) {
        world.addSystem(SystemPhase::Fixed, "QuestLog", [&log](World&, float dt) { log.update(dt); });
    }

    // --- Dialogues ---

    void shareWithDialogue(QuestLog& log, DialogueRunner& runner) {
        constexpr std::string_view kOwn = "quest_";
        for (const auto& variable : runner.variables()) {
            if (std::string_view(variable.first).substr(0, kOwn.size()) != kOwn) {
                log.set(variable.first, variable.second);
            }
        }
        for (const auto& def : log.library().quests) {
            const std::string name = std::string(kOwn) + def.first;
            runner.set(name, questStateName(log.state(def.first)));
            for (const ObjectiveDef& objective : def.second.objectives) {
                runner.set(name + "_" + objective.name, questStateName(log.state(def.first, objective.name)));
            }
        }
    }

    bool runQuestCommand(QuestLog& log, DialogueRunner& runner) {
        const DialogueCommand& command = runner.command();
        if (runner.step() != DialogueRunner::Step::Command || command.name != "quest") {
            return false;
        }
        shareWithDialogue(log, runner);
        const auto word = [&command](std::size_t i) {
            return i < command.args.size() ? command.args[i] : std::string();
        };
        const std::string what = word(0);
        if (word(1).empty()) {
            MGE_LOG_WARN("Gameplay", "<<quest ", what, ">>: it needs a name");
        } else if (what == "start") {
            log.start(word(1));
        } else if (what == "complete") {
            log.complete(word(1), word(2));
        } else if (what == "fail") {
            log.fail(word(1), word(2));
        } else if (what == "reset") {
            log.reset(word(1));
        } else if (what == "report") {
            log.report(word(1), word(2), command.args.size() > 3 ? std::atoi(word(3).c_str()) : 1);
        } else {
            MGE_LOG_WARN("Gameplay", "<<quest ", what, ">>: expected start, complete, fail, reset or report");
        }
        shareWithDialogue(log, runner);
        return true;
    }

} // namespace mge

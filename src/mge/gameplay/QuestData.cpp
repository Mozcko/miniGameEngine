#include <mge/gameplay/QuestData.h>

#include <mge/gameplay/AbilityData.h>
#include <mge/gameplay/DataReader.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <set>
#include <utility>

namespace mge {

    namespace {
        using gameplay_detail::DataReader;

        constexpr const char* kFormat = "mge-quests";

        std::optional<DialogueValue> readValue(DataReader& r, const json::Value& value,
                                               const std::string& path) {
            if (value.isBool()) {
                return DialogueValue(value.asBool());
            }
            if (value.isNumber()) {
                return DialogueValue(value.asNumber());
            }
            if (value.isString()) {
                return DialogueValue(value.asString());
            }
            r.error(path, "expected true, false, a number or a text");
            return std::nullopt;
        }

        std::vector<QuestCondition> readConditions(DataReader& r, const json::Value& object, const char* key,
                                                   const std::string& path) {
            using Test = QuestCondition::Test;
            static constexpr std::array<std::pair<const char*, Test>, 4> kTests{{{"is", Test::Is},
                                                                                 {"isNot", Test::IsNot},
                                                                                 {"atLeast", Test::AtLeast},
                                                                                 {"atMost", Test::AtMost}}};
            std::vector<QuestCondition> all;
            for (std::size_t i = 0; i < r.list(object, key, path); ++i) {
                const json::Value& item = object[key][i];
                const std::string here = path + "/" + key + "/" + std::to_string(i);
                if (!r.object(item, here, {"variable", "is", "isNot", "atLeast", "atMost"})) {
                    continue;
                }
                QuestCondition condition;
                r.text(item, "variable", here, condition.variable);
                if (!condition.variable.empty() && condition.variable.front() == '$') { // As in a dialogue
                    condition.variable.erase(0, 1);
                }
                if (condition.variable.empty()) {
                    r.error(here, "it needs a \"variable\"");
                }
                for (const auto& [name, test] : kTests) {
                    if (!item.contains(name)) {
                        continue;
                    }
                    if (condition.test != Test::True) {
                        r.error(here, "only one of \"is\", \"isNot\", \"atLeast\" and \"atMost\"");
                    }
                    condition.test = test;
                    const std::string place = here + "/" + name;
                    const auto value = readValue(r, item[name], place);
                    condition.value = value.value_or(DialogueValue());
                    if (value && test != Test::Is && test != Test::IsNot && !item[name].isNumber()) {
                        r.error(place, "expected a number");
                    }
                }
                all.push_back(std::move(condition));
            }
            return all;
        }

        std::optional<QuestCount> readCount(DataReader& r, const json::Value& object, const char* key,
                                            const std::string& path) {
            const std::string here = path + "/" + key;
            if (!object.contains(key) || !r.object(object[key], here, {"event", "of", "times"})) {
                return std::nullopt;
            }
            QuestCount count;
            r.text(object[key], "event", here, count.event);
            r.text(object[key], "of", here, count.of);
            r.integer(object[key], "times", here, 1, count.times);
            if (count.event.empty()) {
                r.error(here, "it needs an \"event\"");
            }
            return count;
        }

        ObjectiveDef readObjective(DataReader& r, const json::Value& value, const std::string& path) {
            ObjectiveDef objective;
            if (!r.object(value, path,
                          {"name", "title", "description", "after", "afterFailed", "any", "count", "when",
                           "failCount", "failWhen", "timeLimit", "cancels", "optional", "data"})) {
                return objective;
            }
            r.text(value, "name", path, objective.name);
            if (objective.name.empty()) {
                r.error(path, "it needs a \"name\"");
            }
            objective.title = objective.name;
            r.text(value, "title", path, objective.title);
            r.text(value, "description", path, objective.description);
            r.names(value, "after", path, objective.after);
            r.names(value, "afterFailed", path, objective.afterFailed);
            r.boolean(value, "any", path, objective.any);
            objective.count = readCount(r, value, "count", path);
            objective.when = readConditions(r, value, "when", path);
            objective.failCount = readCount(r, value, "failCount", path);
            objective.failWhen = readConditions(r, value, "failWhen", path);
            r.notNegative(value, "timeLimit", path, objective.timeLimit);
            r.names(value, "cancels", path, objective.cancels);
            r.boolean(value, "optional", path, objective.optional);
            objective.data = value["data"];
            return objective;
        }

        // Those that can start some time, whatever happens: `needs(item)` = what must come before each
        template <typename Items, typename Needs>
        std::set<std::string> startable(const Items& items, Needs needs) {
            std::set<std::string> all;
            for (bool more = true; more;) {
                more = false;
                for (const auto& item : items) {
                    if (needs(item, all)) {
                        more |= all.insert(item.name).second;
                    }
                }
            }
            return all;
        }

        void checkObjectives(DataReader& r, const QuestDef& quest, const std::string& path) {
            const auto placeOf = [&](std::size_t i) { return path + "/objectives/" + std::to_string(i); };
            for (std::size_t i = 0; i < quest.objectives.size(); ++i) {
                const ObjectiveDef& objective = quest.objectives[i];
                if (!objective.name.empty() && quest.objective(objective.name) != &objective) {
                    r.error(placeOf(i) + "/name", "there is another \"" + objective.name + "\"");
                }
                const auto known = [&](const std::vector<std::string>& names, const char* key) {
                    for (std::size_t n = 0; n < names.size(); ++n) {
                        const std::string here = placeOf(i) + "/" + key + "/" + std::to_string(n);
                        if (!quest.objective(names[n])) {
                            r.error(here, "there is no objective \"" + names[n] + "\" in this quest");
                        } else if (names[n] == objective.name) {
                            r.error(here, "that's itself");
                        }
                    }
                };
                known(objective.after, "after");
                known(objective.afterFailed, "afterFailed");
                known(objective.cancels, "cancels");
            }
            if (!r.good()) {
                return;
            }
            const std::set<std::string> reached =
                startable(quest.objectives, [](const ObjectiveDef& objective, const auto& before) {
                    std::size_t there = 0;
                    for (const auto* names : {&objective.after, &objective.afterFailed}) {
                        for (const std::string& name : *names) {
                            there += before.count(name);
                        }
                    }
                    const std::size_t all = objective.after.size() + objective.afterFailed.size();
                    return there == all || (objective.any && there > 0);
                });
            for (std::size_t i = 0; i < quest.objectives.size(); ++i) {
                if (reached.count(quest.objectives[i].name) == 0) {
                    r.error(placeOf(i), "it can never start: it waits for itself");
                }
            }
        }

        QuestDef readQuest(DataReader& r, const std::string& name, const json::Value& value,
                           const std::string& path) {
            QuestDef quest;
            quest.name = quest.title = name;
            if (!r.object(value, path,
                          {"title", "description", "after", "when", "automatic", "failWhen", "objectives",
                           "data"})) {
                return quest;
            }
            r.text(value, "title", path, quest.title);
            r.text(value, "description", path, quest.description);
            r.names(value, "after", path, quest.after);
            quest.when = readConditions(r, value, "when", path);
            r.boolean(value, "automatic", path, quest.automatic);
            quest.failWhen = readConditions(r, value, "failWhen", path);
            for (std::size_t i = 0; i < r.list(value, "objectives", path); ++i) {
                quest.objectives.push_back(
                    readObjective(r, value["objectives"][i], path + "/objectives/" + std::to_string(i)));
            }
            if (std::all_of(quest.objectives.begin(), quest.objectives.end(),
                            [](const ObjectiveDef& objective) { return objective.optional; })) {
                r.error(path + "/objectives", "it needs one that isn't optional");
            }
            checkObjectives(r, quest, path);
            quest.data = value["data"];
            return quest;
        }
    } // namespace

    bool QuestCondition::holds(const std::map<std::string, DialogueValue, std::less<>>& variables) const {
        const auto found = variables.find(variable);
        const bool there = found != variables.end();
        const double number = there ? found->second.asNumber() : 0.0;
        const bool same = there ? found->second == value : !value.truthy();
        switch (test) {
        case Test::True: return there && found->second.truthy();
        case Test::Is: return same;
        case Test::IsNot: return !same;
        case Test::AtLeast: return number >= value.asNumber();
        case Test::AtMost: return number <= value.asNumber();
        }
        return false;
    }

    bool QuestCount::matches(std::string_view reported, std::string_view subject) const {
        return reported == event && (of.empty() || tagMatches(subject, of));
    }

    const ObjectiveDef* QuestDef::objective(std::string_view objective) const {
        const auto found =
            std::find_if(objectives.begin(), objectives.end(),
                         [objective](const ObjectiveDef& other) { return other.name == objective; });
        return found == objectives.end() ? nullptr : &*found;
    }

    const QuestDef* QuestLibrary::quest(std::string_view name) const {
        const auto found = quests.find(name);
        return found == quests.end() ? nullptr : &found->second;
    }

    void QuestLibrary::merge(const QuestLibrary& other) {
        for (const auto& quest : other.quests) {
            quests[quest.first] = quest.second;
        }
    }

    std::optional<QuestLibrary> parseQuests(const json::Value& value, std::vector<std::string>* errors) {
        DataReader r(errors);
        QuestLibrary library;
        if (!gameplay_detail::readHeader(r, value, kFormat)) {
            return std::nullopt;
        }
        r.object(value, "", {"$schema", "format", "version", "quests"});
        std::vector<QuestDef> all;
        for (const auto& quest : r.members(value, "quests", "")) {
            if (quest.first.empty()) {
                r.error("/quests/", "it needs a name");
            }
            all.push_back(readQuest(r, quest.first, quest.second, "/quests/" + quest.first));
            library.quests[quest.first] = all.back();
        }
        // Quests of another file are fine: QuestLog::add. But not a circle
        const std::set<std::string> reached = startable(all, [&](const QuestDef& quest, const auto& before) {
            return std::all_of(quest.after.begin(), quest.after.end(), [&](const std::string& name) {
                return before.count(name) > 0 || !library.quest(name);
            });
        });
        for (const QuestDef& quest : all) {
            if (reached.count(quest.name) == 0) {
                r.error("/quests/" + quest.name + "/after", "it can never start: it waits for itself");
            }
        }
        return r.good() ? std::optional(std::move(library)) : std::nullopt;
    }

    std::optional<QuestLibrary> parseQuestText(std::string_view text, std::vector<std::string>* errors) {
        return gameplay_detail::parseDataText(text, errors, &parseQuests);
    }

    json::Value questSchema() {
        using namespace gameplay_detail;
        const json::Value any =
            json::Value::Object{{"type", json::Value::Array{"boolean", "number", "string"}}};
        const auto conditions = [&](const char* description) {
            return schemaList(
                schemaObject(
                    {{"variable", schemaOf("string", "Of QuestLog::set, or of a dialogue. Alone: it's true")},
                     {"is", any},
                     {"isNot", any},
                     {"atLeast", schemaOf("number")},
                     {"atMost", schemaOf("number")}},
                    {"variable"}),
                description);
        };
        const auto count = [](const char* description) {
            json::Value schema =
                schemaObject({{"event", schemaOf("string", "As in QuestLog::report(event, subject)")},
                              {"of", schemaOf("string", "The subject, or a kind of it: \"wolf\" with "
                                                        "\"wolf.white\". Default: anything")},
                              {"times", schemaAtLeast("integer", 1.0, "Default 1")}},
                             {"event"});
            schema.object()["description"] = description;
            return schema;
        };
        const json::Value data = json::Value::Object{{"description", "The game's own"}};
        const json::Value objective = schemaObject(
            {
                {"name", json::Value::Object{{"type", "string"}, {"minLength", 1}}},
                {"title", schemaOf("string", "For the player. Default: its name")},
                {"description", schemaOf("string")},
                {"after", schemaNames("Objectives that must be done before")},
                {"afterFailed",
                 schemaNames("Objectives that must have failed before: that doesn't fail the quest")},
                {"any", schemaOf("boolean", "One of those is enough. Default false")},
                {"count", count("Done when this was reported so many times")},
                {"when", conditions("Done when all of these hold")},
                {"failCount", count("Failed when this was reported so many times")},
                {"failWhen", conditions("Failed when one of these holds")},
                {"timeLimit",
                 schemaAtLeast("number", 0.0, "Seconds from when it starts until it fails. 0 = none")},
                {"cancels", schemaNames("Objectives that are skipped once this one is done")},
                {"optional", schemaOf("boolean", "The quest ends without it, too. Default false")},
                {"data", data},
            },
            {"name"});
        const json::Value quest = schemaObject(
            {
                {"title", schemaOf("string", "For the player. Default: its name")},
                {"description", schemaOf("string")},
                {"after", schemaNames("Quests that must be done before")},
                {"when", conditions("What must hold for it to start")},
                {"automatic", schemaOf("boolean", "It starts by itself as soon as it can. Default false")},
                {"failWhen", conditions("Failed when one of these holds")},
                {"objectives", schemaList(objective, "In the order for the player")},
                {"data", data},
            },
            {"objectives"});
        return schemaFile(kFormat, "quests.schema.json", "mge quests",
                          "Quests and their objectives, for mge::QuestLog (#516). Generated by "
                          "`mge validate --print-schema quests`.",
                          {{"$schema", schemaOf("string")}, {"quests", schemaMap(quest)}});
    }

    void registerQuestLoader(AssetManager& assets) {
        gameplay_detail::registerDataLoader<QuestLibrary>(
            assets, [](std::string_view text, std::vector<std::string>* errors) {
                return parseQuestText(text, errors);
            });
    }

} // namespace mge

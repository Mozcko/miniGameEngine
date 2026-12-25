// Quests and objectives for Python (#516, headless), mirroring the C API's mge_quests_* and mge_quest_*
#include "App.h"
#include "Common.h"
#include "Fx.h"

#include <mge/core/Assets.h>
#include <mge/core/EventBus.h>
#include <mge/core/Json.h>
#include <mge/gameplay/Quests.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mge::python {

    namespace nb = nanobind;

    namespace {
        using mge::QuestLog;

        // Copies of the data and how far it is
        struct PyObjective {
            mge::ObjectiveDef def;
            mge::ObjectiveProgress now;
        };
        struct PyQuest {
            mge::QuestDef def;
            mge::QuestState state = mge::QuestState::Inactive;
            std::vector<PyObjective> objectives;
        };

        mge::QuestLibrary parse(std::string_view json) {
            std::vector<std::string> errors;
            std::optional<mge::QuestLibrary> library = mge::parseQuestText(json, &errors);
            if (!library) {
                std::string message = "Quests:";
                for (const std::string& error : errors) message += "\n" + error;
                throw nb::value_error(message.c_str());
            }
            return std::move(*library);
        }

        nb::object pythonJson(const mge::json::Value& value) {
            return nb::module_::import_("json").attr("loads")(mge::json::write(value));
        }

        // Python's bool is an int, too: look at it first
        mge::DialogueValue valueOf(nb::handle value) {
            if (nb::isinstance<nb::bool_>(value)) return nb::cast<bool>(value);
            if (nb::isinstance<nb::int_>(value) || nb::isinstance<nb::float_>(value)) {
                return nb::cast<double>(value);
            }
            if (nb::isinstance<nb::str>(value)) return nb::cast<std::string>(value);
            throw nb::type_error("QuestLog.set: expected a bool, a number or a str");
        }

        nb::object pythonValue(const mge::DialogueValue& value) {
            switch (value.type) {
            case mge::DialogueValue::Type::Bool: return nb::cast(value.boolean);
            case mge::DialogueValue::Type::String: return nb::cast(value.string);
            case mge::DialogueValue::Type::Number: break;
            }
            return nb::cast(value.number);
        }

        std::optional<PyQuest> questOf(const QuestLog& log, const std::string& name) {
            const mge::QuestDef* def = log.library().quest(name);
            if (!def) return std::nullopt;
            PyQuest quest{*def, log.state(name), {}};
            const mge::QuestProgress* progress = log.find(name);
            for (const mge::ObjectiveDef& objective : def->objectives) {
                const mge::ObjectiveProgress* now = progress ? progress->objective(objective.name) : nullptr;
                quest.objectives.push_back({objective, now ? *now : mge::ObjectiveProgress{}});
            }
            return quest;
        }
    } // namespace

    void addQuestMethods(nb::class_<mge::Application, PyApplication>& app) {
        app.def_prop_ro(
               "quests",
               [](mge::Application& self) -> QuestLog& {
                   return static_cast<PyApplication*>(&self)->quests();
               },
               nb::rv_policy::reference_internal, "The quests, and how far the player is.")
            .def(
                "on_quest_event",
                [](mge::Application& self, nb::object callback) {
                    auto* owner = static_cast<PyApplication*>(&self);
                    auto fn = std::make_shared<PyCallback>(std::move(callback));
                    return self.events().subscribe<mge::QuestEvent>(
                        [owner, fn](const mge::QuestEvent& event) {
                            nb::gil_scoped_acquire gil;
                            try {
                                fn->fn(event);
                            } catch (nb::python_error& e) {
                                reportCallbackError(owner, e);
                            }
                        });
                },
                nb::arg("callback"),
                "Calls callback(QuestEvent) after on_update for each event; returns the subscription id, "
                "for unsubscribe.");
    }

    void initQuests(nb::module_& m) {
        using State = mge::QuestState;
        nb::enum_<State>(m, "QuestState")
            .value("INACTIVE", State::Inactive, "Not started, or there is no such quest.")
            .value("ACTIVE", State::Active)
            .value("DONE", State::Done)
            .value("FAILED", State::Failed)
            .value("SKIPPED", State::Skipped,
                   "Objectives only: another way was taken, or the quest ended without it.");
        using Event = mge::QuestEvent;
        nb::enum_<Event::Kind>(m, "QuestEventKind")
            .value("STARTED", Event::Kind::Started)
            .value("PROGRESS", Event::Kind::Progress, "It counted. Objectives only.")
            .value("DONE", Event::Kind::Done)
            .value("FAILED", Event::Kind::Failed)
            .value("SKIPPED", Event::Kind::Skipped, "Objectives only.");
        nb::class_<Event>(m, "QuestEvent", "See Application.on_quest_event.")
            .def_ro("kind", &Event::kind)
            .def_ro("quest", &Event::quest)
            .def_ro("objective", &Event::objective, "\"\" = the quest itself.")
            .def_ro("count", &Event::count, "Of times, with a count.")
            .def_ro("times", &Event::times);

        nb::class_<PyObjective>(m, "QuestObjective", "See Quest.objectives.")
            .def_prop_ro("name", [](const PyObjective& o) { return o.def.name; })
            .def_prop_ro(
                "title", [](const PyObjective& o) { return o.def.title; }, "For the player.")
            .def_prop_ro("description", [](const PyObjective& o) { return o.def.description; })
            .def_prop_ro("optional", [](const PyObjective& o) { return o.def.optional; })
            .def_prop_ro(
                "data", [](const PyObjective& o) { return pythonJson(o.def.data); },
                "What the game wrote in \"data\" in the file. None if nothing.")
            .def_prop_ro("state", [](const PyObjective& o) { return o.now.state; })
            .def_prop_ro(
                "count", [](const PyObjective& o) { return o.now.count; }, "Of times.")
            .def_prop_ro(
                "times", [](const PyObjective& o) { return o.def.count ? o.def.count->times : 0; },
                "0 if it doesn't count.")
            .def_prop_ro(
                "left",
                [](const PyObjective& o) {
                    const bool counts = o.def.timeLimit > 0.0f && o.now.state == State::Active;
                    return counts ? std::optional(o.now.left) : std::nullopt;
                },
                "Seconds until it fails, or None.");
        nb::class_<PyQuest>(m, "Quest", "See QuestLog.quest: how it is now.")
            .def_prop_ro("name", [](const PyQuest& q) { return q.def.name; })
            .def_prop_ro(
                "title", [](const PyQuest& q) { return q.def.title; }, "For the player.")
            .def_prop_ro("description", [](const PyQuest& q) { return q.def.description; })
            .def_prop_ro(
                "data", [](const PyQuest& q) { return pythonJson(q.def.data); },
                "What the game wrote in \"data\" in the file: rewards… None if nothing.")
            .def_ro("state", &PyQuest::state)
            .def_ro("objectives", &PyQuest::objectives, "As in the file.");

        nb::class_<QuestLog>(
            m, "QuestLog",
            "See Application.quests. What quests there are is data: JSON with \"format\": \"mge-quests\" "
            "(docs/schemas/quests.schema.json, checked by `mge validate`). The game says what happens "
            "(report), "
            "how things are (set), or that an objective is done (complete); the log finds out what that "
            "means "
            "and tells it in events.")
            .def(
                "load",
                [](QuestLog& self, const std::string& path) {
                    const std::optional<std::vector<std::uint8_t>> bytes = mge::readAssetFile(path);
                    if (!bytes) throw EngineError("QuestLog.load: can't read " + path);
                    self.use(parse({reinterpret_cast<const char*>(bytes->data()), bytes->size()}));
                },
                nb::arg("path"),
                "The file takes the place of the one before. Quests that are active go on with the new data.")
            .def(
                "add", [](QuestLog& self, const std::string& json) { self.add(parse(json)); },
                nb::arg("json"),
                "The same from a string, on top of the file: quests of the same name replace those.")
            .def(
                "can_start",
                [](const QuestLog& self, const std::string& quest) { return self.canStart(quest); },
                nb::arg("quest"), "Not started yet, and what it needs is there.")
            .def(
                "start", [](QuestLog& self, const std::string& quest) { return self.start(quest); },
                nb::arg("quest"), "False if it can't.")
            .def(
                "complete",
                [](QuestLog& self, const std::string& quest, const std::string& objective) {
                    return self.complete(quest, objective);
                },
                nb::arg("quest"), nb::arg("objective") = "",
                "An active one, or False. Without an objective: the whole quest, whatever is left of it.")
            .def(
                "fail",
                [](QuestLog& self, const std::string& quest, const std::string& objective) {
                    return self.fail(quest, objective);
                },
                nb::arg("quest"), nb::arg("objective") = "", "The same.")
            .def(
                "reset", [](QuestLog& self, const std::string& quest) { return self.reset(quest); },
                nb::arg("quest"), "As if it had never started.")
            .def(
                "report",
                [](QuestLog& self, const std::string& event, const std::string& subject, int times) {
                    return self.report(event, subject, times);
                },
                nb::arg("event"), nb::arg("subject") = "", nb::arg("times") = 1,
                "Something happened: (\"killed\", \"wolf\"). Returns how many objectives counted it.")
            .def(
                "set",
                [](QuestLog& self, const std::string& variable, nb::handle value) {
                    self.set(variable, valueOf(value));
                },
                nb::arg("variable"), nb::arg("value"),
                nb::sig("def set(self, variable: str, value: bool | float | str) -> None"),
                "What the \"when\" and \"failWhen\" of the data look at.")
            .def(
                "get",
                [](const QuestLog& self, const std::string& variable) {
                    const auto found = self.variables().find(variable);
                    return found == self.variables().end() ? nb::none() : pythonValue(found->second);
                },
                nb::arg("variable"), nb::sig("def get(self, variable: str) -> bool | float | str | None"),
                "None if nobody has set it.")
            .def(
                "state",
                [](const QuestLog& self, const std::string& quest, const std::string& objective) {
                    return objective.empty() ? self.state(quest) : self.state(quest, objective);
                },
                nb::arg("quest"), nb::arg("objective") = "")
            .def_prop_ro(
                "started",
                [](const QuestLog& self) {
                    std::vector<std::string> names;
                    for (const mge::QuestProgress& quest : self.quests()) names.push_back(quest.name);
                    return names;
                },
                "The names of the quests that have started, in that order.")
            .def(
                "quest", [](const QuestLog& self, const std::string& name) { return questOf(self, name); },
                nb::arg("name"), "What the data says about it and how far it is, or None.")
            .def(
                "save", [](const QuestLog& self) { return mge::json::write(self.save()); },
                "How far the player is, and the variables, as JSON.")
            .def(
                "restore",
                [](QuestLog& self, const std::string& state) {
                    const mge::json::ParseResult parsed = mge::json::parse(state);
                    return parsed && self.load(*parsed.value);
                },
                nb::arg("state"), "False, and nothing changes, if it isn't something that save returned.")
            .def(
                "share_with_dialogue",
                [](QuestLog& self, nb::handle dialogue) {
                    mge::shareWithDialogue(self, dialogueRunner(dialogue));
                },
                nb::arg("dialogue"), nb::sig("def share_with_dialogue(self, dialogue: Dialogue) -> None"),
                "Before a dialogue goes on: the quests get its variables, and it gets \"active\", \"done\"… "
                "in "
                "$quest_wolves and $quest_wolves_hunt, for its <<if>>s.")
            .def(
                "run_command",
                [](QuestLog& self, nb::handle dialogue) {
                    return mge::runQuestCommand(self, dialogueRunner(dialogue));
                },
                nb::arg("dialogue"), nb::sig("def run_command(self, dialogue: Dialogue) -> bool"),
                "<<quest start wolves>>, <<quest complete wolves [reward]>>, <<quest fail wolves [hunt]>>, "
                "<<quest reset wolves>>, <<quest report talked shepherd [3]>>. Call it at "
                "DialogueStep.Command: "
                "False if it's another command. It shares before and after that.")
            .def(
                "update", [](QuestLog& self, float dt) { self.update(dt); }, nb::arg("dt"),
                "Time limits, without a running application.");
    }

} // namespace mge::python

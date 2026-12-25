// Localization tables and the Yarn-subset dialogue runner (#383; C API counterparts in
// src/mge/c/Dialogue.cpp). Both are headless: they work without an Application.
#include "Common.h"
#include "Fx.h"

#include <mge/core/Assets.h>
#include <mge/core/Json.h>
#include <mge/core/Localization.h>
#include <mge/core/dialogue/Dialogue.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace mge::python {

    namespace {
        namespace nb = nanobind;

        class PyLocalization {
        public:
            void loadCsv(const std::string& csv) {
                std::string error;
                if (!m_table.loadCsv(csv, &error)) throw EngineError("Localization.load_csv: " + error);
            }
            void loadCsvFile(const std::string& path) {
                std::string error;
                if (!m_table.loadCsvFile(path, &error))
                    throw EngineError("Localization.load_csv_file: " + error);
            }
            void setLanguage(const std::string& language) { m_table.setLanguage(language); }
            std::string language() const { return m_table.language(); }
            std::string tr(const std::string& key) const { return m_table.tr(key); }
            std::string trPlural(const std::string& key, long long count) const {
                return m_table.trPlural(key, count);
            }
            const Localization& table() const { return m_table; }

        private:
            Localization m_table;
        };

        enum class PyDialogueStep {
            Line = 0,
            Options = 1,
            Command = 2,
            End = 3
        };

        PyDialogueStep stepOf(DialogueRunner::Step step) {
            switch (step) {
            case DialogueRunner::Step::Line: return PyDialogueStep::Line;
            case DialogueRunner::Step::Options: return PyDialogueStep::Options;
            case DialogueRunner::Step::Command: return PyDialogueStep::Command;
            case DialogueRunner::Step::End: break;
            }
            return PyDialogueStep::End;
        }

        class PyDialogue {
        public:
            explicit PyDialogue(const std::string& script) { parse(script, "Dialogue"); }

            static std::unique_ptr<PyDialogue> load(const std::string& path) {
                const std::optional<std::vector<std::uint8_t>> bytes = readAssetFile(path);
                if (!bytes) throw EngineError("Dialogue.load: could not open " + path);
                auto dialogue = std::unique_ptr<PyDialogue>(new PyDialogue());
                dialogue->parse(std::string(bytes->begin(), bytes->end()), path);
                return dialogue;
            }

            bool hasNode(const std::string& node) const { return m_program.hasNode(node); }
            bool start(const std::string& node) { return m_runner->start(node); }
            PyDialogueStep advance() { return stepOf(m_runner->advance()); }
            PyDialogueStep step() const { return stepOf(m_runner->step()); }
            bool running() const { return m_runner->running(); }
            std::string currentNode() const { return m_runner->currentNode(); }

            std::string lineText() const { return m_runner->line().text; }
            std::string lineSpeaker() const { return m_runner->line().speaker; }
            std::string lineId() const { return m_runner->line().id; }
            std::vector<std::string> lineTags() const { return m_runner->line().tags; }

            std::size_t optionCount() const { return m_runner->options().size(); }
            std::string optionText(std::size_t index) const { return option(index).text; }
            bool optionAvailable(std::size_t index) const {
                return index < m_runner->options().size() && m_runner->options()[index].available;
            }
            std::vector<std::string> options() const {
                std::vector<std::string> texts;
                for (const DialogueOption& o : m_runner->options()) texts.push_back(o.text);
                return texts;
            }
            void choose(std::size_t index) {
                if (m_runner->step() != DialogueRunner::Step::Options || index >= m_runner->options().size())
                    throw nb::index_error("Dialogue.choose: no such option");
                m_runner->choose(index);
            }

            std::string commandName() const { return m_runner->command().name; }
            std::size_t commandArgCount() const { return m_runner->command().args.size(); }
            std::string commandArg(std::size_t index) const {
                const std::vector<std::string>& args = m_runner->command().args;
                if (index >= args.size()) throw nb::index_error("Dialogue.command_arg: index out of range");
                return args[index];
            }
            std::vector<std::string> commandArgs() const { return m_runner->command().args; }

            void setNumber(const std::string& variable, double value) { m_runner->set(variable, value); }
            void setBool(const std::string& variable, bool value) { m_runner->set(variable, value); }
            void setString(const std::string& variable, const std::string& value) {
                m_runner->set(variable, DialogueValue(value));
            }
            double getNumber(const std::string& variable) const { return m_runner->get(variable).asNumber(); }
            bool getBool(const std::string& variable) const { return m_runner->get(variable).truthy(); }
            std::string getString(const std::string& variable) const {
                return m_runner->get(variable).toString();
            }
            int visitCount(const std::string& node) const { return m_runner->visitCount(node); }

            // Keeps the table alive while the dialogue uses it (None turns localization off)
            void setLocalization(nb::object localization) {
                if (localization.is_none()) {
                    m_runner->setLocalization(nullptr);
                    m_localization = nb::object();
                    return;
                }
                PyLocalization* table = nb::cast<PyLocalization*>(localization);
                m_runner->setLocalization(&table->table());
                m_localization = std::move(localization);
            }

            std::string save() const { return json::write(m_runner->save()); }
            bool restore(const std::string& state) {
                const json::ParseResult parsed = json::parse(state);
                return parsed && m_runner->load(*parsed.value);
            }

            DialogueRunner& runner() { return *m_runner; }

        private:
            PyDialogue() = default;

            void parse(const std::string& script, const std::string& origin) {
                std::string error;
                if (!m_program.parse(script, &error)) throw EngineError(origin + ": " + error);
                m_runner = std::make_unique<DialogueRunner>(m_program);
            }

            const DialogueOption& option(std::size_t index) const {
                if (index >= m_runner->options().size())
                    throw nb::index_error("Dialogue.option_text: index out of range");
                return m_runner->options()[index];
            }

            DialogueProgram m_program;
            std::unique_ptr<DialogueRunner> m_runner;
            nb::object m_localization;
        };
    } // namespace

    DialogueRunner& dialogueRunner(nb::handle dialogue) {
        if (!nb::isinstance<PyDialogue>(dialogue)) throw nb::type_error("Expected a Dialogue");
        return nb::cast<PyDialogue&>(dialogue).runner();
    }

    void initDialogue(nanobind::module_& m) {
        nb::class_<PyLocalization>(m, "Localization",
                                   "Localized strings from CSV tables (key,en,es,...), with CLDR plurals")
            .def(nb::init<>())
            .def(
                "load_csv", &PyLocalization::loadCsv, nb::arg("csv"),
                "Adds the CSV's languages and keys (later loads override); raises EngineError when malformed")
            .def("load_csv_file", &PyLocalization::loadCsvFile, nb::arg("path"),
                 "Loads a CSV under the asset root (or an absolute path); asset packs first")
            .def("set_language", &PyLocalization::setLanguage, nb::arg("language"))
            .def("language", &PyLocalization::language)
            .def("tr", &PyLocalization::tr, nb::arg("key"),
                 "Text in the current language, else the fallback language, else the key")
            .def("tr_plural", &PyLocalization::trPlural, nb::arg("key"), nb::arg("count"),
                 "key.one / key.few / key.other... for count; {n} is replaced by count");

        nb::enum_<PyDialogueStep>(m, "DialogueStep")
            .value("Line", PyDialogueStep::Line)
            .value("Options", PyDialogueStep::Options)
            .value("Command", PyDialogueStep::Command)
            .value("End", PyDialogueStep::End);

        nb::class_<PyDialogue>(m, "Dialogue", "A parsed Yarn script (subset, ADR 0009) and its runner")
            .def(nb::init<const std::string&>(), nb::arg("script"),
                 "Parses a script; raises EngineError ('line N: ...') on a syntax error")
            .def_static("load", &PyDialogue::load, nb::arg("path"),
                        "Parses a script file under the asset root")
            .def("has_node", &PyDialogue::hasNode, nb::arg("node"))
            .def("start", &PyDialogue::start, nb::arg("node"), "Starts at a node (variables are kept)")
            .def("advance", &PyDialogue::advance)
            .def("current_step", &PyDialogue::step)
            .def_prop_ro("running", &PyDialogue::running)
            .def_prop_ro("current_node", &PyDialogue::currentNode)
            .def("line_text", &PyDialogue::lineText)
            .def("line_speaker", &PyDialogue::lineSpeaker, "Empty for narration")
            .def("line_id", &PyDialogue::lineId, "From #line:id, or empty")
            .def("line_tags", &PyDialogue::lineTags)
            .def("option_count", &PyDialogue::optionCount)
            .def("option_text", &PyDialogue::optionText, nb::arg("index"))
            .def("option_available", &PyDialogue::optionAvailable, nb::arg("index"),
                 "False when the option's <<if>> failed")
            .def("options", &PyDialogue::options)
            .def("choose", &PyDialogue::choose, nb::arg("index"), "Picks an option, then call advance()")
            .def("command_name", &PyDialogue::commandName)
            .def("command_arg_count", &PyDialogue::commandArgCount)
            .def("command_arg", &PyDialogue::commandArg, nb::arg("index"))
            .def("command_args", &PyDialogue::commandArgs)
            .def("set_number", &PyDialogue::setNumber, nb::arg("variable"), nb::arg("value"))
            .def("set_bool", &PyDialogue::setBool, nb::arg("variable"), nb::arg("value"))
            .def("set_string", &PyDialogue::setString, nb::arg("variable"), nb::arg("value"))
            .def("get_number", &PyDialogue::getNumber, nb::arg("variable"))
            .def("get_bool", &PyDialogue::getBool, nb::arg("variable"))
            .def("get_string", &PyDialogue::getString, nb::arg("variable"))
            .def("visit_count", &PyDialogue::visitCount, nb::arg("node"))
            .def("set_localization", &PyDialogue::setLocalization, nb::arg("localization").none(),
                 "Looks #line:id lines and options up in a Localization (None turns it off)")
            .def("save", &PyDialogue::save, "Mid-conversation state as JSON")
            .def("restore", &PyDialogue::restore, nb::arg("state"),
                 "Restores save(); False (state unchanged) when it does not match the script");
    }

} // namespace mge::python

#pragma once

#include <mge/core/Json.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// Branching dialogue (#221, ADR 0009): a runtime for a subset of the Yarn Spinner script language, parsed
// directly from text (no compiler, no dependency). Headless; the UI helper is ui::DialogueBox.
//
//     title: Gate
//     ---
//     Guard: Halt! Who goes there? #line:gate_1
//     -> A traveller. #line:gate_2
//         <<set $friendly to true>>
//         Guard: Welcome, {$name}. #line:gate_3
//     -> Someone with gold. <<if $gold >= 10>>
//         <<give_item gold -10>>
//         <<jump Inside>>
//     <<if $friendly>>
//         Guard: Mind the dogs.
//     <<endif>>
//     ===
//
// Supported: nodes (`title:` header, `---`, `===`), lines with an optional `Speaker:` prefix and `#tags`
// (`#line:id` = localization key), options `->` with indented bodies and an optional `<<if cond>>`,
// `<<if>> / <<elseif>> / <<else>> / <<endif>>`, `<<set $v to expr>>` (or `=`), `<<jump Node>>`, `<<stop>>`,
// `<<declare $v = value>>`, any other `<<command args>>` is passed to the game, `{expr}` interpolation, `//`
// comments. Expressions: numbers, "strings", true/false, $variables, + - * / %, == != < <= > >= (and
// is/eq/neq/lt/lte/gt/gte), and/or/not (&& || !), parentheses, visited("Node"), visited_count("Node").
namespace mge {

    class Localization;

    struct DialogueValue {
        enum class Type : std::uint8_t {
            Number,
            Bool,
            String
        };
        Type type = Type::Number;
        double number = 0.0;
        bool boolean = false;
        std::string string;

        DialogueValue() = default;
        DialogueValue(double n) : type(Type::Number), number(n) {}
        DialogueValue(int n) : type(Type::Number), number(n) {}
        DialogueValue(bool b) : type(Type::Bool), boolean(b) {}
        DialogueValue(std::string s) : type(Type::String), string(std::move(s)) {}
        DialogueValue(const char* s) : type(Type::String), string(s) {}

        bool truthy() const;
        double asNumber() const;
        std::string toString() const;
        bool operator==(const DialogueValue& other) const;
    };

    namespace dialogue_detail {
        struct Expr;
        struct Program;
    } // namespace dialogue_detail

    // A parsed script (any number of nodes). Shareable between runners.
    class DialogueProgram {
    public:
        DialogueProgram();
        ~DialogueProgram();
        DialogueProgram(DialogueProgram&&) noexcept;
        DialogueProgram& operator=(DialogueProgram&&) noexcept;

        // Parses (and appends) a script; false with "line N: message" on a syntax error (nothing added)
        bool parse(std::string_view script, std::string* error = nullptr);
        bool hasNode(std::string_view name) const;
        std::vector<std::string> nodeNames() const;
        // Every line and option with a #line:id, for translators: (id, text) in script order
        std::vector<std::pair<std::string, std::string>> stringTable() const;

    private:
        friend class DialogueRunner;
        std::unique_ptr<dialogue_detail::Program> m_program;
    };

    struct DialogueLine {
        std::string speaker; // Empty for narration
        std::string text;    // Localized and interpolated
        std::string id;      // From #line:id
        std::vector<std::string> tags;
    };

    struct DialogueOption {
        std::string text;
        std::string id;
        std::vector<std::string> tags;
        bool available = true; // False when its <<if>> failed (shown greyed out or hidden by the game)
    };

    struct DialogueCommand {
        std::string name;
        std::vector<std::string> args; // Split on spaces ("quoted strings" kept together), interpolated
    };

    class DialogueRunner {
    public:
        enum class Step : std::uint8_t {
            Line,
            Options,
            Command,
            End
        };

        explicit DialogueRunner(const DialogueProgram& program);

        // Starts at a node (false if it doesn't exist). Variables are kept.
        bool start(std::string_view node);
        // Hot reload (#362): switches to an edited program, keeping variables (new <<declare>>s are added)
        // and visit counts. A running conversation restarts its current node at the first line and runs to
        // the next step, which is returned; if the node is gone it ends (Step::End). Call it before the old
        // program is destroyed or used again (DialogueAsset: as soon as the handle's version changes).
        Step reload(const DialogueProgram& program);
        // Runs to the next line, option set, command or the end. While on Options, call choose() first.
        Step advance();
        Step step() const { return m_step; }
        bool running() const { return m_started; } // Started and not finished
        void choose(std::size_t option);

        const DialogueLine& line() const { return m_line; }
        const std::vector<DialogueOption>& options() const { return m_options; }
        const DialogueCommand& command() const { return m_command; }
        const std::string& currentNode() const { return m_node; }
        // Who has lines in the current node, in script order (#547): before the second one opens the mouth
        std::vector<std::string> nodeSpeakers() const;
        // Grows by one every time a line, option set or command is presented: tells two identical lines apart
        std::uint64_t stepCount() const { return m_stepCount; }

        // Variables shared with the game ($name without the '$')
        void set(const std::string& variable, DialogueValue value) {
            m_variables[variable] = std::move(value);
        }
        DialogueValue get(const std::string& variable) const;
        const std::map<std::string, DialogueValue>& variables() const { return m_variables; }
        int visitCount(const std::string& node) const;

        // Lines and options with a #line:id are looked up here (missing keys keep the script's text)
        void setLocalization(const Localization* localization) { m_localization = localization; }

        // Mid-conversation state: node, position, variables, visit counts. load() re-presents the current
        // line or options. Returns false (state unchanged) if the data doesn't match the program.
        json::Value save() const;
        bool load(const json::Value& state);

    private:
        void present(std::size_t pc);
        DialogueValue evaluate(const dialogue_detail::Expr& expr) const;
        std::string interpolate(const std::string& text) const;
        std::string localized(const std::string& id, const std::string& text) const;

        const dialogue_detail::Program* m_program;
        const Localization* m_localization = nullptr;
        std::map<std::string, DialogueValue> m_variables;
        std::map<std::string, int> m_visits;
        std::string m_node;
        std::size_t m_pc = 0;      // Next instruction
        std::size_t m_current = 0; // Instruction that produced the current step (for save/load)
        Step m_step = Step::End;
        std::uint64_t m_stepCount = 0;
        bool m_started = false;
        DialogueLine m_line;
        std::vector<DialogueOption> m_options;
        std::vector<std::size_t> m_optionTargets;
        DialogueCommand m_command;
    };

} // namespace mge

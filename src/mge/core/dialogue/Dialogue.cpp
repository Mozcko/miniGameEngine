#include <mge/core/dialogue/Dialogue.h>

#include <mge/core/Localization.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>

namespace mge {

    // --- Values ---

    bool DialogueValue::truthy() const {
        switch (type) {
        case Type::Bool: return boolean;
        case Type::Number: return number != 0.0;
        case Type::String: return !string.empty();
        }
        return false;
    }

    double DialogueValue::asNumber() const {
        switch (type) {
        case Type::Number: return number;
        case Type::Bool: return boolean ? 1.0 : 0.0;
        case Type::String: {
            char* end = nullptr;
            const double v = std::strtod(string.c_str(), &end);
            return end && *end == '\0' && !string.empty() ? v : 0.0;
        }
        }
        return 0.0;
    }

    std::string DialogueValue::toString() const {
        switch (type) {
        case Type::Bool: return boolean ? "true" : "false";
        case Type::String: return string;
        case Type::Number: {
            if (std::floor(number) == number && std::abs(number) < 1e15)
                return std::to_string(static_cast<long long>(number));
            std::ostringstream out;
            out << number;
            return out.str();
        }
        }
        return {};
    }

    bool DialogueValue::operator==(const DialogueValue& other) const {
        if (type == Type::String || other.type == Type::String) return toString() == other.toString();
        if (type == Type::Bool && other.type == Type::Bool) return boolean == other.boolean;
        return asNumber() == other.asNumber();
    }

    namespace dialogue_detail {

        // --- Expressions ---

        struct Expr {
            enum class Kind : std::uint8_t {
                Literal,
                Variable,
                Unary,
                Binary,
                Call
            };
            Kind kind = Kind::Literal;
            DialogueValue value;
            std::string name; // Variable / function / operator
            std::vector<std::unique_ptr<Expr>> args;
        };
        using ExprPtr = std::unique_ptr<Expr>;

        struct Token {
            enum class Kind : std::uint8_t {
                Number,
                String,
                Variable,
                Ident,
                Op,
                LParen,
                RParen,
                Comma,
                End
            };
            Kind kind = Kind::End;
            std::string text;
            double number = 0.0;
        };

        bool tokenize(std::string_view s, std::vector<Token>& out, std::string& error) {
            std::size_t i = 0;
            while (i < s.size()) {
                const char c = s[i];
                if (std::isspace(static_cast<unsigned char>(c))) {
                    ++i;
                    continue;
                }
                Token t;
                if (std::isdigit(static_cast<unsigned char>(c)) ||
                    (c == '.' && i + 1 < s.size() && std::isdigit(static_cast<unsigned char>(s[i + 1])))) {
                    std::size_t j = i;
                    while (j < s.size() && (std::isdigit(static_cast<unsigned char>(s[j])) || s[j] == '.'))
                        ++j;
                    t.kind = Token::Kind::Number;
                    t.number = std::strtod(std::string(s.substr(i, j - i)).c_str(), nullptr);
                    i = j;
                } else if (c == '"') {
                    std::size_t j = i + 1;
                    std::string text;
                    while (j < s.size() && s[j] != '"') {
                        if (s[j] == '\\' && j + 1 < s.size()) ++j;
                        text.push_back(s[j++]);
                    }
                    if (j >= s.size()) {
                        error = "unterminated string";
                        return false;
                    }
                    t.kind = Token::Kind::String;
                    t.text = text;
                    i = j + 1;
                } else if (c == '$' || std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
                    std::size_t j = i + 1;
                    while (j < s.size() &&
                           (std::isalnum(static_cast<unsigned char>(s[j])) || s[j] == '_' || s[j] == '.'))
                        ++j;
                    t.kind = c == '$' ? Token::Kind::Variable : Token::Kind::Ident;
                    t.text = std::string(s.substr(c == '$' ? i + 1 : i, j - (c == '$' ? i + 1 : i)));
                    i = j;
                } else if (c == '(' || c == ')' || c == ',') {
                    t.kind = c == '('   ? Token::Kind::LParen
                             : c == ')' ? Token::Kind::RParen
                                        : Token::Kind::Comma;
                    ++i;
                } else {
                    static const char* kOps[] = {"==", "!=", "<=", ">=", "&&", "||", "<", ">",
                                                 "+",  "-",  "*",  "/",  "%",  "!",  "="};
                    bool found = false;
                    for (const char* op : kOps) {
                        const std::size_t n = std::char_traits<char>::length(op);
                        if (s.substr(i, n) == op) {
                            t.kind = Token::Kind::Op;
                            t.text = op;
                            i += n;
                            found = true;
                            break;
                        }
                    }
                    if (!found) {
                        error = std::string("unexpected character '") + c + "'";
                        return false;
                    }
                }
                out.push_back(std::move(t));
            }
            out.push_back(Token{});
            return true;
        }

        class ExprParser {
        public:
            ExprParser(std::vector<Token> tokens) : m_t(std::move(tokens)) {}
            ExprPtr parse(std::string& error) {
                ExprPtr e = orExpr();
                if (!m_error.empty() || peek().kind != Token::Kind::End) {
                    error = m_error.empty() ? "unexpected '" + peek().text + "' in expression" : m_error;
                    return nullptr;
                }
                return e;
            }

        private:
            const Token& peek() const { return m_t[m_i]; }
            bool isOp(std::initializer_list<const char*> ops) const {
                const Token& t = peek();
                if (t.kind != Token::Kind::Op && t.kind != Token::Kind::Ident) return false;
                for (const char* op : ops)
                    if (t.text == op) return true;
                return false;
            }
            static std::string canonical(const std::string& op) {
                if (op == "is" || op == "eq" || op == "=") return "==";
                if (op == "neq") return "!=";
                if (op == "lt") return "<";
                if (op == "lte") return "<=";
                if (op == "gt") return ">";
                if (op == "gte") return ">=";
                if (op == "&&") return "and";
                if (op == "||") return "or";
                if (op == "!") return "not";
                return op;
            }
            ExprPtr binary(ExprPtr left, const std::string& op, ExprPtr right) {
                auto e = std::make_unique<Expr>();
                e->kind = Expr::Kind::Binary;
                e->name = canonical(op);
                e->args.push_back(std::move(left));
                e->args.push_back(std::move(right));
                return e;
            }
            ExprPtr orExpr() {
                ExprPtr left = andExpr();
                while (left && isOp({"or", "||"})) {
                    const std::string op = m_t[m_i++].text;
                    left = binary(std::move(left), op, andExpr());
                }
                return left;
            }
            ExprPtr andExpr() {
                ExprPtr left = notExpr();
                while (left && isOp({"and", "&&"})) {
                    const std::string op = m_t[m_i++].text;
                    left = binary(std::move(left), op, notExpr());
                }
                return left;
            }
            ExprPtr notExpr() {
                if (isOp({"not", "!"})) {
                    ++m_i;
                    auto e = std::make_unique<Expr>();
                    e->kind = Expr::Kind::Unary;
                    e->name = "not";
                    e->args.push_back(notExpr());
                    return e->args.back() ? std::move(e) : nullptr;
                }
                return comparison();
            }
            ExprPtr comparison() {
                ExprPtr left = additive();
                while (left && isOp({"==", "!=", "<", "<=", ">", ">=", "is", "eq", "neq", "lt", "lte", "gt",
                                     "gte", "="})) {
                    const std::string op = m_t[m_i++].text;
                    left = binary(std::move(left), op, additive());
                }
                return left;
            }
            ExprPtr additive() {
                ExprPtr left = multiplicative();
                while (left && isOp({"+", "-"})) {
                    const std::string op = m_t[m_i++].text;
                    left = binary(std::move(left), op, multiplicative());
                }
                return left;
            }
            ExprPtr multiplicative() {
                ExprPtr left = unary();
                while (left && isOp({"*", "/", "%"})) {
                    const std::string op = m_t[m_i++].text;
                    left = binary(std::move(left), op, unary());
                }
                return left;
            }
            ExprPtr unary() {
                if (isOp({"-"})) {
                    ++m_i;
                    auto e = std::make_unique<Expr>();
                    e->kind = Expr::Kind::Unary;
                    e->name = "-";
                    e->args.push_back(unary());
                    return e->args.back() ? std::move(e) : nullptr;
                }
                return primary();
            }
            ExprPtr primary() {
                const Token t = peek();
                auto e = std::make_unique<Expr>();
                switch (t.kind) {
                case Token::Kind::Number:
                    ++m_i;
                    e->value = t.number;
                    return e;
                case Token::Kind::String:
                    ++m_i;
                    e->value = t.text;
                    return e;
                case Token::Kind::Variable:
                    ++m_i;
                    e->kind = Expr::Kind::Variable;
                    e->name = t.text;
                    return e;
                case Token::Kind::LParen: {
                    ++m_i;
                    ExprPtr inner = orExpr();
                    if (peek().kind != Token::Kind::RParen) return fail("missing ')'");
                    ++m_i;
                    return inner;
                }
                case Token::Kind::Ident:
                    ++m_i;
                    if (t.text == "true" || t.text == "false") {
                        e->value = t.text == "true";
                        return e;
                    }
                    if (peek().kind == Token::Kind::LParen) {
                        ++m_i;
                        e->kind = Expr::Kind::Call;
                        e->name = t.text;
                        while (peek().kind != Token::Kind::RParen) {
                            ExprPtr arg = orExpr();
                            if (!arg) return nullptr;
                            e->args.push_back(std::move(arg));
                            if (peek().kind == Token::Kind::Comma)
                                ++m_i;
                            else if (peek().kind != Token::Kind::RParen)
                                return fail("expected ',' or ')'");
                        }
                        ++m_i;
                        return e;
                    }
                    return fail("unknown word '" + t.text + "' (variables start with $)");
                default:
                    return fail(t.kind == Token::Kind::End ? "incomplete expression"
                                                           : "unexpected '" + t.text + "'");
                }
            }
            ExprPtr fail(std::string message) {
                if (m_error.empty()) m_error = std::move(message);
                return nullptr;
            }
            std::vector<Token> m_t;
            std::size_t m_i = 0;
            std::string m_error;
        };

        ExprPtr parseExpression(std::string_view text, std::string& error) {
            std::vector<Token> tokens;
            if (!tokenize(text, tokens, error)) return nullptr;
            return ExprParser(std::move(tokens)).parse(error);
        }

        // --- Instructions ---

        struct OptionEntry {
            std::string text;
            std::string id;
            std::vector<std::string> tags;
            std::shared_ptr<Expr> condition;
            std::size_t target = 0;
        };

        struct Instruction {
            enum class Op : std::uint8_t {
                Line,
                Options,
                Command,
                Set,
                Jump,
                Goto,
                GotoIfFalse,
                Stop
            };
            Op op = Op::Stop;
            std::string speaker; // Line
            std::string text;    // Line text / command text / jump node / set variable
            std::string id;
            std::vector<std::string> tags;
            std::shared_ptr<Expr> expr; // Set / GotoIfFalse
            std::size_t target = 0;     // Goto / GotoIfFalse
            std::vector<OptionEntry> options;
        };

        struct Node {
            std::string name;
            std::vector<Instruction> code;
        };

        struct Program {
            std::vector<Node> nodes;
            std::map<std::string, DialogueValue> declarations;
            const Node* find(std::string_view name) const {
                for (const Node& n : nodes)
                    if (n.name == name) return &n;
                return nullptr;
            }
        };

        // --- Parser ---

        struct SourceLine {
            int number = 0;
            int indent = 0;
            std::string text;
        };

        std::string trim(std::string_view s) {
            std::size_t a = 0, b = s.size();
            while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
            while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
            return std::string(s.substr(a, b - a));
        }

        // Splits "text #a #line:x" into text + tags
        void splitTags(std::string& text, std::vector<std::string>& tags, std::string& id) {
            std::size_t hash = std::string::npos;
            bool inBraces = false;
            for (std::size_t i = 0; i < text.size(); ++i) {
                if (text[i] == '{') inBraces = true;
                if (text[i] == '}') inBraces = false;
                if (text[i] == '#' && !inBraces &&
                    (i == 0 || std::isspace(static_cast<unsigned char>(text[i - 1])))) {
                    hash = i;
                    break;
                }
            }
            if (hash == std::string::npos) return;
            std::istringstream rest(text.substr(hash));
            std::string tag;
            while (rest >> tag) {
                if (tag.size() > 1 && tag[0] == '#') {
                    tag.erase(0, 1);
                    if (tag.rfind("line:", 0) == 0) id = tag.substr(5);
                    tags.push_back(tag);
                }
            }
            text = trim(text.substr(0, hash));
        }

        class ScriptParser {
        public:
            ScriptParser(std::vector<SourceLine> lines, std::string& error)
                : m_lines(std::move(lines)), m_error(error) {}

            bool parseNode(Node& node) {
                m_i = 0;
                return block(node, -1) && emitStop(node);
            }

        private:
            static bool emitStop(Node& node) {
                Instruction stop;
                stop.op = Instruction::Op::Stop;
                node.code.push_back(stop);
                return true;
            }
            bool fail(int line, const std::string& message) {
                m_error = "line " + std::to_string(line) + ": " + message;
                return false;
            }
            bool isCommand(const std::string& text, std::string_view keyword) const {
                if (text.rfind("<<", 0) != 0) return false;
                std::string inner = trim(std::string_view(text).substr(2));
                return inner.rfind(keyword, 0) == 0 &&
                       (inner.size() == keyword.size() ||
                        !std::isalnum(static_cast<unsigned char>(inner[keyword.size()])));
            }
            static std::string commandBody(const std::string& text) {
                const std::size_t end = text.rfind(">>");
                return trim(
                    std::string_view(text).substr(2, (end == std::string::npos ? text.size() : end) - 2));
            }

            // Statements with indent > parentIndent, until a line that ends the block
            bool block(Node& node, int parentIndent) {
                while (m_i < m_lines.size()) {
                    const SourceLine& line = m_lines[m_i];
                    if (line.indent <= parentIndent) return true;
                    const std::string& t = line.text;
                    if (isCommand(t, "elseif") || isCommand(t, "else") || isCommand(t, "endif")) return true;
                    if (t.rfind("->", 0) == 0) {
                        if (!options(node, line.indent)) return false;
                    } else if (isCommand(t, "if")) {
                        if (!ifBlock(node)) return false;
                    } else if (t.rfind("<<", 0) == 0) {
                        if (!command(node, line)) return false;
                        ++m_i;
                    } else {
                        Instruction ins;
                        ins.op = Instruction::Op::Line;
                        std::string text = t;
                        splitTags(text, ins.tags, ins.id);
                        // "Speaker: text" (no braces before the colon)
                        const std::size_t colon = text.find(':');
                        if (colon != std::string::npos && colon > 0 && text.find('{') > colon &&
                            text.substr(0, colon).find_first_of("\"<") == std::string::npos) {
                            ins.speaker = trim(std::string_view(text).substr(0, colon));
                            text = trim(std::string_view(text).substr(colon + 1));
                        }
                        ins.text = text;
                        node.code.push_back(std::move(ins));
                        ++m_i;
                    }
                }
                return true;
            }

            bool command(Node& node, const SourceLine& line) {
                if (line.text.find(">>") == std::string::npos) return fail(line.number, "missing '>>'");
                const std::string body = commandBody(line.text);
                Instruction ins;
                std::istringstream words(body);
                std::string keyword;
                words >> keyword;
                if (keyword == "set" || keyword == "declare") {
                    std::string rest = trim(std::string_view(body).substr(keyword.size()));
                    std::size_t split = rest.find(" to ");
                    std::size_t skip = 4;
                    if (split == std::string::npos) {
                        split = rest.find('=');
                        skip = 1;
                    }
                    if (rest.empty() || rest[0] != '$' || split == std::string::npos)
                        return fail(line.number, "expected <<" + keyword + " $variable to value>>");
                    const std::string variable = trim(std::string_view(rest).substr(1, split - 1));
                    std::string error;
                    std::shared_ptr<Expr> expr =
                        parseExpression(std::string_view(rest).substr(split + skip), error);
                    if (!expr) return fail(line.number, error);
                    ins.op = Instruction::Op::Set;
                    ins.text = variable;
                    ins.expr = std::move(expr);
                    if (keyword == "declare") {
                        declarations[variable] = ins.expr;
                        return true;
                    }
                } else if (keyword == "jump") {
                    std::string target;
                    words >> target;
                    if (target.empty()) return fail(line.number, "<<jump>> needs a node name");
                    ins.op = Instruction::Op::Jump;
                    ins.text = target;
                    jumps.emplace_back(line.number, target);
                } else if (keyword == "stop") {
                    ins.op = Instruction::Op::Stop;
                } else {
                    if (keyword.empty()) return fail(line.number, "empty command");
                    ins.op = Instruction::Op::Command;
                    ins.text = body;
                }
                node.code.push_back(std::move(ins));
                return true;
            }

            bool ifBlock(Node& node) {
                std::vector<std::size_t> toEnd;
                const int indent = m_lines[m_i].indent;
                bool sawElse = false;
                while (m_i < m_lines.size()) {
                    const SourceLine& line = m_lines[m_i];
                    const bool isIf = isCommand(line.text, "if") || isCommand(line.text, "elseif");
                    const bool isElse = isCommand(line.text, "else");
                    std::size_t conditional = 0;
                    if (isIf) {
                        if (sawElse) return fail(line.number, "<<elseif>> after <<else>>");
                        std::string body = commandBody(line.text);
                        body = trim(std::string_view(body).substr(body.rfind("if", 0) == 0 ? 2 : 6));
                        std::string error;
                        std::shared_ptr<Expr> cond = parseExpression(body, error);
                        if (!cond) return fail(line.number, error);
                        Instruction test;
                        test.op = Instruction::Op::GotoIfFalse;
                        test.expr = std::move(cond);
                        conditional = node.code.size();
                        node.code.push_back(std::move(test));
                    } else if (isElse) {
                        sawElse = true;
                    } else {
                        return fail(line.number, "expected <<elseif>>, <<else>> or <<endif>>");
                    }
                    ++m_i;
                    // Body: everything until the matching elseif/else/endif at any indent >= this if's... in
                    // practice Yarn bodies are indented or not; read statements until a branch keyword
                    if (!block(node, indent - 1)) return false;
                    if (m_i >= m_lines.size()) return fail(line.number, "missing <<endif>>");
                    Instruction jump;
                    jump.op = Instruction::Op::Goto;
                    toEnd.push_back(node.code.size());
                    node.code.push_back(jump);
                    if (isIf) node.code[conditional].target = node.code.size();
                    if (isCommand(m_lines[m_i].text, "endif")) {
                        ++m_i;
                        break;
                    }
                }
                for (std::size_t j : toEnd) node.code[j].target = node.code.size();
                return true;
            }

            bool options(Node& node, int indent) {
                const std::size_t at = node.code.size();
                Instruction group;
                group.op = Instruction::Op::Options;
                node.code.push_back(group);
                std::vector<std::size_t> toEnd;
                std::vector<OptionEntry> entries;
                while (m_i < m_lines.size() && m_lines[m_i].indent == indent &&
                       m_lines[m_i].text.rfind("->", 0) == 0) {
                    const SourceLine& line = m_lines[m_i];
                    OptionEntry entry;
                    std::string text = trim(std::string_view(line.text).substr(2));
                    // Trailing condition: -> text <<if cond>> #tags
                    const std::size_t cond = text.find("<<if");
                    std::string tail;
                    if (cond != std::string::npos) {
                        const std::size_t close = text.find(">>", cond);
                        if (close == std::string::npos) return fail(line.number, "missing '>>'");
                        std::string error;
                        entry.condition =
                            parseExpression(std::string_view(text).substr(cond + 4, close - cond - 4), error);
                        if (!entry.condition) return fail(line.number, error);
                        tail = text.substr(close + 2);
                        text = trim(text.substr(0, cond)) + " " + tail;
                    }
                    text = trim(text);
                    splitTags(text, entry.tags, entry.id);
                    entry.text = text;
                    entry.target = node.code.size();
                    ++m_i;
                    if (!block(node, indent)) return false;
                    Instruction jump;
                    jump.op = Instruction::Op::Goto;
                    toEnd.push_back(node.code.size());
                    node.code.push_back(jump);
                    entries.push_back(std::move(entry));
                }
                for (std::size_t j : toEnd) node.code[j].target = node.code.size();
                node.code[at].options = std::move(entries);
                return true;
            }

        public:
            std::map<std::string, std::shared_ptr<Expr>> declarations;
            std::vector<std::pair<int, std::string>> jumps;

        private:
            std::vector<SourceLine> m_lines;
            std::string& m_error;
            std::size_t m_i = 0;
        };

        // Evaluation of declarations needs no runner state
        DialogueValue constantValue(const Expr& e) {
            if (e.kind == Expr::Kind::Literal) return e.value;
            if (e.kind == Expr::Kind::Unary && e.name == "-" && e.args[0])
                return -constantValue(*e.args[0]).asNumber();
            return {};
        }

    } // namespace dialogue_detail

    using namespace dialogue_detail;

    // --- Program ---

    DialogueProgram::DialogueProgram() : m_program(std::make_unique<Program>()) {}
    DialogueProgram::~DialogueProgram() = default;
    DialogueProgram::DialogueProgram(DialogueProgram&&) noexcept = default;
    DialogueProgram& DialogueProgram::operator=(DialogueProgram&&) noexcept = default;

    bool DialogueProgram::parse(std::string_view script, std::string* error) {
        std::string err;
        std::vector<Node> nodes;
        std::map<std::string, DialogueValue> declarations;
        std::vector<std::pair<int, std::string>> jumps;
        std::istringstream in{std::string(script)};
        std::string raw;
        int number = 0;
        bool inHeader = true;
        Node current;
        std::vector<SourceLine> body;
        auto finishNode = [&]() -> bool {
            ScriptParser parser(std::move(body), err);
            body.clear();
            if (!parser.parseNode(current)) return false;
            for (auto& [name, expr] : parser.declarations) declarations[name] = constantValue(*expr);
            jumps.insert(jumps.end(), parser.jumps.begin(), parser.jumps.end());
            nodes.push_back(std::move(current));
            current = Node{};
            return true;
        };
        bool ok = true;
        while (ok && std::getline(in, raw)) {
            ++number;
            if (!raw.empty() && raw.back() == '\r') raw.pop_back();
            // Comments (outside strings)
            bool inString = false;
            for (std::size_t i = 0; i + 1 < raw.size(); ++i) {
                if (raw[i] == '"') inString = !inString;
                if (!inString && raw[i] == '/' && raw[i + 1] == '/' && (i == 0 || raw[i - 1] != ':')) {
                    raw.erase(i);
                    break;
                }
            }
            const std::string text = trim(raw);
            if (inHeader) {
                if (text.empty()) continue;
                if (text == "---") {
                    if (current.name.empty()) {
                        err = "line " + std::to_string(number) + ": node without a title";
                        ok = false;
                    }
                    inHeader = false;
                    continue;
                }
                const std::size_t colon = text.find(':');
                if (colon == std::string::npos) {
                    err = "line " + std::to_string(number) + ": expected 'title: Name' or '---'";
                    ok = false;
                    continue;
                }
                if (trim(std::string_view(text).substr(0, colon)) == "title")
                    current.name = trim(std::string_view(text).substr(colon + 1));
                continue;
            }
            if (text == "===") {
                ok = finishNode();
                inHeader = true;
                continue;
            }
            if (text.empty()) continue;
            int indent = 0;
            for (const char c : raw) {
                if (c == ' ')
                    ++indent;
                else if (c == '\t')
                    indent += 4;
                else
                    break;
            }
            body.push_back({number, indent, text});
        }
        if (ok && !inHeader)
            err = "line " + std::to_string(number) + ": missing '===' at the end of node '" + current.name +
                  "'";
        ok = ok && inHeader;
        // Every jump must reach a node (in this script or one parsed before)
        if (ok) {
            for (const auto& jump : jumps) {
                const int line = jump.first;
                const std::string& target = jump.second;
                const bool found =
                    m_program->find(target) ||
                    std::any_of(nodes.begin(), nodes.end(), [&](const Node& n) { return n.name == target; });
                if (!found) {
                    err = "line " + std::to_string(line) + ": <<jump " + target +
                          ">> to a node that doesn't exist";
                    ok = false;
                    break;
                }
            }
        }
        if (!ok) {
            if (error) *error = err;
            return false;
        }
        for (Node& n : nodes) m_program->nodes.push_back(std::move(n));
        for (auto& [name, value] : declarations) m_program->declarations[name] = value;
        return true;
    }

    bool DialogueProgram::hasNode(std::string_view name) const {
        return m_program->find(name) != nullptr;
    }

    std::vector<std::string> DialogueRunner::nodeSpeakers() const {
        std::vector<std::string> names;
        const dialogue_detail::Node* node = m_program->find(m_node);
        if (!node) return names;
        for (const Instruction& ins : node->code) {
            if (ins.speaker.empty() || std::find(names.begin(), names.end(), ins.speaker) != names.end())
                continue;
            names.push_back(ins.speaker);
        }
        return names;
    }

    std::vector<std::string> DialogueProgram::nodeNames() const {
        std::vector<std::string> names;
        for (const Node& n : m_program->nodes) names.push_back(n.name);
        return names;
    }

    std::vector<std::pair<std::string, std::string>> DialogueProgram::stringTable() const {
        std::vector<std::pair<std::string, std::string>> table;
        for (const Node& n : m_program->nodes)
            for (const Instruction& ins : n.code) {
                if (ins.op == Instruction::Op::Line && !ins.id.empty()) table.emplace_back(ins.id, ins.text);
                for (const OptionEntry& o : ins.options)
                    if (!o.id.empty()) table.emplace_back(o.id, o.text);
            }
        return table;
    }

    // --- Runner ---

    DialogueRunner::DialogueRunner(const DialogueProgram& program) : m_program(program.m_program.get()) {
        for (const auto& [name, value] : m_program->declarations) m_variables[name] = value;
    }

    bool DialogueRunner::start(std::string_view node) {
        if (!m_program->find(node)) return false;
        m_node = std::string(node);
        m_pc = 0;
        m_step = Step::End;
        m_started = true;
        ++m_visits[m_node];
        return true;
    }

    DialogueRunner::Step DialogueRunner::reload(const DialogueProgram& program) {
        m_program = program.m_program.get();
        for (const auto& [name, value] : m_program->declarations) m_variables.try_emplace(name, value);
        m_options.clear();
        m_optionTargets.clear();
        m_pc = 0;
        m_current = 0;
        m_step = Step::End;
        if (!m_started) return m_step;
        if (!m_program->find(m_node)) {
            m_started = false;
            return m_step;
        }
        return advance();
    }

    DialogueValue DialogueRunner::get(const std::string& variable) const {
        const auto it = m_variables.find(variable);
        return it == m_variables.end() ? DialogueValue() : it->second;
    }

    int DialogueRunner::visitCount(const std::string& node) const {
        const auto it = m_visits.find(node);
        return it == m_visits.end() ? 0 : it->second;
    }

    DialogueValue DialogueRunner::evaluate(const Expr& e) const {
        switch (e.kind) {
        case Expr::Kind::Literal: return e.value;
        case Expr::Kind::Variable: return get(e.name);
        case Expr::Kind::Unary: {
            const DialogueValue v = evaluate(*e.args[0]);
            return e.name == "not" ? DialogueValue(!v.truthy()) : DialogueValue(-v.asNumber());
        }
        case Expr::Kind::Call: {
            const std::string arg = e.args.empty() ? std::string() : evaluate(*e.args[0]).toString();
            if (e.name == "visited") return visitCount(arg) > 0;
            if (e.name == "visited_count") return visitCount(arg);
            return {};
        }
        case Expr::Kind::Binary: {
            const std::string& op = e.name;
            if (op == "and") return evaluate(*e.args[0]).truthy() && evaluate(*e.args[1]).truthy();
            if (op == "or") return evaluate(*e.args[0]).truthy() || evaluate(*e.args[1]).truthy();
            const DialogueValue a = evaluate(*e.args[0]);
            const DialogueValue b = evaluate(*e.args[1]);
            if (op == "==") return a == b;
            if (op == "!=") return !(a == b);
            if (op == "+") {
                if (a.type == DialogueValue::Type::String || b.type == DialogueValue::Type::String)
                    return a.toString() + b.toString();
                return a.asNumber() + b.asNumber();
            }
            const double x = a.asNumber(), y = b.asNumber();
            if (op == "-") return x - y;
            if (op == "*") return x * y;
            if (op == "/") return y == 0.0 ? 0.0 : x / y;
            if (op == "%") return y == 0.0 ? 0.0 : std::fmod(x, y);
            if (op == "<") return x < y;
            if (op == "<=") return x <= y;
            if (op == ">") return x > y;
            if (op == ">=") return x >= y;
            return {};
        }
        }
        return {};
    }

    std::string DialogueRunner::interpolate(const std::string& text) const {
        std::string out;
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (text[i] != '{') {
                out.push_back(text[i]);
                continue;
            }
            const std::size_t close = text.find('}', i);
            if (close == std::string::npos) {
                out.append(text, i, std::string::npos);
                break;
            }
            std::string error;
            const ExprPtr expr = parseExpression(std::string_view(text).substr(i + 1, close - i - 1), error);
            out += expr ? evaluate(*expr).toString() : text.substr(i, close - i + 1);
            i = close;
        }
        return out;
    }

    std::string DialogueRunner::localized(const std::string& id, const std::string& text) const {
        if (!id.empty() && m_localization && m_localization->has(id)) return m_localization->tr(id);
        return text;
    }

    void DialogueRunner::present(std::size_t pc) {
        const Node* node = m_program->find(m_node);
        const Instruction& ins = node->code[pc];
        m_current = pc;
        ++m_stepCount;
        if (ins.op == Instruction::Op::Line) {
            m_line = {ins.speaker, interpolate(localized(ins.id, ins.text)), ins.id, ins.tags};
            m_step = Step::Line;
        } else if (ins.op == Instruction::Op::Options) {
            m_options.clear();
            m_optionTargets.clear();
            for (const OptionEntry& o : ins.options) {
                DialogueOption option;
                option.text = interpolate(localized(o.id, o.text));
                option.id = o.id;
                option.tags = o.tags;
                option.available = !o.condition || evaluate(*o.condition).truthy();
                m_options.push_back(std::move(option));
                m_optionTargets.push_back(o.target);
            }
            m_step = Step::Options;
        } else if (ins.op == Instruction::Op::Command) {
            m_command.args.clear();
            // Split on spaces, keeping "quoted strings" together
            std::string word;
            bool quoted = false;
            const std::string text = interpolate(ins.text);
            std::vector<std::string> words;
            for (const char c : text) {
                if (c == '"') {
                    quoted = !quoted;
                    continue;
                }
                if (c == ' ' && !quoted) {
                    if (!word.empty()) words.push_back(word);
                    word.clear();
                } else {
                    word.push_back(c);
                }
            }
            if (!word.empty()) words.push_back(word);
            m_command.name = words.empty() ? std::string() : words.front();
            m_command.args.assign(words.begin() + (words.empty() ? 0 : 1), words.end());
            m_step = Step::Command;
        }
    }

    DialogueRunner::Step DialogueRunner::advance() {
        if (!m_started || m_step == Step::Options) return m_step;
        for (int guard = 0; guard < 100000; ++guard) {
            const Node* node = m_program->find(m_node);
            if (!node || m_pc >= node->code.size()) break;
            const std::size_t pc = m_pc++;
            const Instruction& ins = node->code[pc];
            switch (ins.op) {
            case Instruction::Op::Line:
            case Instruction::Op::Command:
            case Instruction::Op::Options: present(pc); return m_step;
            case Instruction::Op::Set: m_variables[ins.text] = evaluate(*ins.expr); break;
            case Instruction::Op::Goto: m_pc = ins.target; break;
            case Instruction::Op::GotoIfFalse:
                if (!evaluate(*ins.expr).truthy()) m_pc = ins.target;
                break;
            case Instruction::Op::Jump:
                m_node = ins.text;
                m_pc = 0;
                ++m_visits[m_node];
                break;
            case Instruction::Op::Stop:
                m_step = Step::End;
                m_started = false;
                return m_step;
            }
        }
        m_step = Step::End;
        m_started = false;
        return m_step;
    }

    void DialogueRunner::choose(std::size_t option) {
        if (m_step != Step::Options || option >= m_optionTargets.size() || !m_options[option].available)
            return;
        m_pc = m_optionTargets[option];
        m_step = Step::Line; // Not waiting any more; advance() continues
    }

    json::Value DialogueRunner::save() const {
        json::Value::Object state;
        state["node"] = m_node;
        state["running"] = m_started;
        state["pc"] = static_cast<double>(m_pc);
        state["current"] = static_cast<double>(m_current);
        state["step"] = static_cast<int>(m_step);
        json::Value::Object vars;
        for (const auto& [name, value] : m_variables) {
            json::Value::Object v;
            v["type"] = static_cast<int>(value.type);
            v["value"] = value.type == DialogueValue::Type::String ? json::Value(value.string)
                         : value.type == DialogueValue::Type::Bool ? json::Value(value.boolean)
                                                                   : json::Value(value.number);
            vars[name] = std::move(v);
        }
        state["variables"] = std::move(vars);
        json::Value::Object visits;
        for (const auto& [name, count] : m_visits) visits[name] = count;
        state["visits"] = std::move(visits);
        return state;
    }

    bool DialogueRunner::load(const json::Value& state) {
        if (!state.isObject()) return false;
        const bool running = state.boolean("running");
        const std::string node = state.string("node");
        const Node* n = m_program->find(node);
        const auto current = static_cast<std::size_t>(state.number("current"));
        const auto step = static_cast<Step>(state.integer("step", int(Step::End)));
        if (running && (!n || current >= n->code.size())) return false;
        std::map<std::string, DialogueValue> vars;
        for (const auto& [name, v] : state["variables"].asObject()) {
            switch (static_cast<DialogueValue::Type>(v.integer("type"))) {
            case DialogueValue::Type::Bool: vars[name] = v["value"].asBool(); break;
            case DialogueValue::Type::String: vars[name] = v["value"].asString(); break;
            default: vars[name] = v["value"].asNumber(); break;
            }
        }
        m_variables = std::move(vars);
        m_visits.clear();
        for (const auto& [name, count] : state["visits"].asObject()) m_visits[name] = count.asInt();
        m_node = node;
        m_started = running;
        m_pc = static_cast<std::size_t>(state.number("pc"));
        m_step = Step::End;
        if (running && (step == Step::Line || step == Step::Options || step == Step::Command)) {
            // Re-present what was on screen; advance() then continues after it
            m_pc = current + 1;
            present(current);
        }
        return true;
    }

} // namespace mge

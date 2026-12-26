#include <mge/core/Json.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace mge::json {

    namespace {

        const Value& nullValue() {
            static const Value kNull;
            return kNull;
        }

        class Parser {
        public:
            explicit Parser(std::string_view text) : m_text(text) {}

            ParseResult run() {
                ParseResult result;
                skipSpace();
                Value value;
                if (parseValue(value, 0)) {
                    skipSpace();
                    if (m_pos == m_text.size()) {
                        result.value = std::move(value);
                        return result;
                    }
                    fail("unexpected characters after the value");
                }
                result.error = m_error;
                return result;
            }

        private:
            static constexpr int kMaxDepth = 256;

            bool fail(const char* message) {
                if (m_error.empty()) {
                    int line = 1;
                    int column = 1;
                    for (std::size_t i = 0; i < m_pos && i < m_text.size(); ++i) {
                        if (m_text[i] == '\n') {
                            ++line;
                            column = 1;
                        } else {
                            ++column;
                        }
                    }
                    m_error = "line " + std::to_string(line) + ", column " + std::to_string(column) + ": " +
                              message;
                }
                return false;
            }

            void skipSpace() {
                while (m_pos < m_text.size() && (m_text[m_pos] == ' ' || m_text[m_pos] == '\t' ||
                                                 m_text[m_pos] == '\n' || m_text[m_pos] == '\r')) {
                    ++m_pos;
                }
            }

            bool literal(std::string_view word) {
                if (m_text.substr(m_pos, word.size()) != word) {
                    return fail("invalid literal");
                }
                m_pos += word.size();
                return true;
            }

            bool parseValue(Value& out, int depth) {
                if (depth > kMaxDepth) {
                    return fail("nesting too deep");
                }
                if (m_pos >= m_text.size()) {
                    return fail("unexpected end of input");
                }
                const char c = m_text[m_pos];
                switch (c) {
                case 'n': out = Value(); return literal("null");
                case 't': out = Value(true); return literal("true");
                case 'f': out = Value(false); return literal("false");
                case '"': {
                    std::string s;
                    if (!parseString(s)) return false;
                    out = Value(std::move(s));
                    return true;
                }
                case '[': return parseArray(out, depth);
                case '{': return parseObject(out, depth);
                default:
                    if (c == '-' || (c >= '0' && c <= '9')) {
                        return parseNumber(out);
                    }
                    return fail("unexpected character");
                }
            }

            bool parseNumber(Value& out) {
                const std::size_t start = m_pos;
                auto digits = [&] {
                    const std::size_t from = m_pos;
                    while (m_pos < m_text.size() && m_text[m_pos] >= '0' && m_text[m_pos] <= '9') ++m_pos;
                    return m_pos > from;
                };
                if (m_text[m_pos] == '-') ++m_pos;
                if (m_pos < m_text.size() && m_text[m_pos] == '0') {
                    ++m_pos;
                } else if (!digits()) {
                    return fail("invalid number");
                }
                if (m_pos < m_text.size() && m_text[m_pos] == '.') {
                    ++m_pos;
                    if (!digits()) return fail("invalid number");
                }
                if (m_pos < m_text.size() && (m_text[m_pos] == 'e' || m_text[m_pos] == 'E')) {
                    ++m_pos;
                    if (m_pos < m_text.size() && (m_text[m_pos] == '+' || m_text[m_pos] == '-')) ++m_pos;
                    if (!digits()) return fail("invalid number");
                }
                const std::string token(m_text.substr(start, m_pos - start));
                out = Value(std::strtod(token.c_str(), nullptr));
                return true;
            }

            static void appendUtf8(std::string& s, std::uint32_t cp) {
                if (cp < 0x80) {
                    s += static_cast<char>(cp);
                } else if (cp < 0x800) {
                    s += static_cast<char>(0xC0 | (cp >> 6));
                    s += static_cast<char>(0x80 | (cp & 0x3F));
                } else if (cp < 0x10000) {
                    s += static_cast<char>(0xE0 | (cp >> 12));
                    s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                    s += static_cast<char>(0x80 | (cp & 0x3F));
                } else {
                    s += static_cast<char>(0xF0 | (cp >> 18));
                    s += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
                    s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                    s += static_cast<char>(0x80 | (cp & 0x3F));
                }
            }

            bool hex4(std::uint32_t& out) {
                if (m_pos + 4 > m_text.size()) return fail("invalid \\u escape");
                out = 0;
                for (int i = 0; i < 4; ++i) {
                    const char h = m_text[m_pos++];
                    out <<= 4;
                    if (h >= '0' && h <= '9') {
                        out |= static_cast<std::uint32_t>(h - '0');
                    } else if (h >= 'a' && h <= 'f') {
                        out |= static_cast<std::uint32_t>(h - 'a' + 10);
                    } else if (h >= 'A' && h <= 'F') {
                        out |= static_cast<std::uint32_t>(h - 'A' + 10);
                    } else {
                        return fail("invalid \\u escape");
                    }
                }
                return true;
            }

            bool parseString(std::string& out) {
                ++m_pos; // Opening quote
                while (m_pos < m_text.size()) {
                    const char c = m_text[m_pos++];
                    if (c == '"') {
                        return true;
                    }
                    if (static_cast<unsigned char>(c) < 0x20) {
                        return fail("control character in string");
                    }
                    if (c != '\\') {
                        out += c;
                        continue;
                    }
                    if (m_pos >= m_text.size()) break;
                    const char e = m_text[m_pos++];
                    switch (e) {
                    case '"': out += '"'; break;
                    case '\\': out += '\\'; break;
                    case '/': out += '/'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break;
                    case 't': out += '\t'; break;
                    case 'u': {
                        std::uint32_t cp = 0;
                        if (!hex4(cp)) return false;
                        if (cp >= 0xD800 && cp <= 0xDBFF) { // Surrogate pair
                            std::uint32_t low = 0;
                            if (m_text.substr(m_pos, 2) != "\\u") return fail("unpaired surrogate");
                            m_pos += 2;
                            if (!hex4(low) || low < 0xDC00 || low > 0xDFFF) return fail("unpaired surrogate");
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                        } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                            return fail("unpaired surrogate");
                        }
                        appendUtf8(out, cp);
                        break;
                    }
                    default: --m_pos; return fail("invalid escape");
                    }
                }
                return fail("unterminated string");
            }

            bool parseArray(Value& out, int depth) {
                ++m_pos;
                Value::Array items;
                skipSpace();
                if (m_pos < m_text.size() && m_text[m_pos] == ']') {
                    ++m_pos;
                    out = Value(std::move(items));
                    return true;
                }
                while (true) {
                    skipSpace();
                    Value item;
                    if (!parseValue(item, depth + 1)) return false;
                    items.push_back(std::move(item));
                    skipSpace();
                    if (m_pos >= m_text.size()) return fail("unterminated array");
                    if (m_text[m_pos] == ',') {
                        ++m_pos;
                        continue;
                    }
                    if (m_text[m_pos] == ']') {
                        ++m_pos;
                        out = Value(std::move(items));
                        return true;
                    }
                    return fail("expected ',' or ']'");
                }
            }

            bool parseObject(Value& out, int depth) {
                ++m_pos;
                Value::Object members;
                skipSpace();
                if (m_pos < m_text.size() && m_text[m_pos] == '}') {
                    ++m_pos;
                    out = Value(std::move(members));
                    return true;
                }
                while (true) {
                    skipSpace();
                    if (m_pos >= m_text.size() || m_text[m_pos] != '"') return fail("expected a key");
                    std::string key;
                    if (!parseString(key)) return false;
                    skipSpace();
                    if (m_pos >= m_text.size() || m_text[m_pos] != ':') return fail("expected ':'");
                    ++m_pos;
                    skipSpace();
                    Value item;
                    if (!parseValue(item, depth + 1)) return false;
                    members[key] = std::move(item); // Duplicate keys: the last one wins
                    skipSpace();
                    if (m_pos >= m_text.size()) return fail("unterminated object");
                    if (m_text[m_pos] == ',') {
                        ++m_pos;
                        continue;
                    }
                    if (m_text[m_pos] == '}') {
                        ++m_pos;
                        out = Value(std::move(members));
                        return true;
                    }
                    return fail("expected ',' or '}'");
                }
            }

            std::string_view m_text;
            std::size_t m_pos = 0;
            std::string m_error;
        };

        void writeString(std::string& out, const std::string& s) {
            out += '"';
            for (const char c : s) {
                switch (c) {
                case '"': out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                case '\b': out += "\\b"; break;
                case '\f': out += "\\f"; break;
                default:
                    if (static_cast<unsigned char>(c) < 0x20) {
                        char buf[8];
                        std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                        out += buf;
                    } else {
                        out += c;
                    }
                }
            }
            out += '"';
        }

        void writeValue(std::string& out, const Value& v, int indent, int level) {
            auto newline = [&](int lvl) {
                if (indent >= 0) {
                    out += '\n';
                    out.append(static_cast<std::size_t>(indent * lvl), ' ');
                }
            };
            switch (v.type()) {
            case Value::Type::Null: out += "null"; break;
            case Value::Type::Bool: out += v.asBool() ? "true" : "false"; break;
            case Value::Type::Number: {
                const double n = v.asNumber();
                if (!std::isfinite(n)) {
                    out += "null"; // JSON has no inf/nan
                } else if (n == std::floor(n) && std::fabs(n) < 9e15) {
                    out += std::to_string(static_cast<long long>(n));
                } else {
                    char buf[32];
                    // 0.1 and not 0.10000000000000001, unless it needs all of it to come back the same
                    std::snprintf(buf, sizeof(buf), "%.15g", n);
                    if (std::strtod(buf, nullptr) != n) std::snprintf(buf, sizeof(buf), "%.17g", n);
                    out += buf;
                }
                break;
            }
            case Value::Type::String: writeString(out, v.asString()); break;
            case Value::Type::Array: {
                out += '[';
                bool first = true;
                for (const Value& item : v.asArray()) {
                    if (!first) out += ',';
                    first = false;
                    newline(level + 1);
                    writeValue(out, item, indent, level + 1);
                }
                if (!first) newline(level);
                out += ']';
                break;
            }
            case Value::Type::Object: {
                out += '{';
                bool first = true;
                for (const auto& [key, item] : v.asObject()) {
                    if (!first) out += ',';
                    first = false;
                    newline(level + 1);
                    writeString(out, key);
                    out += indent >= 0 ? ": " : ":";
                    writeValue(out, item, indent, level + 1);
                }
                if (!first) newline(level);
                out += '}';
                break;
            }
            }
        }

    } // namespace

    int Value::asInt(int fallback) const {
        constexpr double kLowest = std::numeric_limits<int>::min();
        constexpr double kHighest = std::numeric_limits<int>::max();
        if (!isNumber() || std::isnan(m_number)) return fallback;
        return static_cast<int>(std::clamp(m_number, kLowest, kHighest));
    }
    const std::string& Value::asString() const {
        static const std::string kEmpty;
        return isString() ? m_string : kEmpty;
    }

    const Value::Array& Value::asArray() const {
        static const Array kEmpty;
        return isArray() ? m_array : kEmpty;
    }

    const Value::Object& Value::asObject() const {
        static const Object kEmpty;
        return isObject() ? m_object : kEmpty;
    }

    Value::Array& Value::array() {
        if (!isArray()) {
            *this = Value(Array{});
        }
        return m_array;
    }

    Value::Object& Value::object() {
        if (!isObject()) {
            *this = Value(Object{});
        }
        return m_object;
    }

    const Value& Value::operator[](std::string_view key) const {
        if (!isObject()) return nullValue();
        const auto it = m_object.find(key);
        return it == m_object.end() ? nullValue() : it->second;
    }

    const Value& Value::operator[](std::size_t index) const {
        return isArray() && index < m_array.size() ? m_array[index] : nullValue();
    }

    bool Value::contains(std::string_view key) const {
        return isObject() && m_object.find(key) != m_object.end();
    }

    std::size_t Value::size() const {
        return isArray() ? m_array.size() : isObject() ? m_object.size() : 0;
    }

    std::string Value::string(std::string_view key, const std::string& fallback) const {
        const Value& v = (*this)[key];
        return v.isString() ? v.m_string : fallback;
    }

    bool Value::operator==(const Value& other) const {
        if (m_type != other.m_type) return false;
        switch (m_type) {
        case Type::Null: return true;
        case Type::Bool: return m_bool == other.m_bool;
        case Type::Number: return m_number == other.m_number;
        case Type::String: return m_string == other.m_string;
        case Type::Array: return m_array == other.m_array;
        case Type::Object: return m_object == other.m_object;
        }
        return false;
    }

    ParseResult parse(std::string_view text) {
        return Parser(text).run();
    }

    std::string write(const Value& value, int indent) {
        std::string out;
        writeValue(out, value, indent, 0);
        return out;
    }

} // namespace mge::json

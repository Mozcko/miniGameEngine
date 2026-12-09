#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Minimal JSON (RFC 8259) for data files: Tiled maps, Aseprite sheets, settings (#216). Reads into a tree of
// json::Value and writes it back. Numbers are doubles; objects keep their keys sorted (std::map).
namespace mge::json {

    class Value {
    public:
        enum class Type : std::uint8_t {
            Null,
            Bool,
            Number,
            String,
            Array,
            Object
        };
        using Array = std::vector<Value>;
        using Object = std::map<std::string, Value, std::less<>>;

        Value() = default;
        Value(std::nullptr_t) {}
        Value(bool b) : m_type(Type::Bool), m_bool(b) {}
        Value(double n) : m_type(Type::Number), m_number(n) {}
        Value(int n) : m_type(Type::Number), m_number(n) {}
        Value(const char* s) : m_type(Type::String), m_string(s) {}
        Value(std::string s) : m_type(Type::String), m_string(std::move(s)) {}
        Value(Array a) : m_type(Type::Array), m_array(std::move(a)) {}
        Value(Object o) : m_type(Type::Object), m_object(std::move(o)) {}

        Type type() const { return m_type; }
        bool isNull() const { return m_type == Type::Null; }
        bool isBool() const { return m_type == Type::Bool; }
        bool isNumber() const { return m_type == Type::Number; }
        bool isString() const { return m_type == Type::String; }
        bool isArray() const { return m_type == Type::Array; }
        bool isObject() const { return m_type == Type::Object; }

        // Typed reads with a fallback when the type does not match
        bool asBool(bool fallback = false) const { return isBool() ? m_bool : fallback; }
        double asNumber(double fallback = 0.0) const { return isNumber() ? m_number : fallback; }
        int asInt(int fallback = 0) const { return isNumber() ? static_cast<int>(m_number) : fallback; }
        const std::string& asString() const;
        const Array& asArray() const;
        const Object& asObject() const;
        Array& array();   // Turns a null value into an empty array
        Object& object(); // Turns a null value into an empty object

        // Object member (a shared null value if missing or not an object)
        const Value& operator[](std::string_view key) const;
        // Array element (null if out of range or not an array)
        const Value& operator[](std::size_t index) const;
        bool contains(std::string_view key) const;
        std::size_t size() const; // Array or object size, else 0

        // Shorthands: member as a type, with a fallback
        double number(std::string_view key, double fallback = 0.0) const {
            return (*this)[key].asNumber(fallback);
        }
        int integer(std::string_view key, int fallback = 0) const { return (*this)[key].asInt(fallback); }
        bool boolean(std::string_view key, bool fallback = false) const {
            return (*this)[key].asBool(fallback);
        }
        std::string string(std::string_view key, const std::string& fallback = {}) const;

        bool operator==(const Value& other) const;
        bool operator!=(const Value& other) const { return !(*this == other); }

    private:
        Type m_type = Type::Null;
        bool m_bool = false;
        double m_number = 0.0;
        std::string m_string;
        Array m_array;
        Object m_object;
    };

    struct ParseResult {
        std::optional<Value> value; // Empty on error
        std::string error;          // "line L, column C: message"
        explicit operator bool() const { return value.has_value(); }
    };

    // Strict JSON (no comments or trailing commas); depth limited to 256
    ParseResult parse(std::string_view text);

    // indent < 0 → compact; otherwise pretty-printed with that many spaces
    std::string write(const Value& value, int indent = -1);

} // namespace mge::json

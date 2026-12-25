#pragma once

#include <mge/core/AssetManager.h>
#include <mge/core/Assets.h>
#include <mge/core/Json.h>
#include <mge/core/Log.h>
#include <mge/gameplay/Attributes.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Internal: reads the module's data files (abilities, …), with errors that say where, and builds their
// schemas
namespace mge::gameplay_detail {

    inline constexpr std::array<const char*, 4> kModifierOpNames{"add", "percent", "multiply", "override"};

    class DataReader {
    public:
        explicit DataReader(std::vector<std::string>* errors) : m_errors(errors) {}
        bool good() const { return m_good; }

        void error(const std::string& path, const std::string& message) {
            m_good = false;
            if (m_errors) {
                m_errors->push_back(path + ": " + message);
            }
        }
        // False, and an error, if it isn't an object. Another one for each member that isn't in `known`
        bool object(const json::Value& value, const std::string& path,
                    std::initializer_list<std::string_view> known) {
            if (!value.isObject()) {
                error(path, "expected an object");
                return false;
            }
            for (const auto& member : value.asObject()) {
                bool found = false;
                for (const std::string_view name : known) {
                    found = found || member.first == name;
                }
                if (!found) {
                    error(path + "/" + member.first, "unknown member");
                }
            }
            return true;
        }
        // The rest read a member, if it's there

        void number(const json::Value& object, const char* key, const std::string& path, float& out) {
            const json::Value& value = object[key];
            if (value.isNumber() && std::isfinite(static_cast<float>(value.asNumber()))) {
                out = static_cast<float>(value.asNumber());
            } else if (object.contains(key)) {
                error(path + "/" + key, "expected a number");
            }
        }
        void notNegative(const json::Value& object, const char* key, const std::string& path, float& out) {
            number(object, key, path, out);
            if (out < 0.0f) {
                error(path + "/" + key, "it can't be negative");
            }
        }
        void integer(const json::Value& object, const char* key, const std::string& path, int least,
                     int& out) {
            const json::Value& value = object[key];
            const double number = value.asNumber();
            if (value.isNumber() && number == std::floor(number) && number >= least && number <= 1e9) {
                out = static_cast<int>(number);
            } else if (object.contains(key)) {
                error(path + "/" + key, "expected a whole number, " + std::to_string(least) + " or more");
            }
        }
        void boolean(const json::Value& object, const char* key, const std::string& path, bool& out) {
            if (object[key].isBool()) {
                out = object[key].asBool();
            } else if (object.contains(key)) {
                error(path + "/" + key, "expected true or false");
            }
        }
        void text(const json::Value& object, const char* key, const std::string& path, std::string& out) {
            if (object[key].isString()) {
                out = object[key].asString();
            } else if (object.contains(key)) {
                error(path + "/" + key, "expected a text");
            }
        }
        void names(const json::Value& object, const char* key, const std::string& path,
                   std::vector<std::string>& out) {
            const std::string here = path + "/" + key;
            for (std::size_t i = 0; i < list(object, key, path); ++i) {
                const json::Value& item = object[key][i];
                if (item.isString() && !item.asString().empty()) {
                    out.push_back(item.asString());
                } else {
                    error(here + "/" + std::to_string(i), "expected a name");
                }
            }
        }
        // How many it has; 0, and an error, if it isn't a list
        std::size_t list(const json::Value& object, const char* key, const std::string& path) {
            if (object.contains(key) && !object[key].isArray()) {
                error(path + "/" + key, "expected a list");
            }
            return object[key].isArray() ? object[key].size() : 0;
        }
        // The members of an object, or none, and an error if it's something else
        const json::Value::Object& members(const json::Value& object, const char* key,
                                           const std::string& path) {
            if (object.contains(key) && !object[key].isObject()) {
                error(path + "/" + key, "expected an object");
            }
            return object[key].asObject();
        }
        // One of `options`: its place
        template <std::size_t Count>
        std::optional<std::size_t> choice(const json::Value& object, const char* key, const std::string& path,
                                          const std::array<const char*, Count>& options) {
            for (std::size_t i = 0; object[key].isString() && i < Count; ++i) {
                if (object[key].asString() == options[i]) {
                    return i;
                }
            }
            if (object.contains(key)) {
                std::string all;
                for (const char* option : options) {
                    all += (all.empty() ? "\"" : ", \"") + std::string(option) + "\"";
                }
                error(path + "/" + key, "expected one of " + all);
            }
            return std::nullopt;
        }
        // [{"attribute": "speed", "op": "percent", "value": -0.5, "priority": 0}, …]
        void modifiers(const json::Value& object, const char* key, const std::string& path,
                       std::vector<AttributeModifier>& out) {
            for (std::size_t i = 0; i < list(object, key, path); ++i) {
                const json::Value& item = object[key][i];
                const std::string here = path + "/" + key + "/" + std::to_string(i);
                if (!this->object(item, here, {"attribute", "op", "value", "priority"})) {
                    continue;
                }
                AttributeModifier modifier;
                text(item, "attribute", here, modifier.attribute);
                if (modifier.attribute.empty()) {
                    error(here, "it needs an \"attribute\"");
                }
                if (const auto op = choice(item, "op", here, kModifierOpNames)) {
                    modifier.op = static_cast<ModifierOp>(*op);
                }
                number(item, "value", here, modifier.value);
                if (item.contains("priority") && !item["priority"].isNumber()) {
                    error(here + "/priority", "expected a number");
                }
                modifier.priority = item.integer("priority");
                out.push_back(std::move(modifier));
            }
        }

    private:
        std::vector<std::string>* m_errors;
        bool m_good = true;
    };

    // "format" and "version" of a file
    inline bool readHeader(DataReader& reader, const json::Value& file, const char* format) {
        if (!file.isObject() || file.string("format") != format) {
            reader.error("/format", std::string("expected \"") + format + "\"");
            return false;
        }
        if (file.contains("version") && file["version"] != json::Value(1)) {
            reader.error("/version", "this engine reads version 1");
        }
        return true;
    }

    // Reads with `parse(value, &errors)`
    template <typename Parse>
    auto parseDataText(std::string_view text, std::vector<std::string>* errors, Parse parse)
        -> decltype(parse(std::declval<const json::Value&>(), errors)) {
        const json::ParseResult file = json::parse(text);
        if (!file) {
            if (errors) {
                errors->push_back(": " + file.error);
            }
            return std::nullopt;
        }
        return parse(*file.value, errors);
    }

    // Reads with `parse(text, &errors)`, and logs what is wrong with a file
    template <typename T, typename Parse> void registerDataLoader(AssetManager& assets, Parse parse) {
        AssetLoader<T> loader;
        loader.read = [parse](const std::filesystem::path& path) -> std::optional<T> {
            const std::optional<std::vector<std::uint8_t>> bytes = readAssetFile(path);
            if (!bytes) {
                return std::nullopt;
            }
            std::vector<std::string> errors;
            std::optional<T> data =
                parse(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()), &errors);
            for (const std::string& error : errors) {
                MGE_LOG_WARN("Gameplay", path.string(), " ", error);
            }
            return data;
        };
        assets.registerLoader(std::move(loader));
    }

    // --- Pieces of schemas ---

    using SchemaMembers = json::Value::Object;

    inline json::Value schemaOf(const char* type, const char* description = nullptr) {
        json::Value::Object schema{{"type", type}};
        if (description) {
            schema["description"] = description;
        }
        return schema;
    }
    inline json::Value schemaAtLeast(const char* type, double least, const char* description = nullptr) {
        json::Value schema = schemaOf(type, description);
        schema.object()["minimum"] = least;
        return schema;
    }
    inline json::Value schemaList(json::Value items, const char* description = nullptr) {
        json::Value schema = schemaOf("array", description);
        schema.object()["items"] = std::move(items);
        return schema;
    }
    inline json::Value schemaNames(const char* description) {
        return schemaList(json::Value::Object{{"type", "string"}, {"minLength", 1}}, description);
    }
    // An object with any names, whose members all look like `item`
    inline json::Value schemaMap(json::Value item, const char* description = nullptr) {
        json::Value schema = schemaOf("object", description);
        schema.object()["additionalProperties"] = std::move(item);
        return schema;
    }
    inline json::Value schemaObject(SchemaMembers members, json::Value::Array required = {}) {
        json::Value::Object schema{{"type", "object"}, {"additionalProperties", false}};
        schema["properties"] = std::move(members);
        if (!required.empty()) {
            schema["required"] = std::move(required);
        }
        return schema;
    }
    template <std::size_t Count>
    json::Value schemaChoice(const std::array<const char*, Count>& options,
                             const char* description = nullptr) {
        json::Value schema = schemaOf("string", description);
        schema.object()["enum"] = json::Value::Array(options.begin(), options.end());
        return schema;
    }
    inline json::Value schemaModifiers(const char* description) {
        return schemaList(
            schemaObject({{"attribute", schemaOf("string")},
                          {"op", schemaChoice(kModifierOpNames, "percent: 0.2 = +20 %. Default add")},
                          {"value", schemaOf("number")},
                          {"priority", schemaOf("number", "Between overrides: the highest one wins")}},
                         {"attribute", "value"}),
            description);
    }
    // The whole file: `members` besides "format" and "version"
    inline json::Value schemaFile(const char* format, const char* fileName, const char* title,
                                  const char* description, SchemaMembers members) {
        members["format"] = json::Value::Object{{"const", format}};
        members["version"] = json::Value::Object{{"const", 1}};
        json::Value schema = schemaObject(std::move(members), {"format"});
        schema.object()["$schema"] = "https://json-schema.org/draft/2020-12/schema";
        schema.object()["$id"] =
            std::string("https://github.com/Mozcko/miniGameEngine/blob/main/docs/schemas/") + fileName;
        schema.object()["title"] = title;
        schema.object()["description"] = description;
        return schema;
    }

} // namespace mge::gameplay_detail

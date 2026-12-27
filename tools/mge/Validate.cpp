#include "Validate.h"

#include <mge/narrative/ChapterManifest.h>
#include <mge/narrative/ChoiceLog.h>
#include <mge/narrative/Cutscene.h>
#include <mge/narrative/ShotDirector.h>
#include <mge/core/AssetPack.h>
#include <mge/core/anim/Face.h>
#include <mge/core/anim/BodyGesture.h>
#include <mge/core/anim/LipSync.h>
#include <mge/core/dialogue/Dialogue.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/serial/Reflection.h>
#include <mge/gameplay/AbilityData.h>
#include <mge/gameplay/ItemData.h>
#include <mge/gameplay/QuestData.h>
#include <mge/gameplay/GameplayReflection.h>
#include <mge/physics/PhysicsReflection.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>

namespace mge::cli {

    namespace {
        // --- JSON locations ---
        class JsonLocator {
        public:
            explicit JsonLocator(std::string_view text) : m_text(text) {}

            std::map<std::string, std::pair<int, int>> run() {
                skipSpace();
                value("", true);
                return std::move(m_found);
            }

        private:
            bool done() const { return m_pos >= m_text.size(); }
            char peek() const { return done() ? '\0' : m_text[m_pos]; }
            void advance() {
                if (done()) return;
                if (m_text[m_pos] == '\n') {
                    ++m_line;
                    m_column = 1;
                } else {
                    ++m_column;
                }
                ++m_pos;
            }
            void skipSpace() {
                while (!done() && std::isspace(static_cast<unsigned char>(peek()))) advance();
            }
            std::string string() { // At the opening quote; returns the raw contents (escapes kept as written)
                std::string out;
                advance();
                while (!done() && peek() != '"') {
                    if (peek() == '\\') {
                        advance();
                        const char c = peek();
                        out.push_back(c == 'n' ? '\n' : c == 't' ? '\t' : c);
                    } else {
                        out.push_back(peek());
                    }
                    advance();
                }
                advance();
                return out;
            }
            void value(const std::string& pointer, bool record) {
                if (record) m_found.emplace(pointer, std::make_pair(m_line, m_column));
                const char c = peek();
                if (c == '{') {
                    advance();
                    skipSpace();
                    while (!done() && peek() != '}') {
                        if (peek() != '"') return; // Malformed: the parser reports it
                        const std::pair<int, int> at{m_line, m_column};
                        const std::string key = string();
                        const std::string child = pointer + "/" + jsonPointerEscape(key);
                        m_found.emplace(child, at);
                        skipSpace();
                        if (peek() != ':') return;
                        advance();
                        skipSpace();
                        value(child, false);
                        skipSpace();
                        if (peek() == ',') {
                            advance();
                            skipSpace();
                        }
                    }
                    advance();
                } else if (c == '[') {
                    advance();
                    skipSpace();
                    for (std::size_t index = 0; !done() && peek() != ']'; ++index) {
                        value(pointer + "/" + std::to_string(index), true);
                        skipSpace();
                        if (peek() == ',') {
                            advance();
                            skipSpace();
                        } else if (peek() != ']') {
                            return;
                        }
                    }
                    advance();
                } else if (c == '"') {
                    string();
                } else {
                    while (!done() && peek() != ',' && peek() != '}' && peek() != ']' &&
                           !std::isspace(static_cast<unsigned char>(peek())))
                        advance();
                }
            }

            std::string_view m_text;
            std::size_t m_pos = 0;
            int m_line = 1;
            int m_column = 1;
            std::map<std::string, std::pair<int, int>> m_found;
        };

        // --- Schema validation ---
        std::string typeOf(const json::Value& v) {
            switch (v.type()) {
            case json::Value::Type::Null: return "null";
            case json::Value::Type::Bool: return "boolean";
            case json::Value::Type::Number: return "number";
            case json::Value::Type::String: return "string";
            case json::Value::Type::Array: return "array";
            case json::Value::Type::Object: return "object";
            }
            return "null";
        }

        bool hasType(const json::Value& v, const std::string& type) {
            if (type == "integer") return v.isNumber() && std::floor(v.asNumber()) == v.asNumber();
            return typeOf(v) == type;
        }

        std::string describe(const json::Value& v) {
            std::string text = json::write(v);
            return text.size() > 40 ? text.substr(0, 37) + "..." : text;
        }

        void addSchemaError(std::vector<Diagnostic>& out, const std::string& pointer,
                            const std::string& keyword, std::string message) {
            Diagnostic d;
            d.path = pointer;
            d.code = "schema." + keyword;
            d.message = std::move(message);
            out.push_back(std::move(d));
        }

        const json::Value* resolveRef(const json::Value& root, const std::string& ref) {
            if (ref.rfind("#/$defs/", 0) != 0) return nullptr;
            const json::Value& defs = root["$defs"];
            const std::string name = ref.substr(8);
            return defs.contains(name) ? &defs[name] : nullptr;
        }

        void validateNode(const json::Value& root, const json::Value& schema, const json::Value& value,
                          std::vector<Diagnostic>& out, const std::string& pointer) {
            if (!schema.isObject()) return;
            if (schema.contains("$ref")) {
                const json::Value* target = resolveRef(root, schema["$ref"].asString());
                if (!target) {
                    addSchemaError(out, pointer, "ref", "unresolved $ref " + schema["$ref"].asString());
                    return;
                }
                validateNode(root, *target, value, out, pointer);
            }
            if (schema.contains("type")) {
                const json::Value& type = schema["type"];
                bool ok = false;
                std::string expected;
                if (type.isString()) {
                    ok = hasType(value, type.asString());
                    expected = type.asString();
                } else {
                    for (std::size_t i = 0; i < type.size(); ++i) {
                        ok = ok || hasType(value, type[i].asString());
                        expected += (i ? " or " : "") + type[i].asString();
                    }
                }
                if (!ok) {
                    addSchemaError(out, pointer, "type", "expected " + expected + ", got " + typeOf(value));
                    return; // The other keywords would only repeat it
                }
            }
            if (schema.contains("const") && json::write(schema["const"]) != json::write(value))
                addSchemaError(out, pointer, "const",
                               "expected " + describe(schema["const"]) + ", got " + describe(value));
            if (schema.contains("enum")) {
                const json::Value& options = schema["enum"];
                bool found = false;
                for (std::size_t i = 0; i < options.size() && !found; ++i)
                    found = json::write(options[i]) == json::write(value);
                if (!found)
                    addSchemaError(out, pointer, "enum",
                                   describe(value) + " is not one of " + describe(options));
            }
            if (value.isNumber()) {
                if (schema.contains("minimum") && value.asNumber() < schema["minimum"].asNumber())
                    addSchemaError(out, pointer, "minimum",
                                   describe(value) + " is below " + describe(schema["minimum"]));
                if (schema.contains("maximum") && value.asNumber() > schema["maximum"].asNumber())
                    addSchemaError(out, pointer, "maximum",
                                   describe(value) + " is above " + describe(schema["maximum"]));
            }
            if (value.isString() && schema.contains("minLength") &&
                value.asString().size() < std::size_t(schema["minLength"].asNumber()))
                addSchemaError(out, pointer, "minLength", "string is too short");
            if (value.isArray()) {
                const std::size_t n = value.size();
                if (schema.contains("minItems") && n < std::size_t(schema["minItems"].asNumber()))
                    addSchemaError(out, pointer, "minItems",
                                   "expected at least " + describe(schema["minItems"]) + " items, got " +
                                       std::to_string(n));
                if (schema.contains("maxItems") && n > std::size_t(schema["maxItems"].asNumber()))
                    addSchemaError(out, pointer, "maxItems",
                                   "expected at most " + describe(schema["maxItems"]) + " items, got " +
                                       std::to_string(n));
                std::size_t first = 0;
                if (schema.contains("prefixItems")) {
                    const json::Value& prefix = schema["prefixItems"];
                    for (; first < prefix.size() && first < n; ++first)
                        validateNode(root, prefix[first], value[first], out,
                                     pointer + "/" + std::to_string(first));
                }
                if (schema.contains("items"))
                    for (std::size_t i = first; i < n; ++i)
                        validateNode(root, schema["items"], value[i], out, pointer + "/" + std::to_string(i));
            }
            if (value.isObject()) {
                if (schema.contains("required")) {
                    const json::Value& required = schema["required"];
                    for (std::size_t i = 0; i < required.size(); ++i)
                        if (!value.contains(required[i].asString()))
                            addSchemaError(out, pointer, "required",
                                           "missing required property \"" + required[i].asString() + "\"");
                }
                const json::Value& properties = schema["properties"];
                for (const auto& [key, child] : value.asObject()) {
                    const std::string childPointer = pointer + "/" + jsonPointerEscape(key);
                    if (properties.contains(key)) {
                        validateNode(root, properties[key], child, out, childPointer);
                    } else if (schema.contains("additionalProperties")) {
                        const json::Value& extra = schema["additionalProperties"];
                        if (extra.isBool() && !extra.asBool())
                            addSchemaError(out, childPointer, "additionalProperties",
                                           "unknown property \"" + key + "\"");
                        else if (extra.isObject())
                            validateNode(root, extra, child, out, childPointer);
                    }
                }
            }
            if (schema.contains("anyOf")) {
                const json::Value& options = schema["anyOf"];
                bool matched = false;
                for (std::size_t i = 0; i < options.size() && !matched; ++i) {
                    std::vector<Diagnostic> trial;
                    validateNode(root, options[i], value, trial, pointer);
                    matched = trial.empty();
                }
                if (!matched) addSchemaError(out, pointer, "anyOf", "matches none of the allowed shapes");
            }
        }

        // --- Shapes of reflected fields, from their default values ---
        json::Value shapeOf(const json::Value& example) {
            json::Value::Object shape;
            switch (example.type()) {
            case json::Value::Type::Null: return shape; // Anything
            case json::Value::Type::Bool: shape["type"] = "boolean"; break;
            case json::Value::Type::Number: shape["type"] = "number"; break;
            case json::Value::Type::String: shape["type"] = "string"; break;
            case json::Value::Type::Object: shape["type"] = "object"; break;
            case json::Value::Type::Array: {
                shape["type"] = "array";
                const std::size_t n = example.size();
                bool numbers = n > 0;
                for (std::size_t i = 0; i < n; ++i) numbers = numbers && example[i].isNumber();
                if (numbers) { // glm vectors and quaternions: fixed length
                    json::Value::Object item;
                    item["type"] = "number";
                    shape["items"] = std::move(item);
                    shape["minItems"] = double(n);
                    shape["maxItems"] = double(n);
                }
                break;
            }
            }
            return shape;
        }

        std::size_t editDistance(std::string_view a, std::string_view b) {
            std::vector<std::size_t> row(b.size() + 1);
            for (std::size_t j = 0; j <= b.size(); ++j) row[j] = j;
            for (std::size_t i = 1; i <= a.size(); ++i) {
                std::size_t diagonal = row[0];
                row[0] = i;
                for (std::size_t j = 1; j <= b.size(); ++j) {
                    const std::size_t up = row[j];
                    const bool same = std::tolower(static_cast<unsigned char>(a[i - 1])) ==
                                      std::tolower(static_cast<unsigned char>(b[j - 1]));
                    row[j] = std::min({row[j] + 1, row[j - 1] + 1, diagonal + (same ? 0 : 1)});
                    diagonal = up;
                }
            }
            return row[b.size()];
        }

        void locate(std::vector<Diagnostic>& diagnostics, std::size_t from, const std::string& file,
                    const std::map<std::string, std::pair<int, int>>& locations) {
            for (std::size_t i = from; i < diagnostics.size(); ++i) {
                Diagnostic& d = diagnostics[i];
                d.file = file;
                // The closest located ancestor (a missing property points at its object)
                for (std::string pointer = d.path;; pointer = pointer.substr(0, pointer.rfind('/'))) {
                    const auto it = locations.find(pointer);
                    if (it != locations.end()) {
                        d.line = it->second.first;
                        d.column = it->second.second;
                        break;
                    }
                    if (pointer.empty()) break;
                }
            }
        }

        Diagnostic make(const std::string& file, std::string code, std::string message, int line = 0,
                        std::string severity = "error") {
            Diagnostic d;
            d.file = file;
            d.line = line;
            d.code = std::move(code);
            d.message = std::move(message);
            d.severity = std::move(severity);
            return d;
        }

        // --- CSV with line numbers ---
        struct CsvRow {
            int line = 0;
            std::vector<std::string> cells;
        };
        bool parseCsvRows(std::string_view text, std::vector<CsvRow>& rows, std::string& error,
                          int& errorLine) {
            int line = 1;
            CsvRow row{1, {}};
            std::string cell;
            bool quoted = false, cellStarted = false;
            for (std::size_t i = 0; i < text.size(); ++i) {
                const char c = text[i];
                if (quoted) {
                    if (c == '"' && i + 1 < text.size() && text[i + 1] == '"') {
                        cell.push_back('"');
                        ++i;
                    } else if (c == '"') {
                        quoted = false;
                    } else {
                        if (c == '\n') ++line;
                        cell.push_back(c);
                    }
                } else if (c == '"' && !cellStarted) {
                    quoted = cellStarted = true;
                } else if (c == ',') {
                    row.cells.push_back(std::move(cell));
                    cell.clear();
                    cellStarted = false;
                } else if (c == '\n' || c == '\r') {
                    if (c == '\r' && i + 1 < text.size() && text[i + 1] == '\n') ++i;
                    row.cells.push_back(std::move(cell));
                    cell.clear();
                    cellStarted = false;
                    if (!(row.cells.size() == 1 && row.cells[0].empty())) rows.push_back(std::move(row));
                    row = CsvRow{++line, {}};
                } else {
                    cell.push_back(c);
                    cellStarted = true;
                }
            }
            if (quoted) {
                error = "unterminated quoted cell";
                errorLine = row.line;
                return false;
            }
            row.cells.push_back(std::move(cell));
            if (!(row.cells.size() == 1 && row.cells[0].empty())) rows.push_back(std::move(row));
            return true;
        }

        // {name} placeholders of a localized string; false when braces don't pair up
        bool placeholders(const std::string& text, std::set<std::string>& names) {
            for (std::size_t i = 0; i < text.size(); ++i) {
                if (text[i] == '}') return false;
                if (text[i] != '{') continue;
                const std::size_t end = text.find_first_of("{}", i + 1);
                if (end == std::string::npos || text[end] == '{' || end == i + 1) return false;
                names.insert(text.substr(i + 1, end - i - 1));
                i = end;
            }
            return true;
        }

        std::string joined(const std::set<std::string>& names) {
            std::string out;
            for (const std::string& n : names) out += (out.empty() ? "{" : ", {") + n + "}";
            return out.empty() ? "none" : out;
        }

        bool readText(const std::filesystem::path& file, std::string& text) {
            std::ifstream in(file, std::ios::binary);
            if (!in) return false;
            std::stringstream buffer;
            buffer << in.rdbuf();
            text = buffer.str();
            return true;
        }

        bool endsWith(const std::string& text, std::string_view suffix) {
            return text.size() >= suffix.size() &&
                   text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
        }

        // The data files of mge_gameplay: `<file>.<name>.json`, "format": "mge-<name>"
        struct GameplayFormat {
            FileKind kind;
            const char* name;
            json::Value (*schema)();
            void (*check)(const json::Value&, std::vector<std::string>&); // Adds "path: message" lines
        };
        const GameplayFormat kGameplayFormats[] = {
            {FileKind::Abilities, "abilities", abilitySchema,
             [](const json::Value& value, std::vector<std::string>& errors) {
                 parseAbilities(value, &errors);
             }},
            {FileKind::Items, "items", itemSchema,
             [](const json::Value& value, std::vector<std::string>& errors) { parseItems(value, &errors); }},
            {FileKind::Quests, "quests", questSchema,
             [](const json::Value& value, std::vector<std::string>& errors) { parseQuests(value, &errors); }},
        };
    } // namespace

    std::string jsonPointerEscape(std::string_view key) {
        std::string out;
        for (const char c : key) {
            if (c == '~')
                out += "~0";
            else if (c == '/')
                out += "~1";
            else
                out.push_back(c);
        }
        return out;
    }

    std::map<std::string, std::pair<int, int>> locateJson(std::string_view text) {
        return JsonLocator(text).run();
    }

    void validateSchema(const json::Value& schema, const json::Value& value, std::vector<Diagnostic>& out,
                        const std::string& pointer) {
        validateNode(schema, schema, value, out, pointer);
    }

    std::string diagnosticJson(const Diagnostic& d) {
        json::Value::Object o;
        o["file"] = d.file;
        o["line"] = d.line;
        o["column"] = d.column;
        o["path"] = d.path;
        o["code"] = d.code;
        o["message"] = d.message;
        o["severity"] = d.severity;
        return json::write(o);
    }

    std::string diagnosticText(const Diagnostic& d) {
        std::string out = d.file;
        if (d.line > 0) out += ":" + std::to_string(d.line);
        if (d.column > 0) out += ":" + std::to_string(d.column);
        out += ": " + d.severity + ": " + d.message + " [" + d.code + "]";
        if (!d.path.empty()) out += " (at " + d.path + ")";
        return out;
    }

    const Reflection& validationReflection() {
        static const Reflection kReflection = [] {
            Reflection r;
            registerCoreComponents(r);
            registerPhysicsComponents(r);
            registerGameplayComponents(r);
            return r;
        }();
        return kReflection;
    }

    json::Value sceneSchema(const Reflection& reflection) {
        using Object = json::Value::Object;
        Registry registry;
        const Entity probe = registry.create();
        Object defs;
        Object componentRefs;
        std::vector<std::string> names;
        for (const auto& type : reflection.types()) names.push_back(type->name);
        std::sort(names.begin(), names.end());
        for (const std::string& name : names) {
            const ReflectedType* type = reflection.find(name);
            const void* component = type->getOrAdd(registry, probe);
            Object properties;
            for (const ReflectedField& field : type->fields)
                properties[field.name] =
                    component ? shapeOf(field.save(component, {})) : json::Value(Object{});
            Object def;
            def["type"] = "object";
            def["properties"] = std::move(properties);
            def["additionalProperties"] = false;
            defs["component." + name] = std::move(def);
            Object ref;
            ref["$ref"] = "#/$defs/component." + name;
            componentRefs[name] = std::move(ref);
        }
        Object components;
        components["type"] = "object";
        components["description"] =
            "Component name → fields. Names without a definition here are game components "
            "(checked by mge validate against the reflection, not by the schema).";
        components["properties"] = std::move(componentRefs);
        Object anyObject;
        anyObject["type"] = "object";
        components["additionalProperties"] = std::move(anyObject);

        Object entityProperties;
        Object idShape;
        idShape["type"] = "number";
        idShape["description"] = "File-local id; Entity fields refer to it (-1 = none)";
        entityProperties["id"] = std::move(idShape);
        entityProperties["components"] = std::move(components);
        Object entity;
        entity["type"] = "object";
        entity["properties"] = std::move(entityProperties);
        entity["additionalProperties"] = false;
        defs["entity"] = std::move(entity);

        Object properties;
        Object format;
        format["const"] = "mge-scene";
        properties["format"] = std::move(format);
        Object version;
        version["type"] = "integer";
        version["minimum"] = 1;
        properties["version"] = std::move(version);
        Object entityRef;
        entityRef["$ref"] = "#/$defs/entity";
        Object entities;
        entities["type"] = "array";
        entities["items"] = std::move(entityRef);
        properties["entities"] = std::move(entities);

        Object schema;
        schema["$schema"] = "https://json-schema.org/draft/2020-12/schema";
        schema["$id"] = "https://github.com/Mozcko/miniGameEngine/blob/main/docs/schemas/scene.schema.json";
        schema["title"] = "miniGameEngine scene or prefab (ADR 0007)";
        schema["description"] =
            "Generated from the engine's reflection by `mge validate --print-schema scene`.";
        schema["type"] = "object";
        json::Value::Array required;
        required.emplace_back("entities");
        schema["required"] = std::move(required);
        schema["properties"] = std::move(properties);
        schema["$defs"] = std::move(defs);
        return schema;
    }

    FileKind detectFileKind(const std::filesystem::path& file, std::string_view text) {
        std::string name = file.filename().string();
        std::transform(name.begin(), name.end(), name.begin(),
                       [](unsigned char c) { return char(std::tolower(c)); });
        if (endsWith(name, ".yarn")) return FileKind::Dialogue;
        if (endsWith(name, ".csv")) return FileKind::Localization;
        if (endsWith(name, ".pak")) return FileKind::Pack;
        if (endsWith(name, ".scene.json") || endsWith(name, ".prefab.json") || endsWith(name, ".scene") ||
            endsWith(name, ".prefab"))
            return FileKind::Scene;
        if (endsWith(name, ".visemes.json") ||
            (endsWith(name, ".json") && text.find("\"mge-visemes\"") != std::string_view::npos))
            return FileKind::Visemes;
        if (endsWith(name, ".face.json") ||
            (endsWith(name, ".json") && text.find("\"mge-face\"") != std::string_view::npos))
            return FileKind::Face;
        if (endsWith(name, ".gestures.json") ||
            (endsWith(name, ".json") && text.find("\"mge-gestures\"") != std::string_view::npos))
            return FileKind::Gestures;
        if (endsWith(name, ".cutscene.json") ||
            (endsWith(name, ".json") && text.find("\"mge-cutscene\"") != std::string_view::npos))
            return FileKind::Cutscene;
        if (endsWith(name, ".shots.json") ||
            (endsWith(name, ".json") && text.find("\"mge-shots\"") != std::string_view::npos))
            return FileKind::Shots;
        if (endsWith(name, ".chapter.json") ||
            (endsWith(name, ".json") && text.find("\"mge-chapter\"") != std::string_view::npos))
            return FileKind::Chapter;
        if (endsWith(name, ".json") && text.find("\"mge-choice-stats\"") != std::string_view::npos)
            return FileKind::ChoiceStats;
        if (endsWith(name, ".vo.json") ||
            (endsWith(name, ".json") && text.find("\"mge-vo\"") != std::string_view::npos))
            return FileKind::VoManifest;
        for (const GameplayFormat& format : kGameplayFormats) {
            const std::string id = format.name;
            if (endsWith(name, "." + id + ".json") ||
                (endsWith(name, ".json") && text.find("\"mge-" + id + "\"") != std::string_view::npos))
                return format.kind;
        }
        if (endsWith(name, ".json") && text.find("\"mge-scene\"") != std::string_view::npos)
            return FileKind::Scene;
        if (text.find("title:") != std::string_view::npos && text.find("\n---") != std::string_view::npos)
            return FileKind::Dialogue;
        return FileKind::Unknown;
    }

    std::vector<Diagnostic> validateSceneText(std::string_view text, const std::string& file,
                                              const ValidateOptions& options) {
        std::vector<Diagnostic> out;
        json::ParseResult parsed = json::parse(text);
        if (!parsed) {
            Diagnostic d = make(file, "json.syntax", parsed.error);
            int line = 0, column = 0;
            if (std::sscanf(parsed.error.c_str(), "line %d, column %d", &line, &column) == 2) {
                d.line = line;
                d.column = column;
                if (const std::size_t colon = parsed.error.find(": "); colon != std::string::npos)
                    d.message = parsed.error.substr(colon + 2);
            }
            out.push_back(std::move(d));
            return out;
        }
        const json::Value& scene = *parsed.value;
        const Reflection& reflection = validationReflection();
        static const json::Value kSchema = sceneSchema(validationReflection());
        validateSchema(kSchema, scene, out);

        // Engine checks: component names, field types, entity references
        const json::Value& list = scene["entities"];
        std::set<double> ids;
        for (std::size_t i = 0; i < list.size(); ++i) {
            const json::Value& id = list[i]["id"];
            const double fileId = id.isNumber() ? id.asNumber() : double(i);
            if (!ids.insert(fileId).second) {
                Diagnostic d = make(file, "scene.duplicate-id", "duplicate entity id " + describe(id));
                d.path = "/entities/" + std::to_string(i) + "/id";
                out.push_back(std::move(d));
            }
        }
        Registry registry;
        const Entity probe = registry.create();
        for (std::size_t i = 0; i < list.size(); ++i) {
            const json::Value& components = list[i]["components"];
            if (!components.isObject()) continue;
            const std::string entityPath = "/entities/" + std::to_string(i) + "/components/";
            for (const auto& [name, value] : components.asObject()) {
                const std::string componentPath = entityPath + jsonPointerEscape(name);
                const ReflectedType* type = reflection.find(name);
                if (!type) {
                    if (options.extraComponents.count(name)) continue;
                    std::string closest;
                    std::size_t best = 3;
                    for (const auto& known : reflection.types()) {
                        const std::size_t distance = editDistance(name, known->name);
                        if (distance < best) {
                            best = distance;
                            closest = known->name;
                        }
                    }
                    for (const std::string& known : options.extraComponents) {
                        const std::size_t distance = editDistance(name, known);
                        if (distance < best) {
                            best = distance;
                            closest = known;
                        }
                    }
                    Diagnostic d;
                    d.path = componentPath;
                    d.code = "scene.unknown-component";
                    if (!closest.empty()) {
                        d.message = "unknown component \"" + name + "\" (did you mean \"" + closest + "\"?)";
                    } else {
                        d.message = "unknown component \"" + name +
                                    "\" (a game component? declare it with --component " + name + ")";
                        if (!options.strict) d.severity = "warning";
                    }
                    out.push_back(std::move(d));
                    continue;
                }
                if (!value.isObject()) continue; // The schema already reported it
                void* component = type->getOrAdd(registry, probe);
                if (!component) continue;
                SerialContext ctx;
                const std::string& componentName = name; // Structured bindings can't be captured in C++17
                ctx.entityOf = [&](double id) {
                    if (!ids.count(id)) {
                        Diagnostic d;
                        d.path = componentPath;
                        d.code = "scene.dangling-reference";
                        d.message = componentName + " refers to entity id " + describe(json::Value(id)) +
                                    ", which is not in this file";
                        out.push_back(std::move(d));
                    }
                    return kNullEntity;
                };
                for (const ReflectedField& field : type->fields) {
                    if (!value.contains(field.name)) continue;
                    const std::size_t before = out.size();
                    if (!field.load(component, value[field.name], ctx)) {
                        Diagnostic d;
                        d.path = componentPath + "/" + jsonPointerEscape(field.name);
                        d.code = "scene.field-type";
                        d.message = name + "." + field.name + ": " + describe(value[field.name]) +
                                    " has the wrong shape (expected like " +
                                    describe(field.save(component, {})) + ")";
                        out.push_back(std::move(d));
                    }
                    for (std::size_t k = before; k < out.size(); ++k)
                        if (out[k].code == "scene.dangling-reference")
                            out[k].path = componentPath + "/" + field.name;
                }
            }
        }
        // A wrong-shaped field is reported by both the schema and the engine: keep the engine's message
        std::set<std::string> fieldPaths;
        for (const Diagnostic& d : out)
            if (d.code == "scene.field-type") fieldPaths.insert(d.path);
        out.erase(std::remove_if(out.begin(), out.end(),
                                 [&](const Diagnostic& d) {
                                     if (d.code.rfind("schema.", 0) != 0) return false;
                                     for (const std::string& p : fieldPaths)
                                         if (d.path == p || d.path.rfind(p + "/", 0) == 0) return true;
                                     return false;
                                 }),
                  out.end());
        locate(out, 0, file, locateJson(text));
        std::stable_sort(out.begin(), out.end(), [](const Diagnostic& a, const Diagnostic& b) {
            return a.line != b.line ? a.line < b.line : a.column < b.column;
        });
        return out;
    }

    namespace {
        std::optional<json::Value> parseJsonFile(std::string_view text, const std::string& file,
                                                 std::vector<Diagnostic>& out) {
            json::ParseResult parsed = json::parse(text);
            if (!parsed) {
                out.push_back(make(file, "json.syntax", parsed.error));
                return std::nullopt;
            }
            return std::move(parsed.value);
        }
        void addPathErrors(const std::vector<std::string>& errors, const std::string& file,
                           const std::string& code, std::vector<Diagnostic>& out) {
            for (const std::string& error : errors) {
                Diagnostic d = make(file, code, error);
                if (const std::size_t colon = error.find(": "); colon != std::string::npos) {
                    d.path = error.substr(0, colon);
                    d.message = error.substr(colon + 2);
                }
                out.push_back(std::move(d));
            }
        }
    } // namespace

    std::vector<Diagnostic> validateChapterText(std::string_view text, const std::string& file) {
        std::vector<Diagnostic> out;
        const std::optional<json::Value> value = parseJsonFile(text, file, out);
        if (!value) return out;
        std::vector<std::string> errors;
        narrative::parseChapterManifest(*value, &errors);
        addPathErrors(errors, file, "chapter.invalid", out);
        return out;
    }

    std::vector<Diagnostic> validateChoiceStatsText(std::string_view text, const std::string& file) {
        std::vector<Diagnostic> out;
        const std::optional<json::Value> value = parseJsonFile(text, file, out);
        if (!value) return out;
        std::vector<std::string> errors;
        narrative::ChoiceStats::parse(*value, &errors);
        addPathErrors(errors, file, "choices.invalid", out);
        return out;
    }

    std::vector<Diagnostic> validateVoManifestText(std::string_view text, const std::string& file) {
        std::vector<Diagnostic> out;
        const std::optional<json::Value> value = parseJsonFile(text, file, out);
        if (!value) return out;
        if (!(*value)["lines"].isObject()) {
            Diagnostic d = make(file, "vo.invalid", "expected \"lines\": {\"line:id\": \"path\", …}");
            d.path = "/lines";
            out.push_back(std::move(d));
            return out;
        }
        for (const auto& [id, path] : (*value)["lines"].asObject()) {
            if (path.isString() && !path.asString().empty()) continue;
            Diagnostic d = make(file, "vo.invalid", "expected a file path for \"" + id + "\"");
            d.path = "/lines/" + jsonPointerEscape(id);
            out.push_back(std::move(d));
        }
        return out;
    }

    namespace {
        // <<choice id option>> of a script (#549)
        struct ScriptChoice {
            std::string file, id, option;
            int line = 0;
        };
        void findChoices(const std::string& text, const std::string& file, std::vector<ScriptChoice>& out) {
            std::istringstream lines(text);
            std::string line;
            for (int number = 1; std::getline(lines, line); ++number) {
                const std::size_t at = line.find("<<choice ");
                if (at == std::string::npos || line.find("//") < at) continue;
                const std::size_t from = at + 9, end = line.find(">>", from);
                if (end == std::string::npos) continue;
                std::istringstream words(line.substr(from, end - from));
                ScriptChoice choice;
                choice.file = file;
                choice.line = number;
                words >> choice.id >> choice.option;
                // Those that the script works out as it runs can't be known
                if (line.substr(from, end - from).find_first_of("{\"") == std::string::npos)
                    out.push_back(std::move(choice));
            }
        }
        // Only when some chapter says which choices there are
        void checkChoices(const std::vector<narrative::ChapterManifest>& chapters,
                          const std::vector<ScriptChoice>& choices, std::vector<Diagnostic>& out) {
            std::map<std::string, std::set<std::string>> known;
            for (const narrative::ChapterManifest& chapter : chapters)
                for (const narrative::ChoiceDef& choice : chapter.choices)
                    for (const narrative::ChoiceDef::Option& option : choice.options)
                        known[choice.id].insert(option.id);
            if (known.empty()) return;
            for (const ScriptChoice& choice : choices) {
                const auto found = known.find(choice.id);
                if (found == known.end())
                    out.push_back(make(choice.file, "choices.unknown",
                                       "no chapter has the choice \"" + choice.id + "\"", choice.line));
                else if (!found->second.count(choice.option))
                    out.push_back(
                        make(choice.file, "choices.unknown",
                             "the choice \"" + choice.id + "\" has no option \"" + choice.option + "\"",
                             choice.line));
            }
        }
    } // namespace

    std::vector<Diagnostic> validateAcrossFiles(const std::vector<std::filesystem::path>& files) {
        std::vector<Diagnostic> out;
        std::vector<narrative::ChapterManifest> chapters;
        std::map<std::string, std::string> chapterFiles; // id → file
        std::vector<std::pair<std::string, std::vector<std::pair<std::string, int>>>>
            yarnLines;                                                      // file → (id, line)
        std::vector<std::pair<std::string, std::set<std::string>>> keySets; // CSV / VO keys
        std::vector<ScriptChoice> scriptChoices;
        for (const std::filesystem::path& file : files) {
            std::string text;
            if (!readText(file, text)) continue;
            const std::string name = file.string();
            switch (detectFileKind(file, text)) {
            case FileKind::Chapter: {
                const json::ParseResult parsed = json::parse(text);
                if (!parsed) break;
                if (std::optional<narrative::ChapterManifest> m =
                        narrative::parseChapterManifest(*parsed.value)) {
                    chapterFiles[m->chapterId] = name;
                    chapters.push_back(std::move(*m));
                }
                break;
            }
            case FileKind::Dialogue: {
                DialogueProgram program;
                if (!program.parse(text)) break;
                std::vector<std::pair<std::string, int>> ids;
                for (const auto& entry : program.stringTable()) {
                    // Line number of the "#line:<id>" tag in the script, for editors
                    const std::size_t at = text.find("#line:" + entry.first);
                    const int line =
                        at == std::string::npos
                            ? 0
                            : int(std::count(text.begin(), text.begin() + std::ptrdiff_t(at), '\n')) + 1;
                    ids.emplace_back(entry.first, line);
                }
                yarnLines.emplace_back(name, std::move(ids));
                findChoices(text, name, scriptChoices);
                break;
            }
            case FileKind::Localization: {
                std::vector<CsvRow> rows;
                std::string error;
                int errorLine = 0;
                if (!parseCsvRows(text, rows, error, errorLine) || rows.empty()) break;
                std::set<std::string> keys;
                for (std::size_t r = 1; r < rows.size(); ++r)
                    if (!rows[r].cells.empty()) keys.insert(rows[r].cells[0]);
                keySets.emplace_back(name, std::move(keys));
                break;
            }
            case FileKind::VoManifest: {
                const json::ParseResult parsed = json::parse(text);
                if (!parsed || !(*parsed.value)["lines"].isObject()) break;
                std::set<std::string> keys;
                for (const auto& entry : (*parsed.value)["lines"].asObject()) keys.insert(entry.first);
                keySets.emplace_back(name, std::move(keys));
                break;
            }
            default: break;
            }
        }
        for (const narrative::ContinuityError& error : narrative::checkContinuity(chapters)) {
            Diagnostic d = make(chapterFiles[error.chapterId], "chapter.continuity", error.message);
            d.path = error.flag.empty() ? "/order" : "/entryRequires";
            out.push_back(std::move(d));
        }
        checkChoices(chapters, scriptChoices, out);
        for (const auto& [yarnFile, ids] : yarnLines)
            for (const auto& [keysFile, keys] : keySets)
                for (const auto& [id, line] : ids)
                    if (!keys.count(id))
                        out.push_back(make(yarnFile, "lines.missing-key",
                                           "#line:" + id + " has no entry in " + keysFile, line));
        return out;
    }

    std::vector<Diagnostic> validateShotsText(std::string_view text, const std::string& file) {
        std::vector<Diagnostic> out;
        json::ParseResult parsed = json::parse(text);
        if (!parsed) {
            out.push_back(make(file, "json.syntax", parsed.error));
            return out;
        }
        static const json::Value kSchema = narrative::shotManifestSchema();
        validateSchema(kSchema, *parsed.value, out);
        for (Diagnostic& d : out) d.file = file;
        if (!out.empty()) return out;
        // References between sections (grades of shots, shots of timelines)
        std::vector<std::string> errors;
        narrative::parseShotManifest(*parsed.value, &errors);
        addPathErrors(errors, file, "shots.reference", out);
        return out;
    }

    std::vector<Diagnostic> validateVisemesText(std::string_view text, const std::string& file) {
        std::string error;
        if (VisemeTrack::parse(text, &error)) return {};
        return {make(file, "visemes.invalid", error)};
    }

    std::vector<Diagnostic> validateFaceText(std::string_view text, const std::string& file) {
        std::string error;
        if (FaceRig::parse(text, &error)) return {};
        return {make(file, "face.invalid", error)};
    }

    std::vector<Diagnostic> validateGesturesText(std::string_view text, const std::string& file) {
        std::string error;
        if (GestureLibrary::parse(text, &error)) return {};
        return {make(file, "gestures.invalid", error)};
    }

    std::vector<Diagnostic> validateCutsceneText(std::string_view text, const std::string& file) {
        std::vector<Diagnostic> out;
        const std::optional<json::Value> value = parseJsonFile(text, file, out);
        if (!value) return out;
        static const json::Value kSchema = narrative::cutsceneSchema();
        validateSchema(kSchema, *value, out);
        for (Diagnostic& d : out) d.file = file;
        if (!out.empty()) return out;
        // What goes in each track, and the names of shots, grades and sections
        std::vector<std::string> errors;
        narrative::parseCutscene(*value, &errors, [&](const std::string& path) -> std::optional<json::Value> {
            std::string shots;
            if (!readText(std::filesystem::path(file).parent_path() / path, shots)) return std::nullopt;
            return json::parse(shots).value;
        });
        addPathErrors(errors, file, "cutscene.invalid", out);
        return out;
    }

    std::vector<Diagnostic> validateGameplayText(std::string_view text, const std::string& file,
                                                 FileKind kind) {
        std::vector<Diagnostic> out;
        json::ParseResult parsed = json::parse(text);
        if (!parsed) {
            out.push_back(make(file, "json.syntax", parsed.error));
            return out;
        }
        for (const GameplayFormat& format : kGameplayFormats) {
            if (format.kind != kind) continue;
            validateSchema(format.schema(), *parsed.value, out);
            if (out.empty()) { // What a schema can't say
                std::vector<std::string> errors;
                format.check(*parsed.value, errors);
                addPathErrors(errors, file, std::string(format.name) + ".invalid", out);
            }
        }
        locate(out, 0, file, locateJson(text));
        return out;
    }

    std::vector<Diagnostic> validateDialogueText(std::string_view text, const std::string& file) {
        std::vector<Diagnostic> out;
        DialogueProgram program;
        std::string error;
        if (program.parse(text, &error)) {
            if (program.nodeNames().empty())
                out.push_back(make(file, "dialogue.empty", "no nodes (title: … --- … ===)"));
            return out;
        }
        int line = 0;
        std::string message = error;
        if (std::sscanf(error.c_str(), "line %d", &line) == 1) {
            const std::size_t colon = error.find(": ");
            if (colon != std::string::npos) message = error.substr(colon + 2);
        }
        out.push_back(make(file, "dialogue.syntax", message, line));
        return out;
    }

    std::vector<Diagnostic> validateLocalizationText(std::string_view text, const std::string& file) {
        std::vector<Diagnostic> out;
        std::vector<CsvRow> rows;
        std::string error;
        int errorLine = 0;
        if (!parseCsvRows(text, rows, error, errorLine)) {
            out.push_back(make(file, "csv.syntax", error, errorLine));
            return out;
        }
        if (rows.empty() || rows[0].cells.size() < 2 || rows[0].cells[0] != "key") {
            out.push_back(make(file, "localization.header", "the first row must be `key,<language>,…`", 1));
            return out;
        }
        const std::vector<std::string>& languages = rows[0].cells;
        std::map<std::string, int> seen;
        for (std::size_t r = 1; r < rows.size(); ++r) {
            const CsvRow& row = rows[r];
            const std::string& key = row.cells[0];
            if (key.empty()) {
                out.push_back(make(file, "localization.empty-key", "row without a key", row.line));
                continue;
            }
            if (const auto [it, inserted] = seen.emplace(key, row.line); !inserted)
                out.push_back(
                    make(file, "localization.duplicate-key",
                         "duplicate key \"" + key + "\" (first on line " + std::to_string(it->second) + ")",
                         row.line));
            if (row.cells.size() > languages.size())
                out.push_back(make(file, "localization.extra-cells",
                                   "\"" + key + "\" has " + std::to_string(row.cells.size() - 1) +
                                       " translations for " + std::to_string(languages.size() - 1) +
                                       " languages (unquoted comma?)",
                                   row.line));
            std::set<std::string> reference;
            bool haveReference = false;
            for (std::size_t c = 1; c < languages.size(); ++c) {
                const std::string text2 = c < row.cells.size() ? row.cells[c] : std::string();
                if (text2.empty()) {
                    out.push_back(make(file, "localization.missing-translation",
                                       "\"" + key + "\" has no " + languages[c] + " text", row.line,
                                       "warning"));
                    continue;
                }
                std::set<std::string> names;
                if (!placeholders(text2, names)) {
                    out.push_back(
                        make(file, "localization.placeholder",
                             "\"" + key + "\" (" + languages[c] + "): unbalanced { } in \"" + text2 + "\"",
                             row.line));
                    continue;
                }
                if (!haveReference) {
                    reference = names;
                    haveReference = true;
                } else if (names != reference) {
                    out.push_back(make(file, "localization.placeholder-mismatch",
                                       "\"" + key + "\" (" + languages[c] + ") uses " + joined(names) +
                                           " but " + languages[1] + " uses " + joined(reference),
                                       row.line));
                }
            }
        }
        return out;
    }

    std::vector<Diagnostic> validatePackFile(const std::filesystem::path& file) {
        std::vector<Diagnostic> out;
        const std::unique_ptr<AssetPack> pack = AssetPack::open(file);
        if (!pack) {
            out.push_back(
                make(file.string(), "pack.invalid", "not a valid asset pack (see the log line above)"));
            return out;
        }
        for (const std::string& path : pack->paths()) {
            if (!pack->read(path)) {
                Diagnostic d =
                    make(file.string(), "pack.entry", "entry \"" + path + "\" can't be read (corrupt?)");
                d.path = path;
                out.push_back(std::move(d));
            }
        }
        return out;
    }

    std::vector<Diagnostic> validateFile(const std::filesystem::path& file, const ValidateOptions& options) {
        const std::string name = file.string();
        std::string text;
        if (!readText(file, text)) return {make(name, "file.unreadable", "can't read the file")};
        switch (detectFileKind(file, text)) {
        case FileKind::Scene: return validateSceneText(text, name, options);
        case FileKind::Dialogue: return validateDialogueText(text, name);
        case FileKind::Localization: return validateLocalizationText(text, name);
        case FileKind::Pack: return validatePackFile(file);
        case FileKind::Shots: return validateShotsText(text, name);
        case FileKind::Visemes: return validateVisemesText(text, name);
        case FileKind::Face: return validateFaceText(text, name);
        case FileKind::Gestures: return validateGesturesText(text, name);
        case FileKind::Cutscene: return validateCutsceneText(text, name);
        case FileKind::Chapter: return validateChapterText(text, name);
        case FileKind::ChoiceStats: return validateChoiceStatsText(text, name);
        case FileKind::VoManifest: return validateVoManifestText(text, name);
        case FileKind::Abilities: return validateGameplayText(text, name, FileKind::Abilities);
        case FileKind::Items: return validateGameplayText(text, name, FileKind::Items);
        case FileKind::Quests: return validateGameplayText(text, name, FileKind::Quests);
        case FileKind::Unknown: break;
        }
        return {make(
            name, "file.unknown-type",
            "unknown file type (expected .scene.json/.prefab.json, .shots.json, .chapter.json, .vo.json, "
            ".yarn, "
            ".csv or .pak)",
            0, "warning")};
    }

    int cmdValidate(int argc, char* argv[]) {
        ValidateOptions options;
        bool human = false;
        std::vector<std::filesystem::path> files;
        for (int i = 0; i < argc; ++i) {
            const std::string_view arg = argv[i];
            if (arg == "--help" || arg == "-h") {
                std::cout
                    << "Usage: mge validate [options] <files...>\n\n"
                    << "Checks scenes and prefabs (.scene.json, .prefab.json or JSON with \"format\": "
                       "\"mge-scene\"),\n"
                    << "Yarn dialogue (.yarn), localization tables (.csv), abilities (.abilities.json), "
                       "items\n"
                    << "(.items.json), quests (.quests.json), shots (.shots.json), cutscenes "
                       "(.cutscene.json),\n"
                    << "visemes (.visemes.json), faces (.face.json), gestures (.gestures.json) and asset "
                       "packs (.pak).\n"
                    << "Prints one JSON object per problem: {file, line, column, path, code, message, "
                       "severity}.\n"
                    << "Exit code 1 when there is any error (warnings alone exit 0).\n\n"
                    << "Options:\n"
                    << "  --human              Text output instead of JSON lines\n"
                    << "  --strict             Unknown components are errors (default: a warning unless\n"
                    << "                       they look like a typo of a known component)\n"
                    << "  --component <name>   Accept a game component (repeatable)\n"
                    << "  --print-schema scene Print the scene JSON Schema (docs/schemas/scene.schema.json)\n"
                    << "  --print-schema shots Print the shot manifest JSON Schema "
                       "(docs/schemas/shots.schema.json)\n"
                    << "  --print-schema cutscene   The same for cutscenes\n"
                    << "  --print-schema abilities  The same for abilities and effects\n"
                    << "  --print-schema items      The same for items\n"
                    << "  --print-schema quests     The same for quests\n"
                    << "  -h, --help           Show this help message\n";
                return 0;
            } else if (arg == "--human") {
                human = true;
            } else if (arg == "--strict") {
                options.strict = true;
            } else if (arg == "--component") {
                if (i + 1 >= argc) {
                    std::cerr << "Error: --component requires a name.\n";
                    return 2;
                }
                options.extraComponents.insert(argv[++i]);
            } else if (arg == "--print-schema") {
                const std::string_view kind =
                    i + 1 < argc ? std::string_view(argv[i + 1]) : std::string_view();
                json::Value schema;
                if (kind == "scene") schema = sceneSchema(validationReflection());
                if (kind == "shots") schema = narrative::shotManifestSchema();
                if (kind == "cutscene") schema = narrative::cutsceneSchema();
                std::string kinds = "scene, shots, cutscene";
                for (const GameplayFormat& format : kGameplayFormats) {
                    if (kind == format.name) schema = format.schema();
                    kinds += std::string(", ") + format.name;
                }
                if (schema.isNull()) {
                    std::cerr << "Error: --print-schema supports: " << kinds << "\n";
                    return 2;
                }
                std::cout << json::write(schema, 2) << '\n';
                return 0;
            } else if (!arg.empty() && arg[0] == '-') {
                std::cerr << "Error: unknown option '" << arg << "'.\n";
                return 2;
            } else {
                files.emplace_back(std::string(arg));
            }
        }
        if (files.empty()) {
            std::cerr << "Error: no files given. Usage: mge validate [options] <files...>\n";
            return 2;
        }
        std::size_t errors = 0, warnings = 0;
        std::vector<Diagnostic> all;
        for (const std::filesystem::path& file : files)
            for (Diagnostic& d : validateFile(file, options)) all.push_back(std::move(d));
        for (Diagnostic& d : validateAcrossFiles(files)) all.push_back(std::move(d));
        for (const Diagnostic& d : all) {
            (d.severity == "error" ? errors : warnings)++;
            std::cout << (human ? diagnosticText(d) : diagnosticJson(d)) << '\n';
        }
        if (human)
            std::cout << files.size() << " file(s): " << errors << " error(s), " << warnings
                      << " warning(s)\n";
        return errors > 0 ? 1 : 0;
    }

} // namespace mge::cli

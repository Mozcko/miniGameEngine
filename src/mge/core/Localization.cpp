#include <mge/core/Localization.h>

#include <mge/core/Assets.h>
#include <mge/core/Log.h>

#include <algorithm>
#include <fstream>
#include <sstream>

namespace mge {

    namespace {
        // "es-MX" / "pt_BR" → "es" / "pt"; lower case
        std::string baseLanguage(std::string_view language) {
            std::string base;
            for (char c : language) {
                if (c == '-' || c == '_') break;
                base += char(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
            }
            return base;
        }

        bool oneOf(const std::string& lang, std::initializer_list<const char*> list) {
            for (const char* l : list)
                if (lang == l) return true;
            return false;
        }
    } // namespace

    PluralCategory pluralCategory(std::string_view language, long long count) {
        const std::string lang = baseLanguage(language);
        const long long n = count < 0 ? -count : count;
        const long long mod10 = n % 10, mod100 = n % 100;
        if (oneOf(lang, {"ja", "zh", "ko", "th", "vi", "id", "ms", "tr", "fa", "lo", "my"}))
            return PluralCategory::Other;
        if (oneOf(lang, {"fr", "pt", "hy", "kab"}))
            return n <= 1 ? PluralCategory::One : PluralCategory::Other;
        if (oneOf(lang, {"ru", "uk", "be", "sr", "hr", "bs"})) {
            if (mod10 == 1 && mod100 != 11) return PluralCategory::One;
            if (mod10 >= 2 && mod10 <= 4 && (mod100 < 12 || mod100 > 14)) return PluralCategory::Few;
            return PluralCategory::Many;
        }
        if (lang == "pl") {
            if (n == 1) return PluralCategory::One;
            if (mod10 >= 2 && mod10 <= 4 && (mod100 < 12 || mod100 > 14)) return PluralCategory::Few;
            return PluralCategory::Many;
        }
        if (oneOf(lang, {"cs", "sk"})) {
            if (n == 1) return PluralCategory::One;
            if (n >= 2 && n <= 4) return PluralCategory::Few;
            return PluralCategory::Other;
        }
        if (lang == "ar") {
            if (n == 0) return PluralCategory::Zero;
            if (n == 1) return PluralCategory::One;
            if (n == 2) return PluralCategory::Two;
            if (mod100 >= 3 && mod100 <= 10) return PluralCategory::Few;
            if (mod100 >= 11) return PluralCategory::Many;
            return PluralCategory::Other;
        }
        return n == 1 ? PluralCategory::One : PluralCategory::Other; // en, de, es, it, nl, sv…
    }

    const char* pluralSuffix(PluralCategory category) {
        switch (category) {
        case PluralCategory::Zero: return "zero";
        case PluralCategory::One: return "one";
        case PluralCategory::Two: return "two";
        case PluralCategory::Few: return "few";
        case PluralCategory::Many: return "many";
        case PluralCategory::Other: return "other";
        }
        return "other";
    }

    bool parseCsv(std::string_view text, std::vector<std::vector<std::string>>& rows, std::string* error) {
        rows.clear();
        std::vector<std::string> row;
        std::string field;
        bool quoted = false, fieldStarted = false;
        int line = 1;
        auto endField = [&] {
            row.push_back(std::move(field));
            field.clear();
            fieldStarted = false;
        };
        auto endRow = [&] {
            endField();
            const bool blank = row.size() == 1 && row[0].empty();
            if (!blank) rows.push_back(std::move(row));
            row.clear();
        };
        if (text.size() >= 3 && text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3); // UTF-8 BOM
        for (std::size_t i = 0; i < text.size(); ++i) {
            const char c = text[i];
            if (quoted) {
                if (c == '"') {
                    if (i + 1 < text.size() && text[i + 1] == '"') {
                        field += '"';
                        ++i;
                    } else {
                        quoted = false;
                    }
                } else {
                    if (c == '\n') ++line;
                    field += c;
                }
                continue;
            }
            if (c == '"' && !fieldStarted && field.empty()) {
                quoted = fieldStarted = true;
            } else if (c == ',') {
                endField();
            } else if (c == '\n' || c == '\r') {
                if (c == '\r' && i + 1 < text.size() && text[i + 1] == '\n') ++i;
                endRow();
                ++line;
            } else {
                field += c;
                fieldStarted = true;
            }
        }
        if (quoted) {
            if (error) *error = "CSV: unterminated quoted field (line " + std::to_string(line) + ")";
            return false;
        }
        if (fieldStarted || !field.empty() || !row.empty()) endRow();
        return true;
    }

    bool Localization::loadCsv(std::string_view csv, std::string* error) {
        std::vector<std::vector<std::string>> rows;
        if (!parseCsv(csv, rows, error)) return false;
        if (rows.empty() || rows[0].size() < 2 || rows[0][0] != "key") {
            if (error) *error = "CSV: the first row must be `key,<language>,…`";
            return false;
        }
        const std::vector<std::string>& header = rows[0];
        for (std::size_t r = 1; r < rows.size(); ++r) {
            const std::vector<std::string>& row = rows[r];
            if (row.empty() || row[0].empty()) continue;
            for (std::size_t c = 1; c < header.size() && c < row.size(); ++c)
                if (!row[c].empty()) m_tables[header[c]][row[0]] = row[c];
        }
        for (std::size_t c = 1; c < header.size(); ++c) m_tables[header[c]]; // Languages exist even if empty
        m_missing.clear();
        ++m_revision;
        return true;
    }

    bool Localization::loadCsvFile(const std::filesystem::path& path, std::string* error) {
        const std::filesystem::path full = path.is_absolute() ? path : assetPath(path.generic_string());
        std::ifstream file(full, std::ios::binary);
        if (!file) {
            if (error) *error = "Could not open " + full.string();
            MGE_LOG_ERROR("Localization", "Could not open ", full.string());
            return false;
        }
        std::ostringstream content;
        content << file.rdbuf();
        std::string localError;
        if (!loadCsv(content.str(), &localError)) {
            MGE_LOG_ERROR("Localization", full.string(), ": ", localError);
            if (error) *error = localError;
            return false;
        }
        return true;
    }

    void Localization::set(const std::string& language, const std::string& key, std::string value) {
        m_tables[language][key] = std::move(value);
        m_missing.erase(key);
        ++m_revision;
    }

    void Localization::setLanguage(std::string language) {
        if (language == m_language) return;
        m_language = std::move(language);
        m_missing.clear();
        ++m_revision;
    }

    std::vector<std::string> Localization::languages() const {
        std::vector<std::string> out;
        for (const auto& [lang, table] : m_tables) {
            (void)table;
            out.push_back(lang);
        }
        return out;
    }

    const std::string* Localization::find(const std::string& language, std::string_view key) const {
        auto t = m_tables.find(language);
        if (t == m_tables.end()) {
            // "es-MX" falls back to "es"
            const std::string base = baseLanguage(language);
            if (base == language) return nullptr;
            t = m_tables.find(base);
            if (t == m_tables.end()) return nullptr;
        }
        const auto it = t->second.find(key);
        return it == t->second.end() ? nullptr : &it->second;
    }

    bool Localization::has(std::string_view key) const {
        return find(m_language, key) || find(m_fallback, key);
    }

    const std::string& Localization::tr(std::string_view key) const {
        if (const std::string* s = find(m_language, key)) return *s;
        if (const std::string* s = find(m_fallback, key)) return *s;
        auto [it, inserted] = m_missing.emplace(key);
        if (inserted) MGE_LOG_WARN("Localization", "Missing text for '", key, "' (", m_language, ")");
        return *it;
    }

    std::string Localization::tr(std::string_view key, LocArgs args) const {
        return formatPlaceholders(tr(key), args);
    }

    std::string Localization::trPlural(std::string_view key, long long count, LocArgs args) const {
        const std::string countText = std::to_string(count);
        auto format = [&](const std::string& text) {
            std::string out = formatPlaceholders(text, args);
            return formatPlaceholders(out, {{"n", countText}});
        };
        const std::string categoryKey =
            std::string(key) + "." + pluralSuffix(pluralCategory(m_language, count));
        if (const std::string* s = find(m_language, categoryKey)) return format(*s);
        const std::string otherKey = std::string(key) + ".other";
        if (const std::string* s = find(m_language, otherKey)) return format(*s);
        // Fallback language with its own plural rules
        const std::string fallbackKey =
            std::string(key) + "." + pluralSuffix(pluralCategory(m_fallback, count));
        if (const std::string* s = find(m_fallback, fallbackKey)) return format(*s);
        if (const std::string* s = find(m_fallback, otherKey)) return format(*s);
        return format(tr(key));
    }

    std::string formatPlaceholders(std::string_view text, LocArgs args) {
        std::string out;
        out.reserve(text.size());
        for (std::size_t i = 0; i < text.size(); ++i) {
            const char c = text[i];
            if (c == '{' && i + 1 < text.size() && text[i + 1] == '{') {
                out += '{';
                ++i;
                continue;
            }
            if (c == '{') {
                const std::size_t close = text.find('}', i + 1);
                if (close != std::string_view::npos) {
                    const std::string_view name = text.substr(i + 1, close - i - 1);
                    bool replaced = false;
                    for (const auto& [argName, value] : args) {
                        if (argName == name) {
                            out += value;
                            replaced = true;
                            break;
                        }
                    }
                    if (replaced) {
                        i = close;
                        continue;
                    }
                }
            }
            out += c;
        }
        return out;
    }

} // namespace mge

#pragma once

#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Localization (#221), headless: string tables per language loaded from CSV, `tr(key)` with {placeholder}
// arguments, plural forms by CLDR rules, a fallback language, and switching language at runtime. No global
// state: the game owns a Localization (e.g. as an Application member) and passes it where text is built.
//
// CSV: first row `key,<lang>,<lang>…` (e.g. `key,en,es`), then one row per key. RFC 4180 quoting: fields with
// commas, quotes or newlines go in double quotes, "" is a quote. UTF-8. Plural forms are separate keys with a
// CLDR suffix: `coins.one`, `coins.few`, `coins.other`…
namespace mge {

    enum class PluralCategory : std::uint8_t {
        Zero,
        One,
        Two,
        Few,
        Many,
        Other
    };

    // CLDR cardinal plural category of an integer count for a language ("en", "es-MX", "ru"…). Covers the
    // common game languages: Germanic and Romance (one/other, French and Portuguese 0–1 = one), Slavic
    // (ru/uk/be, pl, cs/sk), Arabic (zero/one/two/few/many), and the "other only" languages (ja, zh, ko, th,
    // vi, id, tr). Unknown languages use one/other like English.
    PluralCategory pluralCategory(std::string_view language, long long count);
    const char* pluralSuffix(PluralCategory category); // "zero", "one", …

    using LocArgs = std::initializer_list<std::pair<std::string_view, std::string>>;

    class Localization {
    public:
        // Adds the CSV's languages and keys (later loads override existing keys). false + error on malformed
        // CSV
        bool loadCsv(std::string_view csv, std::string* error = nullptr);
        // Relative paths go through mge::assetPath
        bool loadCsvFile(const std::filesystem::path& path, std::string* error = nullptr);
        void set(const std::string& language, const std::string& key, std::string value);

        // Current language: unknown languages are allowed (every lookup falls back)
        void setLanguage(std::string language);
        const std::string& language() const { return m_language; }
        void setFallbackLanguage(std::string language) { m_fallback = std::move(language); }
        const std::string& fallbackLanguage() const { return m_fallback; }
        std::vector<std::string> languages() const;
        // Bumps on every change (language or strings): UIs can cache built text against it
        std::uint64_t revision() const { return m_revision; }

        // Text for key in the current language, else the fallback language, else the key itself (and the key
        // is remembered in missingKeys())
        const std::string& tr(std::string_view key) const;
        // With {name} placeholders replaced ("{{" is a literal brace)
        std::string tr(std::string_view key, LocArgs args) const;
        // Plural: key.<category> for count in the current language (else key.other, else key); {n} = count
        std::string trPlural(std::string_view key, long long count, LocArgs args = {}) const;
        bool has(std::string_view key) const; // In the current or fallback language
        const std::set<std::string, std::less<>>& missingKeys() const { return m_missing; }

    private:
        const std::string* find(const std::string& language, std::string_view key) const;

        std::map<std::string, std::map<std::string, std::string, std::less<>>, std::less<>> m_tables;
        std::string m_language = "en";
        std::string m_fallback = "en";
        std::uint64_t m_revision = 0;
        mutable std::set<std::string, std::less<>> m_missing;
    };

    // Replaces {name} placeholders in text ("{{" → "{"); unknown names stay as they are
    std::string formatPlaceholders(std::string_view text, LocArgs args);

    // RFC 4180 CSV parser (UTF-8, quoted fields with commas/quotes/newlines). Rows of fields; empty lines
    // skipped
    bool parseCsv(std::string_view text, std::vector<std::vector<std::string>>& rows,
                  std::string* error = nullptr);

} // namespace mge

#include <doctest/doctest.h>

#include <mge/core/Localization.h>
#include <mge/core/Log.h>

#include <filesystem>
#include <fstream>

using namespace mge;

namespace {
    const char* kStrings = "key,en,es\n"
                           "greeting,\"Hello, {name}!\",\"¡Hola, {name}!\"\n"
                           "farewell,Goodbye,\n" // No Spanish: falls back to English
                           "multiline,\"Line one\nLine \"\"two\"\"\",\"Línea uno\nLínea \"\"dos\"\"\"\n"
                           "coins.one,{n} coin,{n} moneda\n"
                           "coins.other,{n} coins,{n} monedas\n";
} // namespace

TEST_CASE("CSV parsing: quotes, commas, newlines, BOM and CRLF (#221)") {
    std::vector<std::vector<std::string>> rows;
    REQUIRE(parseCsv("\xEF\xBB\xBFkey,en\r\na,\"x, y\"\r\n\r\nb,\"say \"\"hi\"\"\"\nc,\"two\nlines\"", rows));
    REQUIRE(rows.size() == 4);
    CHECK(rows[0] == std::vector<std::string>{"key", "en"});
    CHECK(rows[1][1] == "x, y");
    CHECK(rows[2][1] == "say \"hi\"");
    CHECK(rows[3][1] == "two\nlines");
    std::string error;
    CHECK_FALSE(parseCsv("key,en\na,\"open", rows, &error));
    CHECK(error.find("unterminated") != std::string::npos);
    REQUIRE(parseCsv("a,,c\n", rows));
    CHECK(rows[0] == std::vector<std::string>{"a", "", "c"});
}

TEST_CASE("Localization: tr, placeholders, fallbacks and runtime language switch (#221)") {
    Log::setSink([](const LogRecord&) {});
    Localization loc;
    std::string error;
    REQUIRE_MESSAGE(loc.loadCsv(kStrings, &error), error);
    CHECK(loc.languages() == std::vector<std::string>{"en", "es"});
    CHECK(loc.tr("greeting", {{"name", "Ada"}}) == "Hello, Ada!");
    CHECK(loc.tr("multiline") == "Line one\nLine \"two\"");
    const std::uint64_t revision = loc.revision();
    loc.setLanguage("es");
    CHECK(loc.revision() > revision);
    CHECK(loc.tr("greeting", {{"name", "Ada"}}) == "¡Hola, Ada!");
    CHECK(loc.tr("farewell") == "Goodbye"); // Fallback language
    CHECK(loc.has("farewell"));
    // Regional variant → base language
    loc.setLanguage("es-MX");
    CHECK(loc.tr("multiline") == "Línea uno\nLínea \"dos\"");
    // Missing key: the key itself, remembered
    CHECK(loc.tr("menu.quit") == "menu.quit");
    CHECK(loc.missingKeys().count("menu.quit") == 1);
    CHECK_FALSE(loc.has("menu.quit"));
    // Adding it later
    loc.set("es", "menu.quit", "Salir");
    CHECK(loc.tr("menu.quit") == "Salir");
    // Unknown placeholder stays; {{ is a literal brace
    CHECK(formatPlaceholders("{a} {b} {{c}", {{"a", "1"}}) == "1 {b} {c}");
    // Bad CSV header
    CHECK_FALSE(loc.loadCsv("id,en\nx,y\n", &error));
    Log::setSink(nullptr);
}

TEST_CASE("Localization: plural rules by language (#221)") {
    CHECK(pluralCategory("en", 1) == PluralCategory::One);
    CHECK(pluralCategory("en", 0) == PluralCategory::Other);
    CHECK(pluralCategory("fr", 0) == PluralCategory::One);
    CHECK(pluralCategory("fr", 2) == PluralCategory::Other);
    CHECK(pluralCategory("ru", 1) == PluralCategory::One);
    CHECK(pluralCategory("ru", 21) == PluralCategory::One);
    CHECK(pluralCategory("ru", 11) == PluralCategory::Many);
    CHECK(pluralCategory("ru", 3) == PluralCategory::Few);
    CHECK(pluralCategory("ru", 14) == PluralCategory::Many);
    CHECK(pluralCategory("ru", 22) == PluralCategory::Few);
    CHECK(pluralCategory("pl", 22) == PluralCategory::Few);
    CHECK(pluralCategory("pl", 21) == PluralCategory::Many);
    CHECK(pluralCategory("cs", 3) == PluralCategory::Few);
    CHECK(pluralCategory("ar", 0) == PluralCategory::Zero);
    CHECK(pluralCategory("ar", 2) == PluralCategory::Two);
    CHECK(pluralCategory("ar", 105) == PluralCategory::Few);
    CHECK(pluralCategory("ar", 111) == PluralCategory::Many);
    CHECK(pluralCategory("ja", 1) == PluralCategory::Other);
    CHECK(pluralCategory("pt-BR", 1) == PluralCategory::One);

    Localization loc;
    REQUIRE(loc.loadCsv(kStrings));
    loc.set("ru", "coins.one", "{n} монета");
    loc.set("ru", "coins.few", "{n} монеты");
    loc.set("ru", "coins.many", "{n} монет");
    CHECK(loc.trPlural("coins", 1) == "1 coin");
    CHECK(loc.trPlural("coins", 5) == "5 coins");
    loc.setLanguage("es");
    CHECK(loc.trPlural("coins", 1) == "1 moneda");
    CHECK(loc.trPlural("coins", 0) == "0 monedas");
    loc.setLanguage("ru");
    CHECK(loc.trPlural("coins", 21) == "21 монета");
    CHECK(loc.trPlural("coins", 3) == "3 монеты");
    CHECK(loc.trPlural("coins", 12) == "12 монет");
    loc.setLanguage("ja"); // No Japanese table: English rules and text
    CHECK(loc.trPlural("coins", 1) == "1 coin");
}

TEST_CASE("Localization: CSV files and merging (#221)") {
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "mge_test_strings.csv";
    {
        std::ofstream out(path, std::ios::binary);
        out << "key,en,de\nyes,Yes,Ja\nno,No,Nein\n";
    }
    Localization loc;
    REQUIRE(loc.loadCsv(kStrings));
    REQUIRE(loc.loadCsvFile(path));
    loc.setLanguage("de");
    CHECK(loc.tr("yes") == "Ja");
    CHECK(loc.tr("greeting", {{"name", "Max"}}) == "Hello, Max!"); // English fallback for missing German
    CHECK(loc.languages().size() == 3);
    std::filesystem::remove(path);
    Log::setSink([](const LogRecord&) {});
    std::string error;
    CHECK_FALSE(loc.loadCsvFile("does/not/exist.csv", &error));
    CHECK_FALSE(error.empty());
    Log::setSink(nullptr);
}

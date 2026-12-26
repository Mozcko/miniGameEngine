#include <doctest/doctest.h>
#include <mge/core/Json.h>

using namespace mge;

TEST_CASE("Json: parses every value type") {
    const json::ParseResult r = json::parse(
        R"( {"n": null, "t": true, "f": false, "i": -12, "x": 1.5e2, "s": "a\"b\\c\n\u00e9\ud83d\ude00",
             "a": [1, [2, {}], []], "o": {"k": "v"}} )");
    REQUIRE(r);
    const json::Value& v = *r.value;
    CHECK(v.isObject());
    CHECK(v.size() == 8);
    CHECK(v["n"].isNull());
    CHECK(v.boolean("t"));
    CHECK_FALSE(v.boolean("f", true));
    CHECK(v.integer("i") == -12);
    CHECK(v.number("x") == 150.0);
    CHECK(v.string("s") == "a\"b\\c\n\xC3\xA9\xF0\x9F\x98\x80");
    CHECK(v["a"].size() == 3);
    CHECK(v["a"][1][0].asInt() == 2);
    CHECK(v["a"][1][1].isObject());
    CHECK(v["o"].string("k") == "v");
    // Missing members and wrong types fall back
    CHECK(v["missing"].isNull());
    CHECK(v["missing"]["deeper"][3].isNull());
    CHECK(v.integer("s", 7) == 7);
    CHECK(v.string("i", "fallback") == "fallback");
    CHECK(v["a"][99].isNull());
}

TEST_CASE("Json: numbers that no int can hold become the nearest one") {
    const json::ParseResult result = json::parse("[1e30, -1e30, 2.9, -2.9, \"7\"]");
    REQUIRE(result);
    CHECK((*result.value)[0].asInt() == 2147483647);
    CHECK((*result.value)[1].asInt() == -2147483647 - 1);
    CHECK((*result.value)[2].asInt() == 2);
    CHECK((*result.value)[3].asInt() == -2);
    CHECK((*result.value)[4].asInt(5) == 5);
}

TEST_CASE("Json: reports errors with a position") {
    for (const char* bad : {"", "{", "[1,]", "{\"a\" 1}", "tru", "01", "1.", "\"abc", "[1] 2", "{\"a\":1,}",
                            "\"\\x\"", "\"\\ud800\"", "-", "{1: 2}"}) {
        const json::ParseResult r = json::parse(bad);
        CHECK_FALSE(r);
        CHECK(r.error.find("line 1, column") == 0);
    }
    const json::ParseResult r = json::parse("{\n  \"a\": [1, 2\n}");
    REQUIRE_FALSE(r);
    CHECK(r.error.find("line 3") == 0);
    // Depth limit
    CHECK_FALSE(json::parse(std::string(300, '[') + std::string(300, ']')));
    CHECK(json::parse(std::string(100, '[') + std::string(100, ']')));
}

TEST_CASE("Json: write round-trips") {
    json::Value v(json::Value::Object{});
    v.object()["name"] = "tile \"A\"\n";
    v.object()["count"] = 3;
    v.object()["ratio"] = 0.25;
    v.object()["list"] = json::Value::Array{json::Value(true), json::Value(), json::Value(-1.5)};
    v.object()["empty"] = json::Value::Object{};
    const std::string compact = json::write(v);
    CHECK(compact == R"({"count":3,"empty":{},"list":[true,null,-1.5],"name":"tile \"A\"\n","ratio":0.25})");
    const std::string pretty = json::write(v, 2);
    CHECK(pretty.find("\n  \"count\": 3") != std::string::npos);
    for (const std::string& text : {compact, pretty}) {
        const json::ParseResult back = json::parse(text);
        REQUIRE(back);
        CHECK(*back.value == v);
    }
}

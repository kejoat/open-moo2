// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The strict JSON reader for files of strangers (#620).
#include "openmoo2/core/json.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string>

using namespace openmoo2;

TEST_CASE("json: a tree with the line of every value", "[core][json]") {
    const auto r = parse_json("{\n  \"a\": [1, -2, true, null],\n  \"b\": { \"c\": \"x\\u00e4\\n\" }\n}\n");
    REQUIRE(r.value);
    const JsonValue* a = r.value->find("a");
    REQUIRE(a != nullptr);
    CHECK(a->line == 2);
    REQUIRE(a->items.size() == 4);
    CHECK(a->items[1].integer == -2);
    CHECK(a->items[2].boolean);
    const JsonValue* b = r.value->find("b");
    REQUIRE(b != nullptr);
    CHECK(b->line == 3);
    CHECK(b->find("c")->string == "x\xC3\xA4\n");
    CHECK(r.value->find("d") == nullptr);
}

TEST_CASE("json: numbers that are not whole keep their text and their own type", "[core][json]") {
    for (const char* text : {"1.5", "2e3", "3.0", "1234567890123456789012"}) {
        const auto r = parse_json(text);
        REQUIRE(r.value);
        CHECK(r.value->type == JsonValue::Type::number);
        CHECK_FALSE(r.value->is_integer());
        CHECK(r.value->string == text);
    }
    CHECK(parse_json("999999999999999999").value->integer == 999999999999999999LL);
}

TEST_CASE("json: what is not strict JSON is refused with line and column", "[core][json]") {
    const auto r = parse_json("{\n \"a\": 1,\n \"a\": 2 }");
    CHECK_FALSE(r.value);
    CHECK(r.error_line == 3);
    CHECK(r.error.find("duplicate") != std::string::npos);
    for (const char* text : {"",    "{",   "[1,]",   "{\"a\":1,}", "// x\n1",     "'a'",      "01",
                             "+1",  "nul", "\"\t\"", "\"\\x\"",    "\"\\ud800\"", "\"\xC3\"", "\"\xC0\x80\"",
                             "1 2", "[1",  "\"a",    "{\"a\" 1}",  "-",           "1.",       "1e"}) {
        INFO(text);
        const auto bad = parse_json(text);
        CHECK_FALSE(bad.value);
        CHECK_FALSE(bad.error.empty());
    }
}

TEST_CASE("json: depth and number of values are limited", "[core][json]") {
    CHECK(parse_json(std::string(60, '[') + std::string(60, ']')).value);
    CHECK_FALSE(parse_json(std::string(100'000, '[')).value);
    std::string many = "[0";
    for (std::size_t i = 0; i < kMaxJsonValues; ++i) {
        many += ",0";
    }
    CHECK_FALSE(parse_json(many + "]").value);
}

TEST_CASE("json: excerpts are short and never cut a letter", "[core][json]") {
    const auto r = parse_json("\"\xC3\xA4\xC3\xA4\xC3\xA4\xC3\xA4\"");
    REQUIRE(r.value);
    CHECK(json_excerpt(*r.value) == "\"\xC3\xA4\xC3\xA4\xC3\xA4\xC3\xA4\"");
    CHECK(json_excerpt(*r.value, 4) == "\"\xC3\xA4...");
    CHECK(utf8_length(r.value->string) == 4);
}

TEST_CASE("json: the mark some Windows editors write in front does no harm (#1661)", "[core][json]") {
    const std::string mark = "\xEF\xBB\xBF";
    const auto r = parse_json(mark + "{\n\"a\": 1}");
    REQUIRE(r.value);
    CHECK(r.value->find("a")->line == 2);
    // The columns are those the editor shows.
    CHECK(parse_json(mark + "{x").error == parse_json("{x").error);
    CHECK_FALSE(parse_json(mark + mark + "1").value);
    CHECK_FALSE(parse_json("[" + mark + "1]").value);
    CHECK_FALSE(parse_json(mark).value);
    // A file saved as "Unicode" gets a sentence that helps.
    for (const char* start : {"\xFF\xFE", "\xFE\xFF"}) {
        const auto wide = parse_json(std::string{start} + "{}");
        CHECK_FALSE(wide.value);
        CHECK(wide.error_line == 1);
        CHECK(wide.error.find("save it as UTF-8") != std::string::npos);
    }
}

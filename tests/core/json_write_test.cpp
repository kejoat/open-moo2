// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The writer of JSON (#1498): one layout, the same values, and nothing changes the second time.
#include "openmoo2/core/json_write.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string>

using namespace openmoo2;

namespace {
JsonValue read(std::string_view text) {
    const JsonParseResult r = parse_json(text);
    INFO(text);
    REQUIRE(r.value);
    return *r.value;
}
}  // namespace

TEST_CASE("json writer: short lists and objects in one line, the outermost never", "[core][json]") {
    CHECK(write_json(read(R"({"b":[1,-2,true,null],"a":{},"c":[],"d":{"x":"y"}})")) ==
          "{\n  \"b\": [1, -2, true, null],\n  \"a\": {},\n  \"c\": [],\n  \"d\": { \"x\": \"y\" }\n}\n");
    CHECK(write_json(read("{}")) == "{}\n");
    CHECK(write_json(read("5")) == "5\n");
    CHECK(write_json(read("[[1]]")) == "[\n  [1]\n]\n");
}

TEST_CASE("json writer: a line has at most 120 letters, letters and not bytes", "[core][json]") {
    // `  "k": ["...", 1],` with the comma behind it.
    const auto line = [](std::size_t letters, std::string_view letter) {
        std::string text;
        for (std::size_t i = 0; i < letters; ++i) {
            text += letter;
        }
        return write_json(read("{\"k\":[\"" + text + "\",1],\"l\":0}"));
    };
    const std::size_t fits = kJsonColumns - std::string_view{"  \"k\": [\"\", 1],"}.size();
    for (const std::string_view letter : {"x", "\xC3\xA4"}) {
        CHECK(line(fits, letter).find("\", 1],\n") != std::string::npos);
        CHECK(line(fits + 1, letter).find("\",\n    1\n  ],\n") != std::string::npos);
    }
}

TEST_CASE("json writer: letters stay, unseen signs are named, numbers keep every digit", "[core][json]") {
    CHECK(json_string("\xC3\xA4 \"\\/\n\r\t\x01\x7F") == "\"\xC3\xA4 \\\"\\\\/\\n\\r\\t\\u0001\\u007f\"");
    CHECK(json_string("\xC2\xA0\xE2\x80\x8B\xE2\x80\xAE\xEF\xBB\xBF") == "\"\\u00a0\\u200b\\u202e\\ufeff\"");
    CHECK(json_string("\xE2\x82\xAC\xF0\x9F\x9A\x80") == "\"\xE2\x82\xAC\xF0\x9F\x9A\x80\"");
    const std::string digits = "0.12345678901234567890123456789012345678901234567890123456789";
    CHECK(write_json(read(digits)) == digits + "\n");
    CHECK(write_json(read("1E+2")) == "1E+2\n");
}

TEST_CASE("json writer: written twice it is the same", "[core][json]") {
    const JsonValue v = read(
        "{\"a\" : [ {\"long\": "
        "\"xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
        "\", \"more\": [1,2,3,4,5,6,7,8,9,10,11,12,13,14,15]}, \"\\u00e4\\u0000\" ],\r\n\t\"b\":-0, \"\": 1.50 }");
    const std::string once = write_json(v);
    const JsonValue again = read(once);
    CHECK(same_json(v, again));
    CHECK(write_json(again) == once);
    CHECK_FALSE(same_json(v, read("{}")));
    CHECK_FALSE(same_json(read("[1,2]"), read("[2,1]")));
    CHECK_FALSE(same_json(read("{\"a\":1,\"b\":2}"), read("{\"b\":2,\"a\":1}")));
}

TEST_CASE("json writer: a line for each value counts them", "[core][json]") {
    const JsonValue v = read(R"({"a":[1,{"b":2}],"c":{},"d":3})");
    const std::string lines = write_json_lines(v);
    const JsonValue again = read(lines);
    CHECK(same_json(v, again));
    CHECK(again.line == 1);
    CHECK(again.find("a")->line == 2);
    CHECK(again.find("a")->items[0].line == 3);
    CHECK(again.find("a")->items[1].line == 4);
    CHECK(again.find("a")->items[1].find("b")->line == 5);
    CHECK(again.find("c")->line == 6);
    CHECK(again.find("d")->line == 7);
}

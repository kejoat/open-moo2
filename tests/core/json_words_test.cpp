// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The slips of somebody who writes JSON by hand (#1744): the line to look at, and what to do, in both languages.
#include "openmoo2/core/json_words.hpp"

#include <catch2/catch_test_macros.hpp>
#include <set>
#include <string>
#include <string_view>
#include <vector>

using namespace openmoo2;

TEST_CASE("json words: every slip says what to do and where", "[core][json]") {
    struct Slip {
        std::string_view text;
        JsonFault fault;
        std::uint32_t line;  // where the author has to look
        std::string_view en, de;
    };
    const std::vector<Slip> slips{
        {"", JsonFault::empty_file, 1, "is empty", "ist leer"},
        {"\xFF\xFE{", JsonFault::utf16, 1, "encoding UTF-8", "Codierung UTF-8"},
        {"{\n\"a\": \"\xE4\" }", JsonFault::not_utf8, 2, "not ANSI", "nicht ANSI"},
        // The comma belongs to the line before the one at which a reader stops.
        {"{\n\"a\": 1\n\n\"b\": 2 }", JsonFault::comma_missing, 2, "comma is missing", "fehlt ein Komma"},
        {"[\n[1]\n[2] ]", JsonFault::comma_missing, 2, "comma is missing", "fehlt ein Komma"},
        // In the middle of a line the end of the line is the wrong place.
        {"{ \"a\": 1 \"b\": 2 }", JsonFault::text_after_value, 1, "from sign 10 on", "ab Zeichen 10"},
        {"[{ \"on\": \"won\" \"to\": \"x\" }]", JsonFault::text_after_value, 1, "from sign 16 on", "ab Zeichen 16"},
        {"[[1] [2]]", JsonFault::text_after_value, 1, "from sign 6 on", "ab Zeichen 6"},
        // A bracket was forgotten, the comma behind it was not.
        {"[\n{ \"a\": 1,\n{ \"a\": 2 }\n]", JsonFault::bracket_open, 3,
         "the { of line 2 is still open: a } is missing before",
         "die Klammer { aus Zeile 2 ist noch offen: Davor fehlt }"},
        {"{\n\"a\": [\n1,\n\"b\": [] }", JsonFault::bracket_open, 4,
         "the [ of line 2 is still open: a ] is missing before",
         "die Klammer [ aus Zeile 2 ist noch offen: Davor fehlt ]"},
        {"{\n\"a\": 1,\n}", JsonFault::comma_too_many, 2, "before } is one too many", "vor } ist zu viel"},
        {"[\n1,\n2,\n\n]", JsonFault::comma_too_many, 3, "before ] is one too many", "vor ] ist zu viel"},
        {"{\n\"a\": }", JsonFault::value_missing, 2, "before the } something is missing", "vor dem } fehlt etwas"},
        {"{\n\"a\": \"say \"hi\" to\" }", JsonFault::text_after_value, 2, "written \\\"",
         "\\\" hei\xC3\x9F"
         "en"},
        {"{\n\"a\": [1, 2 }", JsonFault::wrong_bracket, 2, "the [ of line 2 is still open: ] must",
         "die Klammer [ aus Zeile 2 ist noch offen: Zuerst muss ]"},
        {"{\n\"a\": {\n\"b\": 1\n", JsonFault::never_closed, 4, "the { of line 2 is still open: a } is",
         "die Klammer { aus Zeile 2 ist noch offen: Es fehlt }"},
        {"{\n\"a\":", JsonFault::never_closed, 2, "in the middle", "mittendrin"},
        {"{ \"a\": 1 }\n}", JsonFault::behind_the_end, 2, "one too many", "zu viel"},
        {"{\n\"a\" 1 }", JsonFault::colon_missing, 2, "colon is missing", "fehlt hinter dem Namen ein Doppelpunkt"},
        {"{\n'a': 1 }", JsonFault::wrong_quotes, 2, "straight quotation mark", "gerade Anf"},
        {"{\n\"a\": \xE2\x80\x9Ex\xE2\x80\x9C }", JsonFault::wrong_quotes, 2, "sign 6", "Zeichen 6"},
        {"{\n\"a\": True }", JsonFault::no_quotes, 2, "small letters", "kleingeschrieben"},
        {"{\n\"a\": yes }", JsonFault::no_quotes, 2, "between \"quotation marks\"", "zwischen \"Anf"},
        {"{\na: 1 }", JsonFault::no_quotes, 2, "sign 1", "Zeichen 1"},
        {"{ // mine\n\"a\": 1 }", JsonFault::remark, 1, "remark", "Bemerkungen"},
        {"{\n\"a\": 1 /* one */ }", JsonFault::remark, 2, "remark", "Bemerkungen"},
        {"{\n\xC2\xA0\"a\": 1 }", JsonFault::odd_blank, 2, "looks like a blank", "sieht aus wie ein Leerzeichen"},
        {"{\n\"a\": \"one\ntwo\" }", JsonFault::text_not_closed, 2, "still open at the end of this line", "noch offen"},
        {"\"a", JsonFault::text_not_closed, 1, "quotation mark \" is missing", "fehlt ein Anf"},
        {"\"a\tb\"", JsonFault::tab_in_text, 1, "tab", "Tabulator"},
        {"\"C:\\games\"", JsonFault::backslash, 1, "written twice", "doppelt geschrieben"},
        {"{\n\"a\": 1,\n\"a\": 2 }", JsonFault::name_twice, 3, "\"a\" stands here for the second", "zum zweiten Mal"},
        {"{\n\"a\": 1.e5 }", JsonFault::none, 2, "no valid JSON (column", "kein g\xC3\xBCltiges JSON (Zeichen 8)"},
    };
    std::set<JsonFault> seen;
    for (const Slip& s : slips) {
        const JsonParseResult r = parse_json(s.text);
        INFO(s.text << "\n" << r.error);
        REQUIRE_FALSE(r.value);
        CHECK(r.fault == s.fault);
        const JsonWords words = json_words(r);
        INFO(words.en << "\n" << words.de);
        CHECK(words.line == s.line);
        CHECK(words.en.find(s.en) != std::string::npos);
        CHECK(words.de.find(s.de) != std::string::npos);
        CHECK(words.en.find("  ") == std::string::npos);
        seen.insert(s.fault);
    }
    CHECK(seen.size() == static_cast<std::size_t>(JsonFault::name_twice) + 1);  // none is left out
}

// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The player's notes on the map (#304): one per star, tidy texts, the lines of the save.
#include "openmoo2/core/map_notes.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string>

using namespace openmoo2;

TEST_CASE("map notes: one note per star, sorted, replaced and removed", "[core][notes]") {
    MapNotes notes;
    notes.set({.star = 7, .sign = NoteSign::attack, .text = "  first  "});
    notes.set({.star = 2, .sign = NoteSign::settle, .text = ""});
    notes.set({.star = 7, .sign = NoteSign::avoid, .text = "second"});
    REQUIRE(notes.all().size() == 2);
    CHECK(notes.all()[0].star == 2);
    REQUIRE(notes.at(7) != nullptr);
    CHECK(notes.at(7)->text == "second");
    CHECK(notes.at(7)->sign == NoteSign::avoid);
    CHECK(notes.at(3) == nullptr);
    notes.erase(7);
    CHECK(notes.at(7) == nullptr);
}

TEST_CASE("map notes: a text has at most the limit, cut on a character border", "[core][notes]") {
    MapNotes notes;
    std::string text(kNoteTextMax - 1, 'a');
    text += "ü";  // two bytes: the second would be over the limit
    notes.set({.star = 1, .text = text});
    CHECK(notes.at(1)->text == std::string(kNoteTextMax - 1, 'a'));
    notes.set({.star = 1, .text = " \na\tb\nc\n "});
    CHECK(notes.at(1)->text == "a b\nc");
}

TEST_CASE("map notes: the lines of the save give the same notes back, bad lines are left out", "[core][notes]") {
    MapNotes notes;
    notes.set({.star = 0, .sign = NoteSign::defend, .text = "Grüße 2 x"});
    notes.set({.star = 40, .sign = NoteSign::own, .text = ""});
    MapNotes read;
    for (const std::string& line : notes.to_lines()) {
        CHECK(read.add_line(line));
    }
    CHECK(read == notes);
    for (const char* bad : {"", "x own", "3", "3 nothing", "-1 own", "100000 own", "3own"}) {
        CHECK_FALSE(read.add_line(bad));
    }
    CHECK(read == notes);
}

TEST_CASE("map notes: line breaks and backslashes come back from the lines of the save (#1459)", "[core][notes]") {
    for (const char* text : {"a\nb", "a\n\nb", "a\\nb", "a\\\\b", "\\", "a\\\nb", "c:\\new\\x", "\\\\n"}) {
        CAPTURE(text);
        MapNotes notes;
        notes.set({.star = 5, .text = text});
        const auto lines = notes.to_lines();
        REQUIRE(lines.size() == 1);
        CHECK(lines[0].find('\n') == std::string::npos);
        MapNotes read;
        CHECK(read.add_line(lines[0]));
        CHECK(read == notes);
    }
    // A note of an earlier version, which wrote the text as it was.
    for (const char* text : {"a\\b", "C:\\new", "a\\\\b", "\\\\n"}) {
        CAPTURE(text);
        MapNotes old;
        CHECK(old.add_line(std::string{"5 own "} + text));
        CHECK(old.at(5)->text == text);
        CHECK(old.to_lines()[0] == std::string{"5 own "} + text);
    }
}

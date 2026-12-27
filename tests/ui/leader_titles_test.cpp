// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The words between a leader's name and his title, by the language of the data (#1565). Made-up words.
#include "openmoo2/ui/leader_titles.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string>

using openmoo2::ui::leader_title_joiner;

namespace {

std::string joiner(int leader, std::string_view title, unsigned language) {
    const auto words = [](std::size_t number) {
        return std::string{number == 0x110 ? "usual" : number == 0x182 ? "feminine" : number == 0x186 ? "vowel" : "?"};
    };
    return leader_title_joiner(words, leader, title, language);
}

}  // namespace

TEST_CASE("leader titles: the feminine word for six leaders in every language", "[ui][leaders]") {
    for (unsigned language = 0; language < 5; ++language) {
        CHECK(joiner(1, "Tester", language) == "usual");
        for (const int woman : {10, 22, 34, 37, 39, 60}) {
            CHECK(joiner(woman, "Tester", language) == "feminine");
        }
    }
    // Data without that text: the usual one.
    CHECK(leader_title_joiner([](std::size_t n) { return std::string{n == 0x110 ? "usual" : ""}; }, 10, "T", 0) ==
          "usual");
}

TEST_CASE("leader titles: French and Italian have a word of their own before a vowel", "[ui][leaders]") {
    CHECK(joiner(10, "Artist", 2) == "vowel");
    CHECK(joiner(1, "#lu", 2) == "vowel");  // the sign the French fonts show as an accented e
    CHECK(joiner(1, "#lu", 4) == "usual");
    CHECK(joiner(10, "Artist", 4) == "vowel");
    CHECK(joiner(1, "Artist", 1) == "usual");
    CHECK(joiner(1, "Artist", 3) == "usual");
    CHECK(joiner(26, "Tester", 4) == ", lo ");
    CHECK(joiner(26, "Artist", 4) == "vowel");
    CHECK(joiner(26, "Tester", 2) == "usual");
}

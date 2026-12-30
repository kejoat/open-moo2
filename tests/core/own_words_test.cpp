// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Own names in finished texts (#2503): whole words only, the longest first, never where it is not sure what is meant.
// Made-up names.
#include "openmoo2/core/own_words.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string>
#include <utility>
#include <vector>

using openmoo2::OwnWords;

namespace {

OwnWords of(std::vector<OwnWords::Word> words) {
    return OwnWords{std::move(words)};
}

}  // namespace

TEST_CASE("own words: a name in a text becomes the own one, as a whole word (#2503)", "[core][names]") {
    const OwnWords words = of({{"Mill", "Yard"}, {"Steam Mill", "Steam Mill"}, {"Lamp", "Lamp"}, {"Rake IV", "Hoe"}});
    CHECK_FALSE(words.empty());
    CHECK(words.in_text("Mill") == "Yard");
    CHECK(words.in_text("A Mill, a Mill's wheel. Mill-pond; (Mill)") == "A Yard, a Yard's wheel. Yard-pond; (Yard)");
    // A part of a word, another case, and a longer name of the data that has it in it.
    CHECK(words.in_text("Miller mill Sawmill Mills Mill2") == "Miller mill Sawmill Mills Mill2");
    CHECK(words.in_text("a Steam Mill and a Mill") == "a Steam Mill and a Yard");
    CHECK(words.in_text("Rake IV, Rake I, Rake IVa") == "Hoe, Rake I, Rake IVa");
    CHECK(words.in_text("%s has built a Mill in %d turns") == "%s has built a Yard in %d turns");
    CHECK(words.in_text("").empty());
}

TEST_CASE("own words: two things may swap their names, for a text is only read once", "[core][names]") {
    const OwnWords words = of({{"Mill", "Lamp"}, {"Lamp", "Mill"}});
    CHECK(words.in_text("the Mill and the Lamp") == "the Lamp and the Mill");
}

TEST_CASE("own words: a name of several things changes only when all are called the same now", "[core][names]") {
    CHECK(of({{"Mill", "Yard"}, {"Mill", "Yard"}}).in_text("Mill") == "Yard");
    CHECK(of({{"Mill", "Yard"}, {"Mill", "Mill"}}).empty());
    CHECK(of({{"Mill", "Mill"}, {"Mill", "Yard"}}).in_text("Mill") == "Mill");
    CHECK(of({{"Mill", "Yard"}, {"Mill", "Shed"}}).in_text("Mill") == "Mill");
}

TEST_CASE("own words: what a player typed stays, and so does everything without a changed name", "[core][names]") {
    const OwnWords words = of({{"Mill", "Yard"}});
    const std::vector<std::string> typed{"Mill", "Old Mill Road"};
    CHECK(words.in_text("Mill", typed) == "Mill");
    CHECK(words.in_text("Old Mill Road", std::vector<std::string>{"Old Mill Road"}) == "Old Mill Road");
    CHECK(OwnWords{}.empty());
    CHECK(OwnWords{}.in_text("Mill") == "Mill");
    CHECK(of({{"Mill", "Mill"}, {"", "Yard"}, {" ", "Yard"}}).empty());
}

TEST_CASE("own words: a name of the data with a blank or another sign at an end (#2503)", "[core][names]") {
    CHECK(of({{"Mill ", "Yard"}}).in_text("a Mill burns, Mills") == "a Yard burns, Mills");
    CHECK(of({{" Mill", "Yard"}}).in_text("a Mill.") == "a Yard.");
    CHECK(of({{"Mill ", "Yard"}, {"Mill", "Yard"}}).in_text("Mill") == "Yard");
    CHECK(of({{"Mill ", "Mill "}}).empty());
    // One that keeps its name still guards the shorter one in it.
    CHECK(of({{"Steam Mill ", "Steam Mill "}, {"Mill", "Yard"}}).in_text("a Steam Mill, a Mill") ==
          "a Steam Mill, a Yard");
    CHECK(of({{"Steam-Eng.", "Pump"}}).in_text("a Steam-Eng. here, Steam-Eng") == "a Pump here, Steam-Eng");
    CHECK(of({{"Gravit&", "Pull"}}).in_text("Gravit& zero") == "Pull zero");
}

TEST_CASE("own words: signs of the fonts, UTF-8 and soft hyphens", "[core][names]") {
    // The German fonts keep the umlauts on ASCII signs: those are letters of a word.
    CHECK(of({{"M#hle", "Werft"}}).in_text("die M#hle, M#hlen") == "die Werft, M#hlen");
    CHECK(of({{"Mill", "Yard"}}).in_text("[Mill Mill{") == "[Mill Mill{");
    CHECK(of({{"Mühle", "Größe"}}).in_text("die Mühle") == "die Größe");
    // A long word of the data may have a mark where it can be parted; the text and the list need not agree.
    CHECK(of({{"Wind\bmill", "Yard"}}).in_text("a Windmill, a Wind\bmill") == "a Yard, a Yard");
    CHECK(of({{"Wind", "Yard"}}).in_text("a Wind\bmill") == "a Wind\bmill");
}

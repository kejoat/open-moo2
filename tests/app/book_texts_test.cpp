// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The encyclopedia's own sentences (#2470): their form, and which of them a game shows.
#include "../../src/app/src/book_texts.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <format>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "openmoo2/render/text.hpp"
#include "openmoo2/sim/research_rules.hpp"
#include "openmoo2/sim/rule_options.hpp"

using namespace openmoo2;

namespace {

// The technologies a sentence names, sorted; the sentence without them in `rest`.
std::vector<std::string> named(std::string_view text, std::string& rest) {
    std::vector<std::string> out;
    for (std::size_t at = 0; at < text.size(); ++at) {
        if (text[at] != '{') {
            rest += text[at];
            continue;
        }
        const std::size_t close = text.find('}', at);
        REQUIRE(close != std::string_view::npos);
        out.emplace_back(text.substr(at + 1, close - at - 1));
        at = close;
    }
    std::ranges::sort(out);
    return out;
}

const app::OwnTextGame kPlain{.name = [](int app) { return std::format("<{}>", app); },
                              .modification = [](int number) { return std::format("<m{}>", number); },
                              .androids = true,
                              .torpedoes = true};

}  // namespace

TEST_CASE("book texts: every sentence is in both languages, without a number of the rules (#2470)", "[app][book]") {
    REQUIRE(app::own_sentences().size() > 400);
    std::set<std::pair<std::string_view, std::string_view>> seen;  // the English may repeat: er, sie, es
    for (const app::OwnSentence& s : app::own_sentences()) {
        CAPTURE(s.english);
        CHECK(seen.emplace(s.english, s.german).second);
        std::string english;
        std::string german;
        const auto names = named(s.words(Language::english, true, true), english);
        CHECK(names == named(s.words(Language::german, true, true), german));
        for (const std::string& name : names) {
            const bool modification = name.starts_with('m');
            const int number = std::stoi(name.substr(modification ? 1 : 0));
            CHECK(number > 0);
            CHECK(number < (modification ? 15 : sim::kResearchApps));
        }
        for (const std::string& text : {english, german}) {
            CHECK(text.size() > 15);
            CHECK(text.size() < 175);
            CHECK(text.back() == '.');
            CHECK(std::ranges::none_of(text, [](char c) { return c >= '0' && c <= '9'; }));
            CHECK(text.find("  ") == std::string::npos);
        }
        CHECK(std::ranges::all_of(english, [](char c) { return c >= ' ' && c <= '~'; }));
        if (!s.untrue_with.empty()) {
            CHECK(sim::find_rule_option(sim::rule_option_registry(), s.untrue_with) != nullptr);
        }
    }
}

TEST_CASE("book texts: at most four sentences for a technology, and every sentence has a page (#2470)", "[app][book]") {
    std::set<const app::OwnSentence*> used;
    int pages = 0;
    for (int tech = 1; tech < sim::kResearchApps; ++tech) {
        const auto mine = app::own_sentences_of(tech);
        CHECK(mine.size() <= 4);
        CHECK(std::set<const app::OwnSentence*>(mine.begin(), mine.end()).size() == mine.size());
        used.insert(mine.begin(), mine.end());
        pages += mine.empty() ? 0 : 1;
        for (const Language language : {Language::english, Language::german}) {
            const std::string text = app::own_text(tech, language, kPlain);
            CHECK(text.empty() == mine.empty());
            CHECK(text.find('{') == std::string::npos);
        }
    }
    CHECK(pages > 200);
    CHECK(used.size() == app::own_sentences().size());
    CHECK(app::own_text(0, Language::english, kPlain).empty());
}

// Even the pages of buildings and ship parts reuse these sentences. A modification still has a name.
TEST_CASE("book texts: no discoveries on any page before they are known (#2930)", "[app][book]") {
    const app::OwnTextGame none{.modification = kPlain.modification};
    for (const Language language : {Language::english, Language::german}) {
        for (int tech = 1; tech < sim::kResearchApps; ++tech) {
            const auto text = app::own_text(tech, language, none);
            const auto full = app::own_text(tech, language, kPlain);
            for (const bool androids : {false, true}) {
                auto one = kPlain;
                one.androids = androids;
                one.torpedoes = !androids;
                const auto shown = app::own_text(tech, language, one);
                CHECK(shown.find(androids ? "orpedo" : "ndroid") == std::string::npos);
                const auto word = androids ? "ndroid" : "orpedo";
                CHECK((shown.find(word) != std::string::npos) == (full.find(word) != std::string::npos));
            }
            CAPTURE(tech, text);
            CHECK(text.find("ndroid") == std::string::npos);
            CHECK(text.find("orpedo") == std::string::npos);
            CHECK(text.find_first_of("{}") == std::string::npos);
            CHECK(text.find("  ") == std::string::npos);
        }
    }
}

TEST_CASE("book texts: a sentence is not said in a game where it is not true (#2470)", "[app][book]") {
    int by_switch = 0;
    int by_numbers = 0;
    int by_name = 0;
    for (int tech = 1; tech < sim::kResearchApps; ++tech) {
        const std::string all = app::own_text(tech, Language::english, kPlain);
        for (const app::OwnSentence* const s : app::own_sentences_of(tech)) {
            CAPTURE(tech, s->english);
            std::string rest;
            const auto full = s->words(Language::english, true, true);
            const bool names = !named(full, rest).empty();
            const std::string words = render::utf8_to_font_text(full);
            const auto says = [&](const app::OwnTextGame& game) {
                return app::own_text(tech, Language::english, game).find(words) != std::string::npos;
            };
            if (names) {  // a technology the data has no name for
                ++by_name;
                CHECK(app::own_text(tech, Language::english, {}).size() < all.size());
                continue;
            }
            CHECK(says(kPlain));
            app::OwnTextGame changed = kPlain;
            changed.changed_numbers = true;
            CHECK(says(changed) == !s->of_tables);
            by_numbers += s->of_tables ? 1 : 0;
            app::OwnTextGame with = kPlain;
            with.option_on = [s](std::string_view id) { return id == s->untrue_with; };
            CHECK(says(with) == s->untrue_with.empty());
            by_switch += s->untrue_with.empty() ? 0 : 1;
        }
    }
    CHECK(by_switch > 5);
    CHECK(by_numbers > 30);
    CHECK(by_name > 30);
}

// What a colony gets stands in tables that a mod changes (#2943): a sentence about such a number goes with one.
TEST_CASE("book texts: with a mod nothing is said that its numbers of the colonies can make untrue (#2943)",
          "[app][book][mods]") {
    for (const std::string_view words : {"It works without a single scientist",
                                         "raise the harvest, too",
                                         "The food comes without a single farmer",
                                         "It adds to the food of",
                                         "both reductions work",
                                         "Every inhabitant counts",
                                         "It works without a single worker",
                                         "They need no farmers",
                                         "They add to the food of",
                                         "in the same colony.",
                                         "get the morale bonus too",
                                         "several races in one colony lower it",
                                         "The fixed part comes even when nobody",
                                         "is only half as large",
                                         "The low price is for ships alone",
                                         "The income bonus is for",
                                         "The research bonus is for",
                                         "The food also costs money",
                                         "The increase counts on the inhabitants' taxes",
                                         "The fixed part comes without any scientist",
                                         "The bonus is for the work of farmers and workers",
                                         "Research gains nothing from it",
                                         "half is lost as pollution"}) {
        CAPTURE(words);
        int plain = 0, with_mod = 0;
        app::OwnTextGame changed = kPlain;
        changed.changed_numbers = true;
        for (int tech = 1; tech < sim::kResearchApps; ++tech) {
            plain += app::own_text(tech, Language::english, kPlain).find(words) != std::string::npos ? 1 : 0;
            with_mod += app::own_text(tech, Language::english, changed).find(words) != std::string::npos ? 1 : 0;
        }
        CHECK(plain > 0);
        CHECK(with_mod == 0);
    }
}

// The German game often has another word for a modification of a weapon than one would expect, so its name comes out of
// the player's data as that of a technology does (#2677).
TEST_CASE("book texts: the modifications of weapons are named by the data", "[app][book]") {
    int named_ones = 0;
    for (const app::OwnSentence& s : app::own_sentences()) {
        CAPTURE(s.german);
        named_ones += s.german.find("{m") != std::string_view::npos ? 1 : 0;
        for (const std::string_view word :
             {"umhüllend", "anhaltend", "Lafette", "schwerer Ausführung", "durchdringende", "panzerbrechende Mod",
              "Nahabwehr", "Überladen", "Reichweitenverlust", "Entershuttle"}) {
            CHECK(s.german.find(word) == std::string_view::npos);
        }
    }
    CHECK(named_ones >= 11);
    const std::string text = app::own_text(127, Language::german, kPlain);
    CHECK(text.find("\"<m6>\"") != std::string::npos);
    CHECK(text.find("\"<81>\"") != std::string::npos);
}

// A sentence that begins with a pronoun means the title of its page (#2677).
TEST_CASE("book texts: the pronoun fits the title of the page", "[app][book]") {
    const auto begins = [](int tech, std::string_view word) {
        return std::ranges::any_of(app::own_sentences_of(tech), [word](const app::OwnSentence* s) {
            return s->german.starts_with(word) || s->german.find(std::format("repariert {}", word)) != s->german.npos;
        });
    };
    for (const int tech : {3, 4, 200}) {  // a planning, a control, a psychology
        CAPTURE(tech);
        CHECK_FALSE(begins(tech, "Es "));
        CHECK_FALSE(begins(tech, "es "));
        CHECK_FALSE(begins(tech, "Er "));
    }
    CHECK_FALSE(begins(186, "Er "));             // "a ship of this size" stands before it
    for (int tech = 204; tech <= 211; ++tech) {  // eight fields, some of them plural
        CAPTURE(tech);
        CHECK_FALSE(begins(tech, "Es "));
    }
}

TEST_CASE("book texts: overloaded torpedoes get farther only without the other modification (#2712)", "[app][book]") {
    for (const Language language : {Language::english, Language::german}) {
        const std::string text = app::own_text(139, language, kPlain);
        CHECK(text.find("\"<m14>\"") != std::string::npos);
        CHECK(text.find("\"<m5>\"") != std::string::npos);
    }
}

TEST_CASE("book texts: both pages of slow fighters correct the speed of the game's text (#2676)", "[app][book]") {
    for (const auto& [tech, other] : {std::pair{31, 83}, std::pair{83, 31}}) {
        CAPTURE(tech);
        const std::string english = app::own_text(tech, Language::english, kPlain);
        CHECK(english.find("basic speed is lower than the text above says") != std::string::npos);
        CHECK(english.find(std::format("<{}>", other)) != std::string::npos);
        const std::string german = app::own_text(tech, Language::german, kPlain);
        CHECK(german.find("Ihr Grundtempo ist niedriger, als oben steht") != std::string::npos);
    }
}

TEST_CASE("book texts: a single race lives, with androids before it or without (#2930)", "[app][book]") {
    int found = 0;
    for (const app::OwnSentence& s : app::own_sentences()) {
        for (const bool androids : {false, true}) {
            const std::string words{s.words(Language::english, androids, true)};
            CAPTURE(words);
            CHECK(words.find("race live.") == std::string::npos);
            found += words.ends_with("a pollution-tolerant race lives.") ? 1 : 0;
        }
    }
    CHECK(found == 2);
}

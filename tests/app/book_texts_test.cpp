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

const app::OwnTextGame kPlain{.name = [](int app) { return std::format("<{}>", app); }};

}  // namespace

TEST_CASE("book texts: every sentence is in both languages, without a number of the rules (#2470)", "[app][book]") {
    REQUIRE(app::own_sentences().size() > 400);
    std::set<std::pair<std::string_view, std::string_view>> seen;  // the English may repeat: er, sie, es
    for (const app::OwnSentence& s : app::own_sentences()) {
        CAPTURE(s.english);
        CHECK(seen.emplace(s.english, s.german).second);
        std::string english;
        std::string german;
        const auto names = named(s.english, english);
        CHECK(names == named(s.german, german));
        for (const std::string& name : names) {
            const int app = std::stoi(name);
            CHECK(app > 0);
            CHECK(app < sim::kResearchApps);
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

TEST_CASE("book texts: a sentence is not said in a game where it is not true (#2470)", "[app][book]") {
    int by_switch = 0;
    int by_numbers = 0;
    int by_name = 0;
    for (int tech = 1; tech < sim::kResearchApps; ++tech) {
        const std::string all = app::own_text(tech, Language::english, kPlain);
        for (const app::OwnSentence* const s : app::own_sentences_of(tech)) {
            CAPTURE(tech, s->english);
            std::string rest;
            const bool names = !named(s->english, rest).empty();
            const std::string words = render::utf8_to_font_text(s->english);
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

// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The encyclopedia's own pages about the rules (#2817, docs/design/encyclopedia.md "Pages about the rules"). The
// numbers come from the rules of the running game, the sentences follow its switches, and a sentence that names a
// technology hidden from the reader is left out. The texts are in the codes of the fonts, with the marks for links.
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/ui/encyclopedia_book.hpp"

namespace openmoo2::app {

// What the pages ask of the game and of the player's data.
struct RulesBook {
    const PlayRules& rules;
    Language language = Language::english;
    std::function<bool(std::string_view option)> option_on{};
    std::function<std::string(int app)> technology{};          // title of its page, empty = hidden from the reader
    std::function<std::string(int number)> modification{};     // of the weapons, from 1
    std::function<std::string(std::uint16_t record)> title{};  // of a help record
    std::function<std::string(std::size_t string)> word{};     // of the data's text table
    std::string money{};                                       // the data's unit
    // The running game, for what depends on its size; without one the pages speak of every game.
    struct Game {
        int stars = 0, size = 0, empires = 0;
        int civilization = 0;  // the start level, 0..2
        bool invaders = false;
        bool events = true;
        bool tactical = true;         // battles by hand
        bool several_people = false;  // no council then
    };
    std::optional<Game> game{};
};

struct RulePage {
    std::string id{};    // short English word, the same in every language: `<rule:ID>` links to it
    std::string name{};  // font codes, as the next ones
    std::string text{};
    std::vector<ui::BookFact> facts{};
    std::string also{};   // UTF-8: more words the search finds it by
    std::string names{};  // names of the data it is found by as well, in its codes
};
struct RuleHeading {
    std::string name{};
    std::vector<RulePage> pages{};
};
// All of them under their headings, in the order of the list.
[[nodiscard]] std::vector<RuleHeading> rule_pages(const RulesBook& book);

// The table and the sentences below the data's text on the page about gravity (#2813).
[[nodiscard]] RulePage gravity_lines(const RulesBook& book);

// The text of a page of the race picks without the prices the data writes into it (#2815): the word for the cost at
// its beginning and the list of steps with prices at its end. The page shows those of the running rules.
[[nodiscard]] std::string without_pick_prices(std::string text);

}  // namespace openmoo2::app

// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Puts the pages about the rules together, sentence by sentence (encyclopedia_rules.hpp). Marks in a text:
//   %1 .. %9   the value with this number
//   {N}        the title of technology N in quotes; hidden from the reader = the whole sentence is left out
//   {mN}       weapon modification N in quotes
//   {rN}       a link to help record N in quotes, {tN} only its title
//   {wN}       word N of the data's text table
//   {?a words} only when androids are known, {?t words} torpedoes; no mark stands inside
//   " BC"      the unit of money of the player's data
// The marks <rN|words> and <rule:ID|words> stay for the pass that makes the links.
#include <array>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "encyclopedia_rules.hpp"

namespace openmoo2::app {

class RuleWriter {
public:
    using Values = std::vector<std::string>;

    explicit RuleWriter(const RulesBook& book) : book_(book) {}

    [[nodiscard]] const RulesBook& book() const noexcept { return book_; }
    [[nodiscard]] const PlayRules& rules() const noexcept { return book_.rules; }
    [[nodiscard]] bool on(std::string_view option) const { return book_.option_on && book_.option_on(option); }
    // Whether the reader may see at least one of these technologies.
    [[nodiscard]] bool shown(std::initializer_list<int> technologies) const;
    [[nodiscard]] bool androids() const { return shown({6, 7, 8}); }
    [[nodiscard]] bool torpedoes() const;  // one of them at least

    // A new heading, a new page below it, a new paragraph on the page.
    RuleWriter& heading(std::string_view english, std::string_view german);
    RuleWriter& page(std::string_view id, std::string_view english, std::string_view german,
                     std::string_view words_english, std::string_view words_german);
    RuleWriter& part();
    // The search finds the page by the name of this weapon modification, too: a word of the data, so none of ours.
    RuleWriter& found_by_modification(int number);
    // A sentence or more; a line of the table of numbers. Left out with a hidden name.
    RuleWriter& say(std::string_view english, std::string_view german, const Values& values = {});
    RuleWriter& fact(std::string_view label_english, std::string_view label_german, std::string_view english,
                     std::string_view german, const Values& values = {});

    [[nodiscard]] std::vector<RuleHeading> finish() && { return std::move(headings_); }

private:
    [[nodiscard]] std::string_view in(std::string_view english, std::string_view german) const {
        return book_.language == Language::german ? german : english;
    }
    [[nodiscard]] std::optional<std::string> filled(std::string_view text, const Values& values,
                                                    std::string_view quote) const;
    [[nodiscard]] RulePage& now() { return headings_.back().pages.back(); }

    const RulesBook& book_;
    std::vector<RuleHeading> headings_{};
    bool new_part_ = false;
};

// A number, one with its sign, a share in percent with its sign.
[[nodiscard]] std::string num(std::int64_t value);
[[nodiscard]] std::string signed_num(std::int64_t value);
// A decimal number with the sign of the language: decimal(25, 10, ...) = "2.5", decimal(-5, 100, ...) = "-0.05"; no
// zeros at its end.
[[nodiscard]] std::string decimal(std::int64_t value, int parts, Language language);

// By government 0..7: a trait of the race or the technology that brings it.
inline constexpr std::array<std::string_view, 8> kForms{"{t474}", "{42}", "{t475}", "{92}",
                                                        "{t476}", "{65}", "{t477}", "{77}"};

// The pages of each part of the list.
void colony_pages(RuleWriter& w);
void money_pages(RuleWriter& w);
void research_pages(RuleWriter& w);
void empire_pages(RuleWriter& w);
void travel_pages(RuleWriter& w);
void battle_pages(RuleWriter& w);
void galaxy_pages(RuleWriter& w);

}  // namespace openmoo2::app

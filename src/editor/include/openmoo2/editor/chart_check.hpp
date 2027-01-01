// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What is missing in a campaign, as a list for its author (#1948): each point says it in one sentence, knows its
// station, and has a repair where one is safe. The game's own reader is the judge; the chart adds what the reader can
// only say in the words of the file, and the guide's advice for the maps whose galaxy is known.
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/editor/advice.hpp"
#include "openmoo2/editor/chart.hpp"
#include "openmoo2/editor/document.hpp"
#include "openmoo2/editor/rules.hpp"

namespace openmoo2::editor {

struct Point {
    enum class Repair : std::uint8_t {
        none,
        ending,  // the way gets an ending
        begin,   // the story begins with `station`
        remove,  // the station goes
        plan,    // the map becomes `plan`
        again,   // a defeat leads nowhere: the map is tried again
        rule,    // the part of the map at `at` goes: it speaks of something that is not there
        blank,   // the blanks at the ends of the text `text_key` in `file` go
    };
    Advice::Kind kind = Advice::Kind::look;
    Words text{};
    std::string station{};  // "" = the whole campaign
    std::optional<WayRef> way{};
    Repair repair = Repair::none;
    Words button{};
    std::optional<Plan> plan{};
    Path at{};           // of a mistake in the goals and events: the part it is about, from the map on
    std::string task{};  // the goal the guide's advice is about
    // Where it stands in campaign.json: of a text the member that names it (show_me.hpp makes a page of it) ...
    Path where{};
    // ... and what the reader names: the file, and its line when it is saved; "" = it comes from the editor itself.
    std::string file{};
    std::uint32_t line = 0;
    int leader = -1;         // it is about the leader with this number (the row for the story)
    std::string language{};  // it is about the texts of this language, which is not the main one ...
    std::string text_key{};  // ... and of these about this one, "" = about all that are missing
    // Of a mistake in the goals and events (rules.hpp): only the file can change it, or the field that is wrong.
    bool by_hand = false;
    std::string member{};
};

// Whether the repair of an advice would write over something else than a text, a list by a slip in the file: only the
// file can change that, and the reader's own sentence names it.
[[nodiscard]] bool only_in_file(const Document& document, const Plan& plan, const Advice& advice);

// The galaxy of a plan if it was looked at already, else null.
using KnownGalaxy = std::function<const GalaxyFacts*(const Plan&)>;

// `found` = what the reader says, `plans` = the maps the guide can show. What stops the campaign comes first. `naming`
// = the map on which the name of a star is being typed: a blank at its end goes when the field is left. `names`: of the
// player's data, for what a goal speaks of.
[[nodiscard]] std::vector<Point> points_of(const Document& document, const Chart& chart,
                                           const std::vector<Finding>& found, const std::vector<Plan>& plans,
                                           const KnownGalaxy& known, std::string_view naming = {},
                                           const RuleNames& names = {});

}  // namespace openmoo2::editor

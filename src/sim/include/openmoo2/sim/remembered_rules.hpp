// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The rules of the last new game as the settings file remembers them (#194, #1027, docs/design/rule-options.md): what
// was chosen, not what it meant that day. A preset is kept as its word, so it takes in every repair that comes later.
// An own choice is kept as its ids and, with a minus before them, the recommended ones it leaves out: what is in
// neither came later. A save keeps the rules of its game in nearly the same way (#1030). A short list that the player
// has written by hand says what differs from "Recommended" (#1491). Pure rules, no I/O.
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "openmoo2/sim/rule_options.hpp"

namespace openmoo2::sim {

// Stands among the options of a Remake game that was begun with this program or a later one, or was taken over from
// a Classic game or the original (#1813): where no switch says otherwise it goes the original's way. A game without it
// was begun before and goes on as it was. Written like a switch of a newer program that is off (the minus), so older
// programs keep the line and say nothing.
inline constexpr std::string_view kOriginalWays = "-way.original";

// What a remembered choice means today.
struct RememberedRules {
    std::vector<std::string> enabled{};  // sorted ids that are switched on
    std::vector<std::string> newer{};    // own choice only: recommended ids it does not know yet, sorted
    std::size_t dropped = 0;             // entries that cannot be switched on any more
    bool in_part = false;                // written by hand, not naming every rule: read as changes to "Recommended"

    bool operator==(const RememberedRules&) const = default;
};

// The words the settings file gets for the ids of an accepted Rules window: "recommended", "none", "all" (Classic) or
// the entries of an own choice, sorted.
[[nodiscard]] std::vector<std::string> remembered_form(std::span<const RuleOptionDef> registry, RuleMode mode,
                                                       const std::vector<std::string>& enabled);

// Reads such words back. Files from before #1027 hold every choice as a list of ids: a list that was a preset in some
// version since #194 counts as that preset. A preset's word beside ids is what they are changes to ("none, opt.x" =
// that rule alone). A list without one that says nothing about most of the old quiet repairs, on or off, was not
// written by the program, which names every recommended one: its changes are to "Recommended" (in_part). Only a list
// of nothing but old quiet repairs stays complete: it may be "None" and a few ticks of a version before #1027.
[[nodiscard]] RememberedRules read_remembered(std::span<const RuleOptionDef> registry, RuleMode mode,
                                              const std::vector<std::string>& remembered);

// The options of a Remake game as its save keeps them: the enabled ids, and with a minus before them the switches that
// are off although the Remake always did so before they existed (RuleOptionDef::remake_always) or recommends them. An
// older program keeps such an entry and reads nothing from it. `newer` (newer_options) is left out: the next load has
// to find it unknown again (#1094).
[[nodiscard]] std::vector<std::string> saved_options(std::span<const RuleOptionDef> registry,
                                                     const std::vector<std::string>& enabled,
                                                     const std::vector<std::string>& newer = {});

// Reads them back: the enabled ids, and with their minus those that the registry does not know, which a newer program
// has off (they go back into the save). A switch of that kind that the save does not know is on: the game goes on as it
// was begun, whatever the program learned since. A part of a switch that became a
// switch of its own and is off now (fix.colony.foreign_outpost_safe, #1062) is on only when the player had ticked the
// old switch himself, that is when the list has fewer than half of the quiet repairs that every preset but "None" has.
// A name counts once, and of unknown ones only the first 512 stay: a save has room for 1024 (#1064).
[[nodiscard]] std::vector<std::string> read_saved_options(std::span<const RuleOptionDef> registry,
                                                          const std::vector<std::string>& saved);

// The options of a Classic game that goes on in the Remake: exactly what was ticked there, and what the Remake always
// did. A Classic list never says what is off (it holds fix.* lines only), so nothing is guessed from its age or its
// length (#1982). Sorted.
[[nodiscard]] std::vector<std::string> imported_options(std::span<const RuleOptionDef> registry,
                                                        const std::vector<std::string>& classic);

// The recommended switches that came after the program that wrote these names, sorted: they are off, and the player was
// never asked. A list from before #1094 does not name what it leaves out; there it is what its newest name does not
// know, and nothing when the player has begun with "None" and ticked his switches himself.
[[nodiscard]] std::vector<std::string> newer_options(std::span<const RuleOptionDef> registry,
                                                     const std::vector<std::string>& saved);

}  // namespace openmoo2::sim

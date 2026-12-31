// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Turns the chosen rule options of a game into the switches of the rule structs (#194, docs/design/rule-options.md
// "Implemented fixes"). The tables are never changed: only flags that default to "off" = the original 1.31 behaviour,
// so with no option on the rules are exactly the vanilla ones (the rule set hash does not include the flags).
#include <span>
#include <string>
#include <string_view>

#include "openmoo2/sim/council_rules.hpp"
#include "openmoo2/sim/new_game_rules.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {

// Sets the flag of every implemented `fix.*` id in `enabled` that works through the turn rules; unknown ids and ids
// that act elsewhere (e.g. `fix.popup.colony_ship_count` in the user interface, `opt.galaxy.*` in the generator) are
// ignored.
void apply_rule_fixes(TurnRules& rules, std::span<const std::string> enabled) noexcept;
// The Remake's games (#1777): numbers that a long or large game drives out of the original's 8 and 16 bits keep their
// value or stop at the end of their field, instead of beginning again at 0 or below it. No switch: Classic never has it
// (its numbers are the original's), every game of the Remake does. The same mark repairs two answers of an empire
// without a home world (#2665, #2666).
void use_whole_numbers(TurnRules& rules) noexcept;
// The switches of the combat rules alone (part of the one above).
void apply_rule_fixes(CombatRules& rules, std::span<const std::string> enabled) noexcept;
// Those of ship design and of research alone: the first designs (#976) and the technologies of an advanced start (#995)
// are made before there are turn rules.
void apply_rule_fixes(DesignRules& rules, std::span<const std::string> enabled) noexcept;
void apply_rule_fixes(ResearchRules& rules, std::span<const std::string> enabled) noexcept;
// The switches of the spies' and the leaders' rules alone, for screens that show their numbers (parts of the first
// one).
void apply_rule_fixes(EspionageRules& rules, std::span<const std::string> enabled) noexcept;
void apply_rule_fixes(LeaderRules& rules, std::span<const std::string> enabled) noexcept;
// Those of diplomacy, for the lists of an audience.
void apply_rule_fixes(DiplomacyRules& rules, std::span<const std::string> enabled) noexcept;
// The rules of a new game.
void apply_rule_fixes(NewGameRules& rules, std::span<const std::string> enabled) noexcept;
// The final score's part of the first one: with `opt.galaxy.no_orion` there is no Orion score entry (#1176).
void apply_rule_fixes(EndgameRules& rules, std::span<const std::string> enabled) noexcept;

}  // namespace openmoo2::sim

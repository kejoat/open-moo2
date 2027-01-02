// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a mod's script writes, turned into conditions and orders of the simulation: every name is looked up and every
// number asked for its place in the game's tables. The error is a sentence for the author.
#include <span>
#include <string>

#include "openmoo2/core/expected.hpp"
#include "openmoo2/mods/mod.hpp"
#include "openmoo2/mods/script.hpp"
#include "openmoo2/scripting/campaign_api.hpp"
#include "openmoo2/sim/mission.hpp"

namespace openmoo2::mods {

// The mod whose names are looked up, and the number of empires in the game.
struct ScriptWords {
    const Mod& mod;
    int empires = 0;
};
// The question as a condition whose value is the answer; not for turn, empires, person and single things
// (scripting::is_sight).
[[nodiscard]] Expected<sim::MissionCondition, std::string> condition_of(const ScriptWords& words,
                                                                        scripting::Function question,
                                                                        std::span<const scripting::Value> args);
[[nodiscard]] Expected<sim::CampaignOrder, std::string> order_of(const ScriptWords& words,
                                                                 const scripting::Command& command);
// Whether an order that order_of() refuses names only what the game has: then the game says no to it and the script
// goes on, as the page for authors says. Technology 0, one that changes the government, one empire twice (#3021).
[[nodiscard]] bool game_says_no(const ScriptWords& words, const scripting::Command& command);
// What act.ask asks, without the turn; whether a person plays the empire is not looked at.
[[nodiscard]] Expected<AskedQuestion, std::string> question_of(const ScriptWords& words,
                                                               const scripting::Command& command);
// The place of a name in "shown" of mod.json.
[[nodiscard]] Expected<int, std::string> shown_name(const Mod& mod, const scripting::Value& arg);
// The empire of an argument, from 0.
[[nodiscard]] Expected<int, std::string> empire_of(const ScriptWords& words, const scripting::Value& arg);

}  // namespace openmoo2::mods

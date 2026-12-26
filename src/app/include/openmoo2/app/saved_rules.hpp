// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The rules a saved game was played with, against the rules of this program (#936, docs/design/remake-save.md "Other
// rules"). The shipped tables change from version to version, so another number alone is nothing the player hears of.
#include <cstdint>
#include <string>

#include "openmoo2/app/rules_of_game.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"

namespace openmoo2::app {

// What a load does about it.
enum class RulesAnswer : std::uint8_t {
    silent,  // the same rules, or none recorded
    log,     // an update of the program: a line in the log
    tell,    // the game loads, and the player reads a sentence first
    refuse,  // the game needs something this program does not have; it is not loaded
};
struct SavedRules {
    RulesAnswer answer = RulesAnswer::silent;
    std::string log{};   // the line for the log
    std::string text{};  // tell, refuse: for the player in his language, UTF-8
    std::string once{};  // tell: what it is about; the program says the same only once while it runs
};

// `rules` empty = no tables are open (tests): only what the save needs is looked at. `classic` = a run of Classic,
// which has no messages of ours: tell becomes log.
[[nodiscard]] SavedRules check_saved_rules(const save::LoadedSave& loaded, const RulesOfGame& rules, Language language,
                                           bool classic);

// Whether a program with a higher version number than this one wrote the game: a part of it that cannot be read is no
// damage then (#1411).
[[nodiscard]] bool written_by_newer(const save::Sidecar& sidecar);

}  // namespace openmoo2::app

// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Changing the rules of the running game (#1094, S130, docs/design/rule-options.md "Rules of a running game"; Remake
// only). There is one way: the game is kept as it is, then every part of the program that remembers something of the
// old rules is put right, and the recording begins anew. Which switches may change: sim/running_rules.hpp.
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/ui/native_look.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// The switches that are on in a game's list and that this program knows, sorted. What a newer program has written into
// it stays in the save, but nobody can show or change it here (#936).
[[nodiscard]] std::vector<std::string> known_ones(std::span<const std::string> options);

// Why the rules of the running game can only be read now, UTF-8; nothing = the open ones can be changed. `from_map`:
// nothing but the map lies under the settings. Screens take some rules when they open, and a turn, a battle or a
// window that waits has begun with the old ones.
[[nodiscard]] std::optional<ui::Bilingual> rules_fixed_now(const Session& session, bool from_map);

// Gives the running game these rules (ids that are switched on). First the game is kept (kept_games.hpp); when that
// does not work, or a switch is locked, unknown or not implemented, nothing changes. Returns why, in the player's
// language, empty = done or there was nothing to change.
[[nodiscard]] std::string change_running_rules(Session& session, const std::vector<std::string>& wanted);

// The warning before that, over the Rules window. `changed` becomes true when it was done. Stays when nothing would
// change.
[[nodiscard]] ui::Transition ask_before_rules_change(Session& session, const std::vector<std::string>& wanted,
                                                     std::shared_ptr<bool> changed);

// The player looks at the rules of his game: what came after it was begun is new no more, also after loading (S150).
void rules_seen(Session& session);

}  // namespace openmoo2::app

// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The build lists at work (#295, docs/design/build-lists.md): put on colonies, given to new ones, and what waits
// outside the original's queue brought in at the start of a turn. Every change of a queue is a SetBuildQueue command.
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"
#include "openmoo2/core/build_lists.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// What applying a build list did.
struct ListResult {
    int added = 0;     // items that went into the queue
    int waiting = 0;   // items that wait for their turn
    int replaced = 0;  // endless items that took the place of another one
};

// Puts `items` on a colony of the viewer: behind what is ordered, what stands or is ordered already left out. What does
// not fit or cannot be built yet waits, instead of what waited there before. `replace_endless`: the list's closing item
// takes the place of the endless item at the end of the queue (not for what waited, #460).
ListResult put_on_colony(Session& session, std::uint16_t colony, const std::vector<std::int16_t>& items,
                         bool replace_endless = true);
// What waits at the colony, null = nothing.
[[nodiscard]] const BuildWait* waiting_at(const Session& session, std::uint16_t colony) noexcept;
void forget_waiting(Session& session, std::uint16_t colony);
// Sets what waits at a colony of the viewer (none = no entry); a colony that has an entry keeps its place in the list.
void set_waiting(Session& session, std::uint16_t colony, std::vector<std::int16_t> items);

// The start of a turn of the viewer: what waits at his colonies goes into their queues as far as it can, and his new
// colonies of the turn (note_joined_colonies) get their list. Off with the comfort `build_lists`.
void bring_in_waiting(Session& session);
// The viewer has just founded a colony on `planet`: the list for such colonies is put on it, if there is one.
void start_new_colony(Session& session, std::uint16_t planet);

// What waits at a colony that is not its empire's any more (lost, destroyed, another one in its record) is forgotten,
// for every empire and also while the comfort is off: a colony taken back starts without the old plan (#2073). `before`
// is the game as it was before the turn, null = none to compare with.
void forget_lost_waits(Session& session, const save::SaveFile* before);
// The turn has made these colonies join a human's empire: each gets the list for new colonies when that human's turn
// starts (bring_in_waiting), also after a save in between.
void note_joined_colonies(Session& session, const std::vector<std::uint16_t>& colonies);
// The viewer's notes of new colonies are dropped: the list is for the start of the turn of a new colony only. Later it
// would go over the orders the player has given there since.
void drop_new_colony_notes(Session& session);
// The lines of the Remake save and back; lines that are not understood are skipped.
[[nodiscard]] std::vector<std::string> build_wait_lines(const Session& session);
void restore_build_waits(Session& session);

// The window of the lists over `top` (the build screen, the colony screen or the colonies list). `say` shows a message
// (English, German).
[[nodiscard]] ui::Transition open_build_lists(Session& session, ui::Screen& top,
                                              std::function<void(const std::string&, const std::string&)> say);

}  // namespace openmoo2::app

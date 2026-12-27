// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What the switches of the settings page do outside the screens (#259, docs/re/game-menu.md "The switches"), and the
// small marks the screens leave in the running game (save/player_marks.hpp).
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>

#include "openmoo2/app/app.hpp"
#include "openmoo2/ui/info_screen.hpp"
#include "openmoo2/ui/screen.hpp"

namespace openmoo2::app {

// A click on an own outpost, in the star box or by the switch below: the original's notice that this is one (#1648).
// nullopt = the colony is none; Transition::stay() = the notice could not be made.
[[nodiscard]] std::optional<ui::Transition> outpost_notice(Session& session, std::uint16_t colony);

// A click on a star with the switch "open a colony at once" on: the colony screen (or the original's notice for an
// outpost). nullopt = the star system popup as always.
[[nodiscard]] std::optional<ui::Transition> open_colony_at_once(Session& session, std::size_t star);

// A box that opens over the map: with the switch for growing boxes on a frame grows from `from` to `box` first (both in
// the box's own 640 x 480 frame). Without the switch, or when nothing opens, `opened` as it is.
[[nodiscard]] ui::Transition grow_open(const Session& session, render::Point from, render::Rect box,
                                       ui::Transition opened, render::Point frame_shift);

// A window that the original opens for a star over the map (0xC702E, docs/re/game-menu.md "Windows that move the map";
// Classic only). Zoomed in, the map first goes to the star: always when the star is in sight, and with the switch for
// growing boxes also when it is not. Nothing moves it back (a fault, fix.ui.map_stays). With that switch the window
// then grows out of the star. `picture`: the size of its picture, which stands in the middle of the screen.
[[nodiscard]] ui::Transition open_at_star(Session& session, int star, render::Size picture, ui::Transition opened);
[[nodiscard]] std::unique_ptr<ui::Screen> open_at_star(Session& session, int star, render::Size picture,
                                                       std::unique_ptr<ui::Screen> opened);
// Only the way of the map to the star, for a window that does not grow.
void show_star_of_window(Session& session, int star);
// The stars of two such windows: the tax box takes the home world's, the offer of a leader one that has nothing to do
// with him (the original takes the number of a colony for that of a planet).
[[nodiscard]] int star_of_tax_box(const Session& session);
[[nodiscard]] int star_of_leader_offer(const Session& session);

// The box of `opened` without the growing frame: a box that comes back after an order does not grow again.
[[nodiscard]] ui::Transition box_at_once(ui::Transition opened);

// The colony screen of `colony` opens: the running game notes it as the last one of its star.
void note_colony_opened(Session& session, std::uint16_t colony);

// The colonies list is left with colonists in hand (`fix.ui.list_put_back` off): the sums stay without their work until
// the next calculation.
void leave_colonists_in_hand(Session& session, std::uint16_t colony, std::uint8_t pop);
// The build screen calculates its colony, which ends that state.
void calculate_colony(Session& session, std::uint16_t colony);

// The player has read what the colony screen told on entry (docs/re/colony-screen.md "Notice on entry").
void clear_colony_notice(Session& session, std::uint16_t colony);

// Where the information screen keeps its page and graphs: the player record of the running game.
[[nodiscard]] ui::InfoScreen::Keep keep_info_screen(Session& session);

}  // namespace openmoo2::app

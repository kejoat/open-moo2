// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The windows of a turn at the computer of a guest (docs/design/network-step-5.md section 1, #2493): the turn is
// calculated at another computer, its questions come over the line, each with the guest's copy of the game at that
// moment. They open here as at one computer, over the map of that copy.
#include <memory>
#include <string>

#include "openmoo2/app/app.hpp"
#include "openmoo2/app/net_messages.hpp"
#include "openmoo2/app/net_play.hpp"
#include "openmoo2/core/expected.hpp"
#include "openmoo2/ui/box_scale.hpp"
#include "openmoo2/ui/hotseat_screens.hpp"
#include "openmoo2/ui/screen.hpp"
#include "openmoo2/ui/surface.hpp"

namespace openmoo2::app {

// Opens the windows of the guest's row (NetGuest::question), one after the other, and leaves for the console when no
// more come. It is for a session whose Session::net_game is a JoinedGame; with any other it leaves at once.
[[nodiscard]] std::unique_ptr<ui::Screen> guest_windows_screen(Session& session, std::string name);

// What the console says to whoever waits, at both ends: the turn, what happens now, and what everybody does. `turn`:
// where the game stands, null = nobody has said it yet. `instead`: a sentence (UTF-8) that takes the place of what
// happens now, "" = none. The names come from the session's game; without one there are no rows.
// `names`: the copy in the session is of that game, else nobody is named.
[[nodiscard]] ui::OthersView others_view(const Session& session, const TurnWord* turn, const std::string& instead,
                                         bool names = true);

// Why there is no connection, in the guest's language (UTF-8): the sentence of that box and of the page to join.
[[nodiscard]] std::string why_not_connected(const Session& session, const NetGuest& guest);

// The box of a guest without a connection: why, as far as that is known, and the ways on: another try, unless it would
// end alike, or the main menu. It calls Session::net_game. The error names what is missing for it.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> no_connection_box(Session& session,
                                                                                   const NetGuest& guest);

// The box of a guest when no game runs any more at the computer that decides: wait for the next one there, or the main
// menu.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> game_over_box(Session& session);

// The box of a guest whose empire has fallen while the others play on: stay at the console, or the main menu.
[[nodiscard]] Expected<std::unique_ptr<ui::Screen>, std::string> fallen_box(Session& session);

// The sign of a broken line (NetGame::sign) over whatever the program shows, as every short message of the program at
// the upper edge; the console says it itself. `boxes`: how boxes stand on the picture (ScreenStack::box_scale).
void draw_net_sign(ui::Surface& surface, const Session& session, const ui::Screen* top, const ui::BoxScale& boxes = {});

}  // namespace openmoo2::app

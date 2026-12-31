// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// What a save of a network game says about its people (#2766, docs/design/network-step-5.md section 2, section `seat`
// of the Remake save): who sits at another computer, and the news of the turn somebody there has got and not read yet.
// In the running program both stand in the session (Session::seats_elsewhere, Session::far_news). Never a secret of a
// seat: a save that is passed on gives nobody a seat.
#include <span>
#include <string>
#include <vector>

#include "openmoo2/app/app.hpp"

namespace openmoo2::app {

// One line each, printable ASCII; none for a game in which nobody sits elsewhere.
//   game <32 hexadecimal digits>                   the number under which this computer has the secrets of its seats
//   <empire> elsewhere
//   <empire> news <stardate x 10> <form> <hex>     the bytes of write_news(); a long one goes on in the next such line
[[nodiscard]] std::vector<std::string> saved_seat_lines(const Session& session);

// Their counterpart after a load. Left out with a line in the log: whoever is no living person of the game, news of
// another turn (a program that does not know the section keeps it and plays on), or of another form.
void restore_saved_seats(Session& session, std::span<const std::string> lines);

// The news somebody at another computer had got when their seat came here, or the game was saved: whoever sits down
// here for `empire` is told them once. Nothing when there are none, or the turn has brought its own.
void tell_kept_news(Session& session, std::uint16_t empire);

}  // namespace openmoo2::app

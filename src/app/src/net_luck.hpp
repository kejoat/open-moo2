// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The luck of a running network game (#2595). The state of the random numbers is one number of 32 bits, and what
// somebody sees of his own orders and turns is enough to work it out. So at the computer that decides it is a new one
// from the operating system after every order of a guest that drew, and at the start and the end of each turn. Every
// other game keeps its one stream.
#include <string_view>

#include "openmoo2/app/app.hpp"

namespace openmoo2::app {

// Only in a network game that this computer decides; else nothing happens. It goes into the recording as a change, so
// that plays as it was. Never while the turn's thread works on the game. `when`: for the log.
void take_fresh_luck(Session& session, std::string_view when);

}  // namespace openmoo2::app

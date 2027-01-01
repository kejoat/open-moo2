// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// The room of a network game in words (#2766): what its screen shows of NetRoom, in the player's language.
#include <array>
#include <string>

#include "openmoo2/app/game_to_be.hpp"
#include "openmoo2/app/net_room.hpp"
#include "openmoo2/core/comfort_settings.hpp"
#include "openmoo2/net/connection.hpp"
#include "openmoo2/ui/net_room_screen.hpp"

namespace openmoo2::app {

// `place`: where the others find this computer. `now`: the host's clock, for how long somebody has been gone.
[[nodiscard]] ui::NetRoomView net_room_view(const NetRoom& room, const std::string& place, net::Millis now,
                                            Language language);

// Why a choice of race and banner does not count (UTF-8); "" = it does.
[[nodiscard]] std::string verdict_text(GameToBe::Verdict verdict, Language language);

// The words of the console's buttons at the computer that decides: save, room, play for somebody, do not wait.
[[nodiscard]] std::array<std::string, ui::kConsoleButtons> console_words(Language language);

// Why somebody was sent away, one or two sentences (UTF-8) that name what the host has; "" = the line of somebody
// unknown ended by itself, which tells the host nothing.
[[nodiscard]] std::string refusal_text(const NetRoom::Refusal& refusal, Language language);

}  // namespace openmoo2::app

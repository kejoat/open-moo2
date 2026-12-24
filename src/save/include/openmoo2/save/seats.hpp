// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Several humans at one computer in a save (docs/re/hotseat.md): the game mode, who is a human, whose turn is over and
// the player at the computer.
#include <cstdint>
#include <vector>

#include "openmoo2/save/save.hpp"

namespace openmoo2::save {

inline constexpr std::size_t kSeatEliminatedOffset = 0x24;  // u8: 1 = the empire is gone
inline constexpr std::size_t kSeatControlOffset = 0x28;     // u8: 100 = a human
inline constexpr std::size_t kSeatDoneOffset = 0x2D;        // u8: 1 = his turn is over, cleared by the turn's end
inline constexpr std::size_t kSeatLineOffset =
    0x2B;  // s16: the number of the human's computer in the network, -1 = none
inline constexpr std::uint8_t kHumanControl = 100;

// Game mode as the save stores it.
enum class GameMode : std::uint8_t { single = 0, hotseat = 1, network = 2, modem = 3 };

[[nodiscard]] GameMode game_mode(const SaveFile& save);
void set_game_mode(SaveFile& save, GameMode mode);
// What the original's list of saves for several people does to every game it opens, whatever way it was played (#605):
// from here on all humans sit at one computer. Who left a network game belongs to the computer already.
void to_one_computer(SaveFile& save);

// The humans whose empire still exists, in the order of the player list.
struct Seat {
    std::uint16_t empire = 0;
    bool done = false;
};
// The humans still in the game, and the marks of a hotseat round.
[[nodiscard]] std::vector<Seat> living_seats(const SaveFile& save);
void set_turn_done(SaveFile& save, std::uint16_t empire, bool done);
// A new turn: every mark goes, also those of the empires that are gone, as in the original.
void clear_turn_done(SaveFile& save);

void set_current_player(SaveFile& save, std::uint16_t empire);

// The news of the turn were shown to the empire (a bit per empire, cleared by the turn's end).
[[nodiscard]] bool news_shown(const SaveFile& save, std::uint16_t empire);
void set_news_shown(SaveFile& save, std::uint16_t empire);
void clear_news_shown(SaveFile& save);
// The reports of the turn are through for the empire.
[[nodiscard]] bool reports_done(const SaveFile& save, std::uint16_t empire);

}  // namespace openmoo2::save

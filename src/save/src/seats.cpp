// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Hotseat marks of a save: game mode, the humans' seats, who finished the turn and saw the news.
#include "openmoo2/save/seats.hpp"

#include <algorithm>

#include "openmoo2/core/log.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/message_queue.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::save {
namespace {

// Empires of the save, and one byte behind the ship table by file offset (0 past the end).
std::size_t players(const SaveFile& save) {
    return std::min<std::size_t>(save.player_count, save.players.size());
}

std::uint8_t tail_at(const SaveFile& save, std::size_t offset) {
    const std::size_t at = offset - kTailOffset;
    return at < save.tail.size() ? save.tail[at] : std::uint8_t{0};
}

void put_tail(SaveFile& save, std::size_t offset, std::uint8_t value) {
    if (const std::size_t at = offset - kTailOffset; at < save.tail.size()) {
        save.tail[at] = value;
    }
}

// The marks behind the ship table have a bit for each of the original's empires (kTailEmpires).
bool bit_of(std::uint8_t mask, std::uint16_t empire) {
    return empire < kTailEmpires && ((mask >> empire) & 1) != 0;
}

}  // namespace

GameMode game_mode(const SaveFile& save) {
    const std::uint8_t mode = save.header.raw[kGameModeOffset];
    return mode <= 3 ? static_cast<GameMode>(mode) : GameMode::single;
}

void set_game_mode(SaveFile& save, GameMode mode) {
    OPENMOO2_LOG_DEBUG("save", "game mode set to {}", static_cast<int>(mode));
    save.header.raw[kGameModeOffset] = static_cast<std::uint8_t>(mode);
}

std::vector<Seat> living_seats(const SaveFile& save) {
    std::vector<Seat> out;
    for (std::size_t p = 0; p < players(save); ++p) {
        const auto& raw = save.players[p].raw;
        if (raw[kSeatControlOffset] == kHumanControl && raw[kSeatEliminatedOffset] == 0) {
            out.push_back({.empire = static_cast<std::uint16_t>(p), .done = raw[kSeatDoneOffset] != 0});
        }
    }
    return out;
}

void set_turn_done(SaveFile& save, std::uint16_t empire, bool done) {
    OPENMOO2_LOG_DEBUG("save", "empire {}: turn done = {}", empire, done);
    if (empire < players(save)) {
        save.players[empire].raw[kSeatDoneOffset] = done ? 1 : 0;
    }
}

void clear_turn_done(SaveFile& save) {
    for (std::size_t p = 0; p < players(save); ++p) {
        save.players[p].raw[kSeatDoneOffset] = 0;
    }
}

void set_current_player(SaveFile& save, std::uint16_t empire) {
    OPENMOO2_LOG_DEBUG("save", "current empire set to {}", empire);
    put_tail(save, kCurrentPlayerOffset, static_cast<std::uint8_t>(empire & 0xFF));
    put_tail(save, kCurrentPlayerOffset + 1, static_cast<std::uint8_t>(empire >> 8));
}

bool news_shown(const SaveFile& save, std::uint16_t empire) {
    return bit_of(tail_at(save, kNewsShownOffset), empire);
}

void set_news_shown(SaveFile& save, std::uint16_t empire) {
    OPENMOO2_LOG_TRACE("save", "empire {}: news shown", empire);
    if (empire < kTailEmpires) {
        put_tail(save, kNewsShownOffset, static_cast<std::uint8_t>(tail_at(save, kNewsShownOffset) | (1U << empire)));
    }
}

void clear_news_shown(SaveFile& save) {
    put_tail(save, kNewsShownOffset, 0);
}

bool reports_done(const SaveFile& save, std::uint16_t empire) {
    return bit_of(tail_at(save, kReportsDoneOffset), empire);
}

}  // namespace openmoo2::save

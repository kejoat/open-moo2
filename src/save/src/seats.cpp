// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Hotseat marks of a save: game mode, the humans' seats, who finished the turn and saw the news.
#include "openmoo2/save/seats.hpp"

#include <algorithm>
#include <format>
#include <string_view>
#include <variant>

#include "openmoo2/core/log.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/message_queue.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "tail_values.hpp"

namespace openmoo2::save {
namespace {

// Empires of the save.
std::size_t players(const SaveFile& save) {
    return std::min<std::size_t>(save.player_count, save.players.size());
}

void put_tail(SaveFile& save, std::size_t offset, std::uint8_t value) {
    if (const std::size_t at = offset - kTailOffset; at < save.tail.size()) {
        save.tail[at] = value;
    }
}

// Whether the empire has its bit in the mask at `offset` behind the ship table.
bool bit_of(const SaveFile& save, std::size_t offset, std::uint16_t empire) {
    return empire < detail::tail_empires(save) && ((detail::tail_mask(save, offset) >> empire) & 1) != 0;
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

void to_one_computer(SaveFile& save) {
    set_game_mode(save, GameMode::hotseat);
    for (std::size_t p = 0; p < players(save); ++p) {
        save.players[p].raw[kSeatLineOffset] = 0xFF;
        save.players[p].raw[kSeatLineOffset + 1] = 0xFF;
    }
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

std::vector<std::uint16_t> fallen_people(const SaveFile& save) {
    std::vector<std::uint16_t> out;
    for (std::size_t p = 0; p < players(save); ++p) {
        const auto& raw = save.players[p].raw;
        if (raw[kSeatControlOffset] == kHumanControl && raw[kSeatEliminatedOffset] != 0) {
            out.push_back(static_cast<std::uint16_t>(p));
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
    return bit_of(save, kNewsShownOffset, empire);
}

void set_news_shown(SaveFile& save, std::uint16_t empire) {
    OPENMOO2_LOG_TRACE("save", "empire {}: news shown", empire);
    if (empire < detail::tail_empires(save)) {
        detail::put_tail_mask(save, kNewsShownOffset, detail::tail_mask(save, kNewsShownOffset) | (1U << empire));
    }
}

void clear_news_shown(SaveFile& save) {
    detail::put_tail_mask(save, kNewsShownOffset, 0);
}

bool reports_done(const SaveFile& save, std::uint16_t empire) {
    return bit_of(save, kReportsDoneOffset, empire);
}

std::uint8_t spies_before_orders(std::span<const std::string> journal, std::uint32_t stardate_x10, std::size_t empire,
                                 std::size_t viewer, std::uint8_t now) {
    const std::string today = std::format("{} ", stardate_x10);
    int spies = now;
    for (auto line = journal.rbegin(); line != journal.rend() && line->starts_with(today); ++line) {
        const auto command = sim::parse_command(std::string_view{*line}.substr(today.size()));
        const auto* sent = command ? std::get_if<sim::SendSpies>(&command->order) : nullptr;
        if (sent == nullptr || command->player != empire) {
            continue;
        }
        if (sent->to == viewer) {
            spies -= sent->count;
        } else if (sent->from == viewer) {
            spies += sent->count;
        }
    }
    return static_cast<std::uint8_t>(std::clamp(spies, 0, sim::kMostSpies));
}

bool colonies_list_seen(std::span<const std::string> journal, std::uint32_t stardate_x10) {
    const std::string today = std::format("{} ", stardate_x10);
    for (auto line = journal.rbegin(); line != journal.rend() && line->starts_with(today); ++line) {
        const auto command = sim::parse_command(std::string_view{*line}.substr(today.size()));
        if (command && std::holds_alternative<sim::SeeColoniesList>(command->order)) {
            return true;
        }
    }
    return false;
}

}  // namespace openmoo2::save

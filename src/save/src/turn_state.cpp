// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/save/turn_state.hpp"

#include <algorithm>

#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/research_state.hpp"

namespace openmoo2::save {
namespace {

std::uint8_t tail_u8(const SaveFile& s, std::size_t offset) {
    const std::size_t i = offset - kTailOffset;
    return i < s.tail.size() ? s.tail[i] : std::uint8_t{0};
}
std::uint16_t tail_u16(const SaveFile& s, std::size_t offset) {
    return static_cast<std::uint16_t>(tail_u8(s, offset) | (tail_u8(s, offset + 1) << 8));
}
std::uint32_t tail_u32(const SaveFile& s, std::size_t offset) {
    return static_cast<std::uint32_t>(tail_u16(s, offset)) |
           (static_cast<std::uint32_t>(tail_u16(s, offset + 2)) << 16);
}
std::int16_t tail_s16(const SaveFile& s, std::size_t offset) {
    return static_cast<std::int16_t>(tail_u16(s, offset));
}

}  // namespace

Expected<sim::TurnState, SaveError> to_turn_state(const SaveFile& save, std::string_view name) {
    auto eco = to_economy_state(save, name);
    if (!eco) {
        return Unexpected{eco.error()};
    }
    auto research = to_research_state(save, name);
    if (!research) {
        return Unexpected{research.error()};
    }
    sim::TurnState t;
    t.players = std::move(eco->players);
    t.colonies = std::move(eco->colonies);
    t.planets = std::move(eco->planets);
    t.stars = std::move(eco->stars);
    t.leaders = std::move(eco->leaders);
    t.events = std::move(eco->events);
    t.ships = std::move(eco->ships);
    t.num_players = eco->num_players;
    t.num_colonies = eco->num_colonies;
    t.num_ships = eco->num_ships;
    t.num_stars = save.star_count;
    t.difficulty = eco->difficulty;
    t.galaxy_size = save.header.raw[kGalaxySizeOffset];
    t.game_mode = tail_u8(save, kGameModeOffset);
    t.options = research->options;
    t.stardate = research->options.stardate_x10;
    t.rng = eco->rng;

    t.event_world.opt_events = 1;
    t.event_world.opt_invaders = tail_u8(save, kInvaderOptionOffset);
    t.event_world.mode = tail_u16(save, kCouncilSessionOffset);
    t.event_world.last_event = tail_u32(save, kLastEventOffset);
    t.event_world.delay = tail_u16(save, kEventDelayOffset);

    t.diplomacy.mode = tail_u16(save, kCouncilSessionOffset);
    t.council.session = tail_u16(save, kCouncilSessionOffset);
    t.council.winner = tail_s16(save, kCouncilWinnerOffset);
    t.council.next_turn = tail_s16(save, kCouncilNextOffset);
    for (int p = 0; p < t.num_players; ++p) {
        if (t.players.u8(p, 0x28) == 100) {
            t.council.current = p;
            break;
        }
    }
    return t;
}

}  // namespace openmoo2::save

// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A save turned into the tables of a turn (sim::TurnState), with the values of the tail, and those written back.
#include "openmoo2/save/turn_state.hpp"

#include <algorithm>
#include <format>

#include "openmoo2/core/log.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/research_state.hpp"
#include "tail_values.hpp"

namespace openmoo2::save {
namespace {

// Values behind the ship table by file offset; 0 when the file ends before them.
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
    // Tables and counts from the economy state, then settings from the header and the tail.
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
    t.num_planets = save.planet_count;
    t.difficulty = eco->difficulty;
    t.galaxy_size = save.header.raw[kGalaxySizeOffset];
    t.galaxy_width = tail_u16(save, kGalaxyWidthOffset);
    t.galaxy_height = tail_u16(save, kGalaxyHeightOffset);
    t.map_scale = tail_u16(save, kViewScaleOffset);
    t.game_mode = save.header.raw[kGameModeOffset];
    t.current_player = tail_u16(save, kCurrentPlayerOffset);
    t.options = research->options;
    t.stardate = research->options.stardate_x10;
    t.rng = eco->rng;
    // Follows from the events just read; without it a trip planned outside a turn knew no hyperspace flux (#1431).
    sim::update_flux_state(t);

    // The turn code indexes per-empire tables by the colony's owner: refuse a save whose owner byte is out of range
    // instead of letting the simulation read past those tables.
    for (int c = 0; c < t.num_colonies; ++c) {
        const int owner = t.colonies.i8(c, 0);
        if (owner != -1 && (owner < 0 || owner >= t.num_players)) {
            OPENMOO2_LOG_DEBUG("save", "{}: refused: colony {} has owner {}, the game has {} empires",
                               log::untrusted(name), c, owner, t.num_players);
            return Unexpected{
                SaveError{.code = SaveErrorCode::value_out_of_range,
                          .file = std::string{name},
                          .offset = 0,
                          .message = std::format("{}: colony slot {}: owner {} is neither -1 nor one of the {} empires",
                                                 name, c, static_cast<unsigned>(t.colonies.u8(c, 0)), t.num_players)}};
        }
    }

    // Events, council, history and the invaders' state.
    t.event_world.opt_events = save.header.raw[kEventOptionOffset];
    t.event_world.opt_invaders = save.header.raw[kInvaderOptionOffset];
    t.event_world.mode = tail_u16(save, kCouncilSessionOffset);
    t.event_world.last_event = tail_u32(save, kLastEventOffset);
    t.event_world.delay = tail_u16(save, kEventDelayOffset);

    t.diplomacy.mode = tail_u16(save, kCouncilSessionOffset);
    t.council.session = tail_u16(save, kCouncilSessionOffset);
    // The winner is not in the save; the original's load sets it to "none" (docs/re/council.md section 1).
    t.council.winner = -1;
    t.council.next_turn = tail_s16(save, kCouncilNextOffset);
    t.history_index = tail_u16(save, kHistoryIndexOffset);
    for (std::size_t g = 0; g < t.history_scale.size(); ++g) {
        t.history_scale[g] = tail_u16(save, kHistoryScaleOffset + 2 * g);
    }
    t.invaders.pressure = tail_s16(save, kInvaderStateOffset);
    t.invaders.offense_points = tail_s16(save, kInvaderStateOffset + 2);
    t.invaders.defense_points = tail_s16(save, kInvaderStateOffset + 4);
    for (std::size_t k = 0; k < t.invaders.built.size(); ++k) {
        t.invaders.defense[k] = tail_s16(save, kInvaderDefenseOffset + 2 * k);
        t.invaders.built[k] = tail_s16(save, kInvaderBuiltOffset + 2 * k);
        t.invaders.deployed[k] = tail_s16(save, kInvaderDeployedOffset + 2 * k);
    }
    t.invaders.stopped = tail_u8(save, kInvaderStoppedOffset);
    t.invaders.last_attack = tail_u32(save, kInvaderLastAttackOffset);
    // The turn reports, spy reports and marks.
    t.reports_done = detail::tail_mask(save, kReportsDoneOffset);
    t.spy_reports.resize(
        std::min<std::size_t>(tail_u16(save, kSpyReportCountOffset), sim::spy_report_slots(t.players)));
    for (std::size_t k = 0; k < t.spy_reports.size(); ++k) {
        for (std::size_t b = 0; b < sim::kSpyReportBytes; ++b) {
            t.spy_reports[k][b] = detail::list_byte(save, detail::kSpyReportList, k, b);
        }
    }
    for (std::size_t k = 0; k < detail::tail_empires(save); ++k) {
        t.interesting[k] = detail::tail_entry(save, kInterestingOffset, k);
    }
    for (std::size_t k = 0; k < detail::colonise_done_bytes(save); ++k) {
        t.colonise_done[k] = tail_u8(save, detail::colonise_done_place(k));
    }
    // The meeting asks the current player; a save that names no living human there takes the first human.
    const auto human = [&t](int p) { return t.players.u8(p, 0x28) == 100; };
    if (t.current_player < t.num_players && human(t.current_player) && t.players.u8(t.current_player, 0x24) == 0) {
        t.council.current = t.current_player;
        OPENMOO2_LOG_TRACE("save", "{}: turn state: stardate {}, {} empires, {} colonies, {} ships, current empire {}",
                           log::untrusted(name), t.stardate, t.num_players, t.num_colonies, t.num_ships,
                           t.current_player);
        return t;
    }
    for (int p = 0; p < t.num_players; ++p) {
        if (human(p)) {
            t.council.current = p;
            break;
        }
    }
    OPENMOO2_LOG_TRACE("save", "{}: turn state: stardate {}, {} empires, {} colonies, {} ships, council asks {}",
                       log::untrusted(name), t.stardate, t.num_players, t.num_colonies, t.num_ships, t.council.current);
    return t;
}

std::optional<SaveError> apply_turn_state(SaveFile& save, const sim::TurnState& after, std::string_view name) {
    if (after.stardate < 0 || after.stardate > 0xFFFFFFFFLL) {
        return SaveError{
            .code = SaveErrorCode::value_out_of_range,
            .file = std::string{name},
            .offset = 0x29,
            .message = std::format("{}: at offset 0x29: stardate x 10 {} does not fit 32 bits", name, after.stardate)};
    }
    auto before = to_turn_state(save, name);
    if (!before) {
        return before.error();
    }
    // Work on a copy, and write only what differs from the save.
    // The economy part: tables, counts and the generator.
    sim::EconomyState eco;
    eco.players = after.players;
    eco.colonies = after.colonies;
    eco.planets = after.planets;
    eco.stars = after.stars;
    eco.leaders = after.leaders;
    eco.events = after.events;
    eco.ships = after.ships;
    eco.num_players = after.num_players;
    eco.num_colonies = after.num_colonies;
    eco.num_ships = after.num_ships;
    eco.difficulty = after.difficulty;
    eco.rng = after.rng;
    SaveFile work = save;
    if (auto err = apply_economy_state(work, eco, name)) {
        return err;
    }
    if (after.stardate != before->stardate) {
        const auto v = static_cast<std::uint32_t>(after.stardate);
        work.header.stardate_x10 = static_cast<std::uint16_t>(v & 0xFFFF);
        // The readers take the four bytes from raw; serialisation overwrites the low half with the named field.
        for (std::size_t i = 0; i < 4; ++i) {
            work.header.raw[0x29 + i] = static_cast<std::uint8_t>((v >> (8 * i)) & 0xFF);
        }
    }
    const auto put = [&](std::size_t offset, std::uint32_t value, int bytes) {
        const std::size_t i = offset - kTailOffset;
        if (i + static_cast<std::size_t>(bytes) > work.tail.size()) {
            OPENMOO2_LOG_WARN("save", "{}: the file ends before offset 0x{:X}: {} bytes of the turn are not saved",
                              log::untrusted(name), offset, bytes);
            return;
        }
        for (int b = 0; b < bytes; ++b) {
            work.tail[i + static_cast<std::size_t>(b)] = static_cast<std::uint8_t>((value >> (8 * b)) & 0xFF);
        }
    };
    if (after.event_world.last_event != before->event_world.last_event) {
        put(kLastEventOffset, static_cast<std::uint32_t>(after.event_world.last_event), 4);
    }
    if (after.event_world.delay != before->event_world.delay) {
        put(kEventDelayOffset, static_cast<std::uint32_t>(after.event_world.delay), 2);
    }
    if (after.council.session != before->council.session) {
        put(kCouncilSessionOffset, static_cast<std::uint32_t>(after.council.session), 2);
    }
    if (after.council.next_turn != before->council.next_turn) {
        put(kCouncilNextOffset, static_cast<std::uint32_t>(after.council.next_turn), 2);
    }
    if (after.history_index != before->history_index) {
        put(kHistoryIndexOffset, after.history_index, 2);
    }
    for (std::size_t g = 0; g < after.history_scale.size(); ++g) {
        if (after.history_scale[g] != before->history_scale[g]) {
            put(kHistoryScaleOffset + 2 * g, after.history_scale[g], 2);
        }
    }
    const auto put_s16 = [&put](std::size_t offset, std::int16_t now, std::int16_t then) {
        if (now != then) {
            put(offset, static_cast<std::uint16_t>(now), 2);
        }
    };
    const sim::InvaderState& inv = after.invaders;
    const sim::InvaderState& was = before->invaders;
    put_s16(kInvaderStateOffset, inv.pressure, was.pressure);
    put_s16(kInvaderStateOffset + 2, inv.offense_points, was.offense_points);
    put_s16(kInvaderStateOffset + 4, inv.defense_points, was.defense_points);
    for (std::size_t k = 0; k < inv.built.size(); ++k) {
        put_s16(kInvaderDefenseOffset + 2 * k, inv.defense[k], was.defense[k]);
        put_s16(kInvaderBuiltOffset + 2 * k, inv.built[k], was.built[k]);
        put_s16(kInvaderDeployedOffset + 2 * k, inv.deployed[k], was.deployed[k]);
    }
    if (inv.stopped != was.stopped) {
        put(kInvaderStoppedOffset, inv.stopped, 1);
    }
    if (inv.last_attack != was.last_attack) {
        put(kInvaderLastAttackOffset, inv.last_attack, 4);
    }
    if (after.current_player !=
        before->current_player) {  // the battle step makes the attacking human the current player
        put(kCurrentPlayerOffset, static_cast<std::uint16_t>(after.current_player), 2);
    }
    if (after.reports_done != before->reports_done) {
        detail::put_tail_mask(work, kReportsDoneOffset, after.reports_done);
    }
    if (after.spy_reports != before->spy_reports) {
        put(kSpyReportCountOffset, static_cast<std::uint32_t>(after.spy_reports.size()), 2);
        for (std::size_t k = 0; k < after.spy_reports.size(); ++k) {
            for (std::size_t b = 0; b < sim::kSpyReportBytes; ++b) {
                detail::put_list_byte(work, detail::kSpyReportList, k, b, after.spy_reports[k][b]);
            }
        }
    }
    for (std::size_t k = 0; k < detail::tail_empires(save); ++k) {
        if (after.interesting[k] != before->interesting[k]) {
            detail::put_tail_entry(work, kInterestingOffset, k, after.interesting[k]);
        }
    }
    for (std::size_t k = 0; k < detail::colonise_done_bytes(save); ++k) {
        if (after.colonise_done[k] != before->colonise_done[k]) {
            put(detail::colonise_done_place(k), after.colonise_done[k], 1);
        }
    }
    save = std::move(work);
    OPENMOO2_LOG_TRACE("save", "{}: turn state written back, stardate {} -> {}", log::untrusted(name), before->stardate,
                       after.stardate);
    return std::nullopt;
}

}  // namespace openmoo2::save

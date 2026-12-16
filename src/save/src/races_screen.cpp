// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/save/races_screen.hpp"

#include <algorithm>

#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/espionage.hpp"

namespace openmoo2::save {
namespace {

constexpr std::size_t kMaxEmpires = 8;

std::int16_t s16_at(const Player& p, std::size_t offset) {
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(p.raw[offset]) |
                                     static_cast<std::uint16_t>(p.raw[offset + 1] << 8));
}

}  // namespace

Expected<sim::RacesView, SaveError> to_races_view(const SaveFile& save, sim::PlayerId viewer,
                                                  const sim::EconomyRules& economy, const sim::ResearchRules& research,
                                                  const sim::DiplomacyRules& diplomacy,
                                                  const sim::EspionageRules& espionage, std::string_view name) {
    auto turn = to_turn_state(save, name);
    if (!turn) {
        return Unexpected<SaveError>{turn.error()};
    }
    const std::size_t count = std::min<std::size_t>(save.player_count, std::min(save.players.size(), kMaxEmpires));
    sim::RacesView view;
    view.viewer = viewer;
    if (viewer >= count) {
        return view;
    }
    const Player& me = save.players[viewer];
    view.viewer_race = me.raw[kPlayerRaceOffset];
    view.difficulty = static_cast<std::uint8_t>(turn->difficulty);

    // The list: the met empires in empire order (first pass), then the eliminated ones and, for a viewer that sees
    // everything (the lore skill), every other empire (docs/re/diplomacy-screen.md "Which empires are listed").
    const bool sees_all = me.raw[kPlayerGalacticLoreOffset] != 0;
    view.sees_all = sees_all;
    std::vector<std::size_t> listed;
    for (std::size_t o = 0; o < count; ++o) {
        if (o != viewer && save.players[o].raw[kPlayerEliminatedOffset] == 0 && me.raw[kPlayerContactOffset + o] != 0) {
            listed.push_back(o);
        }
    }
    for (std::size_t o = 0; o < count; ++o) {
        if (o != viewer && (sees_all || save.players[o].raw[kPlayerEliminatedOffset] != 0) &&
            std::ranges::find(listed, o) == listed.end()) {
            listed.push_back(o);
        }
    }
    if (listed.size() > sim::kRacePanels) {
        listed.resize(sim::kRacePanels);
    }
    for (const std::size_t o : listed) {
        const Player& other = save.players[o];
        sim::RaceRow row;
        row.empire = static_cast<std::uint8_t>(o);
        row.race = other.raw[kPlayerRaceOffset];
        row.colour = other.raw[kPlayerColourOffset];
        row.eliminated = other.raw[kPlayerEliminatedOffset] != 0;
        row.contact = me.raw[kPlayerContactOffset + o] != 0;
        row.leader = other.leader;
        row.attitude = static_cast<std::int8_t>(me.raw[kPlayerAttitudeOffset + o]);
        row.treaty = me.raw[kPlayerTreatyOffset + o];
        row.trade = me.raw[kPlayerTradeFlagOffset + o] != 0;
        row.trade_bc = s16_at(me, kPlayerTradeBcOffset + 2 * o);
        row.research = me.raw[kPlayerResearchFlagOffset + o] != 0;
        row.research_rp = s16_at(me, kPlayerResearchRpOffset + 2 * o);
        row.tribute_paid = s16_at(me, kPlayerTributeOffset + 2 * o);
        row.tribute_taken = s16_at(other, kPlayerTributeOffset + 2 * viewer);
        row.spies = me.raw[kPlayerSpiesOffset + o] & 0x3F;
        row.spy_mode = me.raw[kPlayerSpiesOffset + o] >> 6;
        row.ignored = ((me.raw[kPlayerIgnoreMaskOffset] >> o) & 1U) != 0;
        view.rows.push_back(std::move(row));
    }

    // The viewer's spy values (the bottom right line): the espionage port's attack and defence value.
    sim::EspionageState state;
    state.dip.core.players = turn->players;
    state.dip.core.num_players = turn->num_players;
    state.leaders = turn->leaders;
    sim::Espionage esp(state, espionage, diplomacy, research, economy);
    std::int64_t attack = 0;
    std::int64_t defence = 0;
    if (esp.skills_of(static_cast<int>(viewer), attack, defence)) {
        view.spy_attack = static_cast<std::int16_t>(attack);
        view.spy_defence = static_cast<std::int16_t>(defence);
    }
    return view;
}

}  // namespace openmoo2::save

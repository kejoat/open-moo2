// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/save/leaders_screen.hpp"

#include <algorithm>
#include <optional>

#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/sim/leaders.hpp"
#include "openmoo2/sim/player_view.hpp"

namespace openmoo2::save {
namespace {

constexpr int kLeaderRecords = 67;
constexpr int kStatusOffset = 0x39;
constexpr int kEmployerOffset = 0x3A;
constexpr int kKindOffset = 0x23;
constexpr int kTimerOffset = 0x37;
constexpr int kAssignedOffset = 0x35;
constexpr int kCommonSkillsOffset = 0x26;
constexpr int kSpecialSkillsOffset = 0x2A;
constexpr std::uint8_t kBlackHole = 6;
constexpr std::uint8_t kBrownStar = 5;
constexpr std::size_t kStarMarkOffset = 0x14;
constexpr std::size_t kStarVisitedOffset = 0x33;
constexpr std::size_t kEmpires = 8;

std::string record_name(const sim::RecordTable& leaders, int lid) {
    const auto record = leaders.record(lid);
    std::string name;
    for (std::size_t i = 0; i < kLeaderNameLength && i < record.size() && record[i] != 0; ++i) {
        name.push_back(static_cast<char>(record[i]));
    }
    return name;
}

}  // namespace

Expected<sim::LeadersView, SaveError> to_leaders_view(const SaveFile& save, sim::PlayerId viewer,
                                                      const sim::EconomyRules& economy_rules,
                                                      const sim::LeaderRules& leader_rules, std::string_view name) {
    auto state = to_economy_state(save, name);
    if (!state) {
        return Unexpected<SaveError>{state.error()};
    }
    auto block = read_galaxy_block(save, name);
    if (!block) {
        return Unexpected<SaveError>{block.error()};
    }
    const sim::Economy economy(*state, economy_rules);
    sim::LeaderState leader_state;
    leader_state.leaders = state->leaders;
    leader_state.players = state->players;
    leader_state.ships = state->ships;
    leader_state.stars = state->stars;
    const sim::Leaders leader_rules_view(leader_state, leader_rules);
    sim::LeadersView view;
    view.viewer = viewer;
    view.map_scale = block->whole_galaxy_scale;
    const auto& leaders = state->leaders;
    const int me = static_cast<int>(viewer);

    for (int lid = 0; lid < kLeaderRecords; ++lid) {
        const int status = leaders.i8(lid, kStatusOffset);
        if (leaders.i8(lid, kEmployerOffset) != me || (status < 0 && status != 4)) {
            continue;
        }
        const int kind = leaders.u8(lid, kKindOffset);
        if (kind > 1 || view.rows[static_cast<std::size_t>(kind)].size() >= sim::kLeaderPanels) {
            continue;
        }
        sim::LeaderRow row;
        row.record = static_cast<std::uint8_t>(lid);
        row.status = static_cast<std::uint8_t>(status);
        row.timer = static_cast<std::int8_t>(leaders.i8(lid, kTimerOffset));
        row.level = static_cast<std::uint8_t>(economy.officer_level(lid));
        row.cost = leader_rules_view.officer_cost(me, lid);
        row.upkeep = economy.officer_upkeep(me, lid);
        row.name = record_name(leaders, lid);
        if (status == 1) {
            const int at = leaders.i16(lid, kAssignedOffset);
            if (kind == 0 && at >= 0 && static_cast<std::size_t>(at) < save.ships.size()) {
                row.place = save.ships[static_cast<std::size_t>(at)].name;
            } else if (kind == 1 && at >= 0 && static_cast<std::size_t>(at) < save.stars.size()) {
                row.place = save.stars[static_cast<std::size_t>(at)].name;
            }
        }
        // The kind's own skills first, then the common ones, each in table order (docs/re/leaders-screen.md).
        const auto common = leaders.u32(lid, kCommonSkillsOffset);
        const auto special = leaders.u32(lid, kSpecialSkillsOffset);
        const auto add = [&](int wanted_kind, std::uint32_t word) {
            for (std::size_t i = 0; i < sim::kLeaderSkillCount; ++i) {
                const auto& s = leader_rules.skills[i];
                if (s[0] != wanted_kind || (static_cast<std::uint32_t>(s[1]) & word) == 0) {
                    continue;
                }
                const int divisor = std::max(s[3], 1);
                const int steps = (row.level + 1 + divisor - 1) / divisor;
                row.skills.push_back({static_cast<std::uint8_t>(i), steps * s[2] / 10});
            }
        };
        add(kind == 0 ? 1 : 2, special);
        add(0, common);
        view.rows[static_cast<std::size_t>(kind)].push_back(std::move(row));
    }
    for (std::size_t k = 0; k < 2; ++k) {
        for (const auto& row : view.rows[k]) {
            if (row.status == 4) {
                view.offer_waiting[k] = true;
            }
        }
    }

    const std::size_t star_count = std::min<std::size_t>(save.star_count, save.stars.size());
    if (viewer < save.players.size()) {
        const auto& me_raw = save.players[viewer].raw;
        const std::size_t capital = static_cast<std::size_t>(me_raw[kPlayerCapitalOffset]) |
                                    (static_cast<std::size_t>(me_raw[kPlayerCapitalOffset + 1]) << 8);
        if (capital < save.planets.size() && save.planets[capital].star < star_count) {
            view.capital_star = static_cast<std::int16_t>(save.planets[capital].star);
        }
    }
    const bool all_seeing = viewer < save.players.size() && save.players[viewer].raw[kPlayerGalacticLoreOffset] != 0;
    for (std::size_t s = 0; s < star_count; ++s) {
        const Star& star = save.stars[s];
        sim::LeadersStar out;
        out.map.x = star.x;
        out.map.y = star.y;
        out.map.name = star.name;
        out.map.explored = ((star.raw[kStarVisitedOffset] >> viewer) & 1U) != 0 || all_seeing;
        out.map.black_hole = star.color == kBlackHole;
        const std::uint8_t owner = star.raw[kStarMarkOffset];
        const bool has_home = owner < kEmpires && owner < save.players.size();
        if (has_home) {
            out.map.home_colour = static_cast<std::int8_t>(save.players[owner].raw[kPlayerColourOffset]);
        }
        if (star.color == kBlackHole) {
            out.map.marker = 10;
        } else if (star.color == kBrownStar) {
            out.map.marker = 8;
        } else if (has_home) {
            out.map.marker = save.players[owner].raw[kPlayerColourOffset];
        }
        const std::uint8_t lid = star.raw[kStarLeaderOffset + viewer];
        if (lid < kLeaderRecords) {
            out.leader = record_name(leaders, lid);
            out.leader_eta = leaders.i8(lid, kTimerOffset);
        }
        view.stars.push_back(std::move(out));
    }
    if (auto fleets = to_fleets_view(save, viewer, name)) {
        view.fleets = std::move(*fleets);
    }
    // The system displays: every star with a colony of the viewer (the map click picks only those) and the capital's.
    view.has_colony.assign(view.stars.size(), false);
    for (const Colony& colony : save.colonies) {
        if (!colony.used() || colony.owner != viewer || colony.planet >= save.planets.size()) {
            continue;
        }
        const std::size_t star = save.planets[colony.planet].star;
        if (star < view.has_colony.size()) {
            view.has_colony[star] = true;
        }
    }
    std::optional<sim::GalaxyView> galaxy;
    if (auto game = to_game_state(save, name)) {
        galaxy = sim::galaxy_view(*game, viewer);
    }
    for (std::size_t s = 0; s < view.stars.size(); ++s) {
        if (!view.has_colony[s] && static_cast<std::int16_t>(s) != view.capital_star) {
            continue;
        }
        auto system = to_star_system_view(save, static_cast<std::uint16_t>(s), viewer, name);
        if (!system) {
            return Unexpected<SaveError>{system.error()};
        }
        if (galaxy) {
            sim::fill_system_fleets(*system, *galaxy);
        }
        view.systems.push_back(std::move(*system));
    }
    return view;
}

}  // namespace openmoo2::save

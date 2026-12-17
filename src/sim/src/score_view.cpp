// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/sim/score_view.hpp"

#include <algorithm>

namespace openmoo2::sim {
namespace {

constexpr int pLeaderName = 0x01, pRaceName = 0x15, kNameBytes = 20, pRaceId = 0x25, pCheat = 0xE69, pConquered = 0x1F2,
              kEmpires = 8;
constexpr int colOwner = 0, colPop = 0x0A, colJobs = 0x0C, colJobStride = 4, colMaxPop = 16;

std::string text_at(const RecordTable& table, int record, int at) {
    std::string s;
    for (int i = 0; i < kNameBytes - 1; ++i) {
        const int c = table.u8(record, at + i);
        if (c == 0) {
            break;
        }
        s.push_back(static_cast<char>(c));
    }
    return s;
}

}  // namespace

std::vector<std::uint8_t> score_people_icons(const std::array<int, kScoreRaces>& by_race, int people) {
    std::vector<std::uint8_t> icons;
    if (people <= 0) {
        return icons;
    }
    for (int r = 0; r < kScoreRaces; ++r) {
        if (by_race[static_cast<std::size_t>(r)] <= 0) {
            continue;
        }
        int n = (by_race[static_cast<std::size_t>(r)] * 160 / people + 5) / 10;
        // The original keeps the row inside 16 icons, trimming a race's share (but never below one icon).
        if (static_cast<int>(icons.size()) + n > kScoreMaxIcons && n > 1) {
            n = kScoreMaxIcons - static_cast<int>(icons.size());
        }
        for (int i = 0; i < n && static_cast<int>(icons.size()) < kScoreMaxIcons; ++i) {
            icons.push_back(static_cast<std::uint8_t>(r));
        }
    }
    return icons;
}

ScoreView make_score_view(const TurnState& state, const EndgameRules& rules,
                          const std::array<std::uint8_t, 64>& race_costs, int empire) {
    EndgameState es;
    es.players = state.players;
    es.colonies = state.colonies;
    es.planets = state.planets;
    es.stars = state.stars;
    es.leaders = state.leaders;
    es.ships = state.ships;
    es.num_players = state.num_players;
    es.num_colonies = state.num_colonies;
    es.num_ships = state.num_ships;
    es.num_stars = state.num_stars;
    es.current = state.council.current;
    es.galaxy_size = state.galaxy_size;
    es.stardate = state.stardate;
    es.race_costs = race_costs;
    const Endgame g(es, rules);
    ScoreView v;
    v.empire = empire;
    v.parts = g.final_score(empire);
    v.turns = static_cast<int>(state.stardate - rules.start_stardate);
    v.people = v.parts.people;
    v.captured_colonists = es.players.u16(empire, 0x202);
    v.council_part = v.parts.council;
    v.race = es.players.u8(empire, pRaceId);
    v.difficulty = state.difficulty;
    v.cheated = es.players.u8(empire, pCheat) != 0;
    v.leader = text_at(es.players, empire, pLeaderName);
    v.race_name = text_at(es.players, empire, pRaceName);
    std::array<int, kScoreRaces> by_race{};
    for (int c = 0; c < state.num_colonies; ++c) {
        if (es.colonies.i8(c, colOwner) != empire) {
            continue;
        }
        const int pop = std::min<int>(es.colonies.u16(c, colPop), colMaxPop);
        for (int k = 0; k < pop; ++k) {
            const int job = es.colonies.u8(c, colJobs + colJobStride * k) & 0xF;
            if (job < kEmpires) {
                const int race = es.players.u8(job, pRaceId);
                if (race < kScoreRaces) {
                    ++by_race[static_cast<std::size_t>(race)];
                }
            }
        }
    }
    v.people_icons = score_people_icons(by_race, v.people);
    for (int k = 0; k < kEmpires && k < state.num_players; ++k) {
        if (k != empire && es.players.u16(empire, pConquered + 2 * k) != 0) {
            v.eliminated.push_back({k, es.players.u8(k, pRaceId), es.players.u16(empire, pConquered + 2 * k),
                                    text_at(es.players, k, pLeaderName)});
        }
    }
    return v;
}

}  // namespace openmoo2::sim

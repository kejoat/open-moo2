// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The data of the final score screen: parts of the score, the icon rows and the eliminated empires.
#include "openmoo2/sim/score_view.hpp"

#include <algorithm>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/rng.hpp"

namespace openmoo2::sim {
namespace {

constexpr int pLeaderName = 0x01, pRaceName = 0x15, kNameBytes = 20, pRaceId = 0x25, pCheat = 0xE69, pConquered = 0x1F2;
constexpr int colOwner = 0, colPop = 0x0A, colJobs = 0x0C, colJobStride = 4;
constexpr int pWarDeclared = 0x60F, pCaptured = 0x202;
constexpr std::uint32_t kEliminatedWeight = 5, kWarWeight = 2;

// A name field of a record as text.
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

// One entry of the original's list of inhabitants; entries it never fills name the first colony's first one.
struct Inhabitant {
    int colony = 0;
    int pop = 0;
    int race = 0;
    bool shown = false;
};

// How one inhabitant is drawn: empire, job and race.
PopSight sight_of(const RecordTable& players, const RecordTable& colonies, const Inhabitant& who) {
    constexpr int kNibble = 0xF, kJobShift = 7, kJobMask = 3, kEmployed = 0x200, kConquered = 0x400;
    const int bits = colonies.u16(who.colony, colJobs + colJobStride * who.pop);
    PopSight p;
    p.empire = static_cast<std::uint8_t>(bits & kNibble);
    const EmpireLayout& layout = layout_of(players);
    p.kind = p.empire == layout.native()    ? PopKind::native
             : p.empire == layout.android() ? PopKind::android
                                            : PopKind::ordinary;
    p.job = static_cast<std::uint8_t>((bits >> kJobShift) & kJobMask);
    p.employed = (bits & kEmployed) != 0;
    p.conquered = (bits & kConquered) != 0;
    // The two kinds that belong to no empire take the race of the colony's owner.
    const int from = layout.people_of_empire(p.empire) ? p.empire : colonies.i8(who.colony, colOwner);
    p.race = layout.empire(from) ? static_cast<std::uint8_t>(players.u8(from, pRaceId)) : std::uint8_t{0};
    return p;
}

// The people row: the empire's inhabitants in a shuffled list; every icon of a race takes the next one of it.
std::vector<PopSight> people_row(const EndgameState& es, int empire, int people, Rng rng, bool fixed) {
    std::vector<Inhabitant> list;
    std::array<int, kScoreRaces> by_race{};
    for (int c = 0; c < es.num_colonies; ++c) {
        if (es.colonies.i8(c, colOwner) != empire) {
            continue;
        }
        for (int k = 0; k < es.colonies.u8(c, colPop); ++k) {
            const int from = es.colonies.u8(c, colJobs + colJobStride * k) & 0xF;
            const int race = layout_of(es.players).people_of_empire(from) ? es.players.u8(from, pRaceId) : kScoreRaces;
            if (race < kScoreRaces) {
                ++by_race[static_cast<std::size_t>(race)];
                list.push_back({c, k, race});
            }
        }
    }
    if (people <= 0) {
        return {};
    }
    if (!fixed) {
        list.resize(static_cast<std::size_t>(people));
    }
    const auto n = static_cast<std::uint32_t>(list.size());
    for (std::uint32_t i = 0; i < n; ++i) {
        const std::uint32_t a = rng.rnd0(n);
        const std::uint32_t b = rng.rnd0(n);
        std::swap(list[a], list[b]);
    }
    const std::array<int, kScoreRaces> counts = score_icon_counts(by_race, people);
    std::vector<PopSight> row;
    for (int race = 0; race < kScoreRaces; ++race) {
        for (int i = 0; i < counts[static_cast<std::size_t>(race)]; ++i) {
            const auto next = [&] {
                return std::ranges::find_if(list, [&](const Inhabitant& p) { return p.race == race && !p.shown; });
            };
            auto it = next();
            if (it == list.end() && fixed) {
                std::ranges::for_each(list, [&](Inhabitant& p) { p.shown = p.shown && p.race != race; });
                it = next();
            }
            if (it == list.end()) {
                row.push_back(sight_of(es.players, es.colonies, Inhabitant{}));
                continue;
            }
            it->shown = true;
            row.push_back(sight_of(es.players, es.colonies, *it));
        }
    }
    return row;
}

// The colonists row: each icon's race drawn by lot among the other empires, 5 parts for an eliminated one, 2 for one
// this empire declared war on.
// `captured`: how many, as far as the rules can count them.
std::vector<std::uint8_t> captured_row(const EndgameState& es, int empire, int captured, Rng rng, bool fixed) {
    PerEmpire<std::uint32_t> weights{};
    std::uint32_t sum = 0;
    for (int k = 0; k < layout_of(es.players).slots; ++k) {
        std::uint32_t& w = weights[static_cast<std::size_t>(k)];
        if (k != empire && es.players.u8_of(empire, pWarDeclared, k) == 1) {
            w = kWarWeight;
        }
        if (es.players.u16_of(empire, pConquered, k) != 0) {
            w = kEliminatedWeight;
        }
        sum += w;
    }
    const int icons = std::min(kScoreMaxIcons, captured);
    if (sum == 0 || icons <= 0) {
        return {};
    }
    // The original sorts all 16 places of its list, the unused ones (0) too, and shows the first ones.
    std::array<std::uint8_t, kScoreMaxIcons> races{};
    std::vector<std::uint8_t> drawn;
    for (int i = 0; i < icons; ++i) {
        std::uint32_t r = rng.rnd(sum);
        int k = 0;
        while (weights[static_cast<std::size_t>(k)] < r) {
            r -= weights[static_cast<std::size_t>(k)];
            ++k;
        }
        if (k < es.num_players && k != empire) {
            races[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(es.players.u8(k, pRaceId));
            drawn.push_back(races[static_cast<std::size_t>(i)]);
        }
    }
    std::ranges::sort(drawn);
    if (!fixed) {
        std::ranges::sort(races);
        std::copy_n(races.begin(), drawn.size(), drawn.begin());
    }
    return drawn;
}

}  // namespace

// Shares the 16 icons between the races by their part of the people.
std::array<int, kScoreRaces> score_icon_counts(const std::array<int, kScoreRaces>& by_race, int people) {
    std::array<int, kScoreRaces> icons{};
    if (people <= 0) {
        return icons;
    }
    int filled = 0;
    for (std::size_t r = 0; r < icons.size(); ++r) {
        if (by_race[r] <= 0) {
            continue;
        }
        int n = (by_race[r] * 160 / people + 5) / 10;
        // The original keeps the row inside 16 icons, trimming a race's share (but never below one icon).
        if (filled + n > kScoreMaxIcons && n > 1) {
            n = kScoreMaxIcons - filled;
        }
        icons[r] = std::clamp(n, 0, kScoreMaxIcons - filled);
        filled += icons[r];
    }
    return icons;
}

// Builds the whole view from a turn state; the draws use a copy of the generator, the game is not changed.
ScoreView make_score_view(const TurnState& state, const EndgameRules& rules,
                          const std::array<std::uint8_t, 64>& race_costs, int empire, bool fix_icon_rows) {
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
    if (!rules.whole_numbers) {  // the original's words, read as it prints them
        for (int* part : {&v.parts.time, &v.parts.total, &v.parts.score}) {
            *part = static_cast<std::int16_t>(*part);
        }
    }
    v.turns = static_cast<int>(state.stardate - rules.start_stardate);
    v.people = v.parts.people;
    v.captured_colonists = es.players.u16(empire, pCaptured);
    v.council_part = v.parts.council;
    v.race = es.players.u8(empire, pRaceId);
    v.difficulty = state.difficulty;
    v.cheated = es.players.u8(empire, pCheat) != 0;
    v.leader = text_at(es.players, empire, pLeaderName);
    v.race_name = text_at(es.players, empire, pRaceName);
    v.people_icons = people_row(es, empire, v.people, state.rng, fix_icon_rows);
    // The original reads the word with a sign here: from 32,768 on its row is empty.
    v.captured_icons =
        captured_row(es, empire, rules.whole_numbers ? v.captured_colonists : es.players.i16(empire, pCaptured),
                     state.rng, fix_icon_rows);
    for (int k = 0; k < std::min(state.num_players, layout_of(es.players).slots); ++k) {
        if (k != empire && es.players.u16_of(empire, pConquered, k) != 0) {
            v.eliminated.push_back({k, es.players.u8(k, pRaceId), es.players.u16_of(empire, pConquered, k),
                                    text_at(es.players, k, pLeaderName)});
        }
    }
    OPENMOO2_LOG_TRACE("sim", "score view: empire {}: score {} after {} turns, {} empires eliminated by it", empire,
                       v.parts.score, v.turns, v.eliminated.size());
    return v;
}

}  // namespace openmoo2::sim

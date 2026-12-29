// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The record of an empire (empire_record.hpp): what a turn adds to it, and its lines in a save.
#include "openmoo2/sim/empire_record.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <iterator>
#include <string_view>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/map_counts.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {
namespace {

constexpr std::int64_t kFirstStardate = 35000;
// Player record fields (docs/re/economy.md "Empire sums and upkeep").
constexpr int kCommandPoints = 0x3A, kCommandUsed = 0x3C, kPopulation = 0xA6, kIndustry = 0xAA, kResearch = 0xAC,
              kFoodNet = 0xB0, kNetBc = 0xB2;
constexpr int kMet = 0x584;  // + empire
// Colony record fields.
constexpr int kColonyOwner = 0x00, kColonyPlanet = 0x02;
constexpr std::size_t kPlanetsPerLine = 40;

std::int32_t added(std::int32_t number, std::int64_t more) noexcept {
    return static_cast<std::int32_t>(std::clamp<std::int64_t>(number + more, 0, kHighestRecordNumber));
}

// The planets with a colony or an outpost of the empire, rising.
std::vector<std::uint16_t> planets_of(const TurnState& game, int empire) {
    std::vector<std::uint16_t> out;
    const int count = std::min(game.num_colonies, game.colonies.count());
    for (int c = 0; c < count; ++c) {
        const int planet = game.colonies.i16(c, kColonyPlanet);
        if (game.colonies.i8(c, kColonyOwner) == empire && planet >= 0) {
            out.push_back(static_cast<std::uint16_t>(planet));
        }
    }
    std::ranges::sort(out);
    out.erase(std::ranges::unique(out).begin(), out.end());
    return out;
}

WarRow& row_of(EmpireRecord& record, int foe) {
    const auto at = std::ranges::lower_bound(record.wars, foe, {}, &WarRow::foe);
    return at != record.wars.end() && at->foe == foe ? *at : *record.wars.insert(at, WarRow{.foe = foe});
}

// Whom the empire knows as the other side. One it has not met stays unnamed: the record must not tell more than the
// windows of the turn did.
int foe_of(const TurnState& game, int empire, int side) {
    const EmpireLayout& layout = layout_of(game.players);
    if (layout.empire(side)) {
        return side != empire && game.players.u8_of(empire, kMet, side) != 0 ? side : kFoeUnknown;
    }
    if (!layout.special(side)) {
        return kFoeUnknown;
    }
    return layout.is(SpecialOwner::invaders, side) ? kFoeInvaders : kFoeMonsters;
}

// A report of the turn about a battle, a ship or a colony (map_counts.hpp).
struct Report {
    MapCountKind kind = MapCountKind::battle_won;
    int who = -1;
    int whom = -1;
    [[nodiscard]] bool battle() const noexcept {
        return kind == MapCountKind::battle_won || kind == MapCountKind::battle_drawn;
    }
};

std::vector<Report> reports_about(const TurnState& game, int empire) {
    std::vector<Report> out;
    for (const TurnEffect& e : game.effects) {
        if (std::string_view{e.source} == kMapCountEffect && e.v.size() == 4) {
            const Report r{.kind = static_cast<MapCountKind>(e.v[0]),
                           .who = static_cast<int>(e.v[1]),
                           .whom = static_cast<int>(e.v[2])};
            if (r.who == empire || r.whom == empire) {
                out.push_back(r);
            }
        }
    }
    return out;
}

// Adds battles and ships to the wars. Returns how many colonies the empire has taken from others.
int count_wars(EmpireRecord& record, const TurnState& game, int empire) {
    const std::vector<Report> reports = reports_about(game, empire);
    int conquered = 0;
    for (const Report& r : reports) {
        const bool own = r.who == empire;
        const int other = own ? r.whom : r.who;
        if (r.kind == MapCountKind::battle_won) {
            WarRow& row = row_of(record, foe_of(game, empire, other));
            std::int32_t& battles = own ? row.won : row.lost;
            battles = added(battles, 1);
        } else if (r.kind == MapCountKind::battle_drawn) {
            WarRow& row = row_of(record, foe_of(game, empire, other));
            row.drawn = added(row.drawn, 1);
        } else if (r.kind == MapCountKind::ship_lost) {
            // Unarmed ships that were caught without a battle: the window says "an attacker", so no name here.
            const bool told = !own || std::ranges::any_of(reports, [other](const Report& b) {
                return b.battle() && (b.who == other || b.whom == other);
            });
            WarRow& row = row_of(record, told ? foe_of(game, empire, other) : kFoeUnknown);
            std::int32_t& ships = own ? row.ships_lost : row.destroyed;
            ships = added(ships, 1);
        } else if (r.kind == MapCountKind::colony_lost && !own) {
            ++conquered;
        }
    }
    return conquered;
}

// ---- lines ----

// The numbers of a line, each in the range of a record; none when something else stands there.
std::optional<std::vector<std::int32_t>> numbers_in(std::string_view text) {
    std::vector<std::int32_t> out;
    while (!text.empty()) {
        const std::string_view word = text.substr(0, text.find(' '));
        std::int32_t n = 0;
        const auto [stop, error] = std::from_chars(word.data(), word.data() + word.size(), n);
        if (error != std::errc{} || stop != word.data() + word.size() || n < -kHighestRecordNumber ||
            n > kHighestRecordNumber) {
            return std::nullopt;
        }
        out.push_back(n);
        text.remove_prefix(std::min(word.size() + 1, text.size()));
    }
    return out;
}

bool is_foe(int foe) noexcept {
    return (foe >= 0 && foe < kMostEmpires) || foe == kFoeMonsters || foe == kFoeInvaders || foe == kFoeUnknown;
}

// The line of a turn; false = it is none, or not behind the last one.
bool take_turn(EmpireRecord& record, const std::vector<std::int32_t>& n) {
    if (n.size() != kTurnValues + 1 || n[0] < 0 || (!record.turns.empty() && n[0] <= record.turns.back().turn)) {
        return false;
    }
    record.turns.push_back({.turn = n[0],
                            .income = n[1],
                            .production = n[2],
                            .research = n[3],
                            .food = n[4],
                            .population = n[5],
                            .command_used = n[6],
                            .command_points = n[7]});
    return true;
}

// One line of an empire; false = it is none.
bool take_line(EmpireRecord& record, std::string_view line) {
    if (const auto turn = numbers_in(line)) {
        return take_turn(record, *turn);
    }
    const std::string_view word = line.substr(0, line.find(' '));
    const auto n = numbers_in(line.substr(std::min(word.size() + 1, line.size())));
    if (!n || std::ranges::any_of(*n, [](std::int32_t v) { return v < 0; })) {
        return false;
    }
    if (word == "since" && n->size() == 1) {
        record.since = n->at(0);
    } else if (word == "colonies" && n->size() == 3) {
        record.founded = n->at(0);
        record.conquered = n->at(1);
        record.colonies_lost = n->at(2);
    } else if (word == "ships" && n->size() == 2) {
        record.ships_built = n->at(0);
        record.ships_scrapped = n->at(1);
    } else if (word == "war" && n->size() == 6 && is_foe(n->at(0))) {
        row_of(record, n->at(0)) = {.foe = n->at(0),
                                    .won = n->at(1),
                                    .lost = n->at(2),
                                    .drawn = n->at(3),
                                    .destroyed = n->at(4),
                                    .ships_lost = n->at(5)};
    } else if (word == "planets" && std::ranges::all_of(*n, [](std::int32_t p) { return p <= 0xFFFF; })) {
        for (const std::int32_t planet : *n) {
            record.planets.push_back(static_cast<std::uint16_t>(planet));
        }
    } else {
        return false;
    }
    return true;
}

// The oldest turns go when there are too many.
void cut(EmpireRecord& record) {
    if (record.turns.size() > kMostRecordTurns) {
        record.turns.erase(record.turns.begin(), record.turns.end() - static_cast<std::ptrdiff_t>(kMostRecordTurns));
    }
}

}  // namespace

TurnNumbers turn_numbers(const TurnState& game, int empire) {
    const RecordTable& p = game.players;
    return {.turn = static_cast<std::int32_t>(std::max<std::int64_t>(game.stardate - kFirstStardate, 0)),
            .income = p.i16(empire, kNetBc),
            .production = p.i16(empire, kIndustry),
            .research = p.i16(empire, kResearch),
            .food = p.i16(empire, kFoodNet),
            .population = p.i16(empire, kPopulation),
            .command_used = p.i16(empire, kCommandUsed),
            .command_points = p.i16(empire, kCommandPoints)};
}

void begin_record(EmpireRecord& record, const TurnState& game, int empire) {
    if (!record.empty()) {
        return;
    }
    record = {};
    record.turns.push_back(turn_numbers(game, empire));
    record.since = record.turns.front().turn;
    record.planets = planets_of(game, empire);
    OPENMOO2_LOG_DEBUG("sim", "record of empire {} begins at turn {} with {} planets", empire, *record.since,
                       record.planets.size());
}

void note_turn(EmpireRecord& record, const TurnState& game, int empire, int scrapped) {
    if (record.empty()) {
        return;
    }
    const TurnNumbers now = turn_numbers(game, empire);
    std::erase_if(record.turns, [&now](const TurnNumbers& t) { return t.turn >= now.turn; });
    record.turns.push_back(now);
    cut(record);

    const int conquered = count_wars(record, game, empire);
    record.conquered = added(record.conquered, conquered);
    if (!record.planets.empty()) {  // else it is a copy that does not have them (is_planets_line)
        std::vector<std::uint16_t> planets = planets_of(game, empire);
        std::vector<std::uint16_t> fresh;
        std::vector<std::uint16_t> gone;
        std::ranges::set_difference(planets, record.planets, std::back_inserter(fresh));
        std::ranges::set_difference(record.planets, planets, std::back_inserter(gone));
        record.founded = added(record.founded, std::max<std::int64_t>(std::ssize(fresh) - conquered, 0));
        record.colonies_lost = added(record.colonies_lost, std::ssize(gone));
        if (!planets.empty()) {
            record.planets = std::move(planets);
        }
    }

    const auto built = std::ranges::count_if(game.effects, [&game, empire](const TurnEffect& e) {
        return std::string_view{e.source} == "economy" && e.v.size() == 3 &&
               e.v[0] == static_cast<std::int64_t>(EffectKind::ship_completion) && e.v[1] >= 0 &&
               e.v[1] < game.colonies.count() && game.colonies.i8(static_cast<int>(e.v[1]), kColonyOwner) == empire;
    });
    record.ships_built = added(record.ships_built, built);
    record.ships_scrapped = added(record.ships_scrapped, scrapped);
}

std::vector<std::string> record_lines(const EmpireRecords& records) {
    std::vector<std::string> out;
    for (std::size_t e = 0; e < records.size(); ++e) {
        const EmpireRecord& r = records.at(e);
        if (r.empty()) {
            continue;
        }
        out.push_back(std::format("@{}", e));
        out.push_back(std::format("since {}", *r.since));
        for (const TurnNumbers& t : r.turns) {
            out.push_back(std::format("{} {} {} {} {} {} {} {}", t.turn, t.income, t.production, t.research, t.food,
                                      t.population, t.command_used, t.command_points));
        }
        out.push_back(std::format("colonies {} {} {}", r.founded, r.conquered, r.colonies_lost));
        out.push_back(std::format("ships {} {}", r.ships_built, r.ships_scrapped));
        for (const WarRow& w : r.wars) {
            out.push_back(
                std::format("war {} {} {} {} {} {}", w.foe, w.won, w.lost, w.drawn, w.destroyed, w.ships_lost));
        }
        for (std::size_t k = 0; k < r.planets.size(); k += kPlanetsPerLine) {
            std::string line = "planets";
            for (std::size_t i = k; i < std::min(k + kPlanetsPerLine, r.planets.size()); ++i) {
                line += std::format(" {}", r.planets[i]);
            }
            out.push_back(std::move(line));
        }
    }
    return out;
}

EmpireRecords records_from_lines(std::span<const std::string> lines, std::size_t* skipped) {
    EmpireRecords out;
    EmpireRecord* record = nullptr;
    std::size_t odd = 0;
    for (const std::string& line : lines) {
        if (line.starts_with('@')) {
            const auto n = numbers_in(std::string_view{line}.substr(1));
            const bool known = n && n->size() == 1 && n->front() >= 0 && n->front() < kMostEmpires;
            record = known ? &out.at(static_cast<std::size_t>(n->front())) : nullptr;
            odd += known ? std::size_t{0} : std::size_t{1};
        } else if (record == nullptr || !take_line(*record, line)) {
            ++odd;
        }
    }
    for (EmpireRecord& r : out) {
        if (!r.since && !r.turns.empty()) {  // its line was damaged: the record counts from what is there
            r.since = r.turns.front().turn;
        }
        if (r.empty()) {
            r = {};
        }
        cut(r);
        std::ranges::sort(r.planets);
        r.planets.erase(std::ranges::unique(r.planets).begin(), r.planets.end());
    }
    if (skipped != nullptr) {
        *skipped = odd;
    }
    return out;
}

bool is_planets_line(const std::string& line) noexcept {
    return line.starts_with("planets");
}

}  // namespace openmoo2::sim

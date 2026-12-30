// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The record of an empire (empire_record.hpp): what a turn adds to it, and its lines in a save.
#include "openmoo2/sim/empire_record.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <map>
#include <string_view>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/map_counts.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_message.hpp"

namespace openmoo2::sim {
namespace {

constexpr std::int64_t kFirstStardate = 35000;
// Player record fields (docs/re/economy.md "Empire sums and upkeep").
constexpr int kCommandPoints = 0x3A, kCommandUsed = 0x3C, kPopulation = 0xA6, kIndustry = 0xAA, kResearch = 0xAC,
              kFoodNet = 0xB0, kNetBc = 0xB2;
constexpr int kMet = 0x584;  // + empire: in contact now; the turn end breaks it with an empire that has no colony left
constexpr int kEverMet = 0x60F;  // + empire: set for a person at the first meeting, only a new game clears it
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

// The planets the empire had when the turn began: those of now without the ones it has settled by order since.
std::vector<std::uint16_t> planets_before(const TurnState& game, int empire, std::span<const std::uint16_t> settled) {
    std::vector<std::uint16_t> out = planets_of(game, empire);
    std::erase_if(out, [settled](std::uint16_t p) { return std::ranges::find(settled, p) != settled.end(); });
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
        const bool met = game.players.u8_of(empire, kMet, side) != 0 || game.players.u8_of(empire, kEverMet, side) != 0;
        return side != empire && met ? side : kFoeUnknown;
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
    int planet = -1;
    bool fought = true;  // else ships that were caught without a battle
};

std::vector<Report> reports_about(const TurnState& game, int empire) {
    std::vector<Report> out;
    for (const TurnEffect& e : game.effects) {
        if (std::string_view{e.source} == kMapCountEffect && e.v.size() == 6) {
            const Report r{.kind = static_cast<MapCountKind>(e.v[0]),
                           .who = static_cast<int>(e.v[1]),
                           .whom = static_cast<int>(e.v[2]),
                           .planet = static_cast<int>(e.v[4]),
                           .fought = e.v[5] != 0};
            if (r.who == empire || r.whom == empire) {
                out.push_back(r);
            }
        }
    }
    return out;
}

// Adds battles and ships to the wars.
void count_wars(EmpireRecord& record, const TurnState& game, int empire, const std::vector<Report>& reports) {
    for (const Report& r : reports) {
        const bool own = r.who == empire;
        const int foe = foe_of(game, empire, own ? r.whom : r.who);
        if (r.kind == MapCountKind::battle_won) {
            WarRow& row = row_of(record, foe);
            std::int32_t& battles = own ? row.won : row.lost;
            battles = added(battles, 1);
        } else if (r.kind == MapCountKind::battle_drawn) {
            WarRow& row = row_of(record, foe);
            row.drawn = added(row.drawn, 1);
        } else if (r.kind == MapCountKind::ship_lost) {
            // Unarmed ships that were caught without a battle: the window says "an attacker", so no name here.
            WarRow& row = row_of(record, own && !r.fought ? kFoeUnknown : foe);
            std::int32_t& ships = own ? row.ships_lost : row.destroyed;
            ships = added(ships, 1);
        }
    }
}

// Colonies and outposts founded, conquered and lost. A planet can change hands more than once in a turn, so each has a
// sum of its own: held before + conquered + founded = held now + lost.
void count_colonies(EmpireRecord& record, const TurnState& game, int empire, const std::vector<Report>& reports) {
    struct Planet {
        int before = 0, now = 0;
        int conquered = 0, told_lost = 0;  // as the turn has reported it
    };
    std::map<int, Planet> planets;
    int conquered = 0;
    for (const Report& r : reports) {
        if (r.kind == MapCountKind::colony_lost) {
            Planet& p = planets[r.planet];
            (r.who == empire ? p.told_lost : p.conquered) += 1;
            conquered += r.who == empire ? 0 : 1;
        }
    }
    record.conquered = added(record.conquered, conquered);
    if (!record.has_planets) {
        return;
    }
    std::vector<std::uint16_t> held = planets_of(game, empire);
    for (const std::uint16_t p : record.planets) {
        planets[p].before = 1;
    }
    for (const std::uint16_t p : held) {
        planets[p].now = 1;
    }
    for (const auto& [number, p] : planets) {
        if (number >= 0) {
            const int founded = std::max(p.now + p.told_lost - p.before - p.conquered, 0);
            record.founded = added(record.founded, founded);
            record.colonies_lost = added(record.colonies_lost, p.before + p.conquered + founded - p.now);
        }
    }
    record.planets = std::move(held);
}

// Ships the empire's colonies have finished: the messages about it name the builder of that moment, and a refit has its
// mark. After the turn the colony may be somebody else's.
bool is_new_ship(const TurnEffect& e, int empire) {
    constexpr int kNote = 3, kItem = 4, kFirstShipItem = -100;
    const auto told = message_of(e);
    return told && told->first == empire && told->second.kind == static_cast<int>(MessageKind::colony) &&
           told->second.u8(kNote) == static_cast<int>(ColonyNote::produced) &&
           told->second.i16(kItem) <= kFirstShipItem && (told->second.u8(kColonyExtra) & kRefitMark) == 0;
}

// A ship the empire had to give up because it could not pay for it.
bool is_ship_sold_for_debt(const TurnEffect& e, int empire) {
    return std::string_view{e.source} == "deficit" && e.v.size() >= 2 && e.v[0] == empire &&
           e.v[1] == static_cast<std::int64_t>(MessageKind::ship_scrapped);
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
        record.has_planets = true;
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

void begin_record(EmpireRecord& record, const TurnState& game, int empire, std::span<const std::uint16_t> settled) {
    if (!record.empty()) {
        // Turns are missing: an older program has played them. How planets changed hands there nobody knows, so the
        // colonies are counted on from those of now (#2485).
        if (record.has_planets && !record.turns.empty() && record.turns.back().turn < turn_numbers(game, empire).turn) {
            record.planets = planets_before(game, empire, settled);
        }
        return;
    }
    record = {};
    record.turns.push_back(turn_numbers(game, empire));
    record.since = record.turns.front().turn;
    record.planets = planets_before(game, empire, settled);
    record.has_planets = true;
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

    const std::vector<Report> reports = reports_about(game, empire);
    count_wars(record, game, empire, reports);
    count_colonies(record, game, empire, reports);
    const auto counted = [&game, empire](bool (*what)(const TurnEffect&, int)) {
        return std::ranges::count_if(game.effects, [&](const TurnEffect& e) { return what(e, empire); });
    };
    record.ships_built = added(record.ships_built, counted(is_new_ship));
    record.ships_scrapped = added(record.ships_scrapped, scrapped + counted(is_ship_sold_for_debt));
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
        if (r.has_planets && r.planets.empty()) {
            out.emplace_back("planets");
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

// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Single stars, planets, colonies, ships and leaders for the rule script of a mod (script_sights.hpp).
#include "script_sights.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <map>
#include <tuple>
#include <utility>

#include "openmoo2/mods/window.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/leaders.hpp"
#include "openmoo2/sim/mission.hpp"
#include "openmoo2/sim/rule_numbers.hpp"
#include "script_moments.hpp"

namespace openmoo2::mods {
namespace {

using scripting::Function;
using scripting::Value;

// Offsets in the records (docs/re/formats/save.md).
constexpr int kStarX = 0x0F, kStarY = 0x11, kStarSize = 0x13, kStarColour = 0x16, kStarWormhole = 0x29,
              kStarExplored = 0x33, kStarNebula = 0x6F;
constexpr int kPlanetPlaces = 5;  // at a star
constexpr int kPlanetColony = 0, kPlanetStar = 2, kPlanetPlace = 3, kPlanetKind = 4, kPlanetSize = 5,
              kPlanetGravity = 6, kPlanetClimate = 8, kPlanetMinerals = 10, kPlanetSpecial = 0x0F, kKindPlanet = 3;
constexpr int kColonyOwner = 0, kColonyOutpost = 6, kColonyMorale = 7, kColonyPeople = 0x0A, kColonyPeopleWords = 0x0C,
              kColonyFood = 0xE7, kColonyIndustry = 0xE9, kColonyResearch = 0xEB, kColonyIncome = 0xED,
              kColonyQueue = 0x115, kColonyBuildings = 0x136;
constexpr int kShipHull = 0x10, kShipKind = 0x11, kShipShield = 0x12, kShipParsecs = 0x14, kShipComputer = 0x15,
              kShipArmour = 0x16, kShipWeapons = 0x1C, kShipCost = 0x5E, kShipOwner = 0x63, kShipMode = 0x64,
              kShipTrip = 0x65, kShipX = 0x67, kShipY = 0x69, kShipTurns = 0x6D;
constexpr int kDesigns = 0x326, kDesignBytes = 99, kDesignCount = 5, kDesignEnd = 0x5C;  // what makes a design
constexpr int kLeaderKind = 0x23, kLeaderAt = 0x35, kLeaderTimer = 0x37, kLeaderStatus = 0x39, kLeaderEmployer = 0x3A;
constexpr int kTradeBc = 0x5A4, kResearchRp = 0x5C6, kTrade = 0x62F, kResearch = 0x637, kSpies = 0xE57;

constexpr int kModeOrbit = 0, kModeMoving = 1, kModeOrdered = 2;  // the others are no ships of the map
constexpr int kTripBase = 500, kOrderedBase = 1000;               // the star's number in a ship that flies or will
constexpr int kColonyShip = 1, kTransport = 2, kOutpostShip = 4;
constexpr int kNone = 0xFF, kLastBuilding = 48, kMoralePercent = 5, kSpyCount = 0x3F;
constexpr std::uint32_t kEmployed = 0x200;

std::int64_t whole(const Value& value) {
    return std::get<std::int64_t>(value);
}
std::string_view word(const Value& value) {
    return std::get<std::string>(value);
}
Value number(std::int64_t value) {
    return Value{value};
}
Value yes(bool value) {
    return Value{std::int64_t{value ? 1 : 0}};
}

// The place of a word in the list that the last parameter allows: a job.
std::uint32_t job_of(const Value& job) {
    const auto words = scripting::info(Function::workers_at).params.back().choices;
    return static_cast<std::uint32_t>(std::ranges::find(words, word(job)) - words.begin());
}

// The entry of a list that the script counts from 1; null = there is none.
template <class T>
const T* entry(const std::vector<T>& list, const Value& place) {
    const std::int64_t n = whole(place);
    return n >= 1 && static_cast<std::uint64_t>(n) <= list.size() ? &list[static_cast<std::size_t>(n) - 1] : nullptr;
}
template <class T>
Value count(const std::vector<T>& list) {
    return number(static_cast<std::int64_t>(list.size()));
}

// A warship with at least one weapon, at place `at` of a record (a ship, or a design inside an empire's record).
bool armed(const sim::RecordTable& table, int record, int at) {
    constexpr int kPlaces = 8, kBytes = 8;
    for (int w = 0; table.u8(record, at + kShipKind) == 0 && w < kPlaces; ++w) {
        const int weapon = at + kShipWeapons + kBytes * w;
        if (table.u16(record, weapon) != 0 && table.u8(record, weapon + 2) != 0) {
            return true;
        }
    }
    return false;
}

// What a ship and a design have in common.
Value of_design(const sim::RecordTable& table, int record, int at, std::string_view what) {
    return what == "size"       ? number(table.u8(record, at + kShipHull))
           : what == "armed"    ? yes(armed(table, record, at))
           : what == "armour"   ? number(table.u8(record, at + kShipArmour))
           : what == "shield"   ? number(table.u8(record, at + kShipShield))
           : what == "computer" ? number(table.u8(record, at + kShipComputer))
                                : number(table.u16(record, at + kShipCost));
}

int design_at(int place) {
    return kDesigns + kDesignBytes * place;
}

// Whether a ship is of this design. Left out is what changes while it stays the same one: how many of its weapons a
// battle has left (the fourth byte of each), and the parsecs of a better drive, which the turn notes in the design
// alone.
bool same_design(std::span<const std::uint8_t> ship, std::span<const std::uint8_t> design) {
    constexpr std::size_t kFirst = kShipHull, kLast = kDesignEnd, kWeapons = kShipWeapons, kWeaponEnd = kWeapons + 64;
    for (std::size_t at = kFirst; at < kLast && at < ship.size() && at < design.size(); ++at) {
        const bool left = at >= kWeapons && at < kWeaponEnd && (at - kWeapons) % 8 == 3;
        if (ship[at] != design[at] && !left && at != static_cast<std::size_t>(kShipParsecs)) {
            return false;
        }
    }
    return true;
}

}  // namespace

// ---- the lists ----

void Sights::forget() {
    ships_known_ = leaders_known_ = sums_known_ = travellers_known_ = false;
    owners_.clear();
    most_people_.clear();
}

int Sights::colony_on(int planet) const {
    const int colony = planet < 0 ? -1 : game_.planets.i16(planet, kPlanetColony);
    if (colony < 0 || colony >= game_.num_colonies) {
        return -1;
    }
    const int owner = game_.colonies.i8(colony, kColonyOwner);
    return owner >= 0 && owner < game_.num_players ? colony : -1;
}

// Ships stand in the order of their fleets, those of one fleet in the order of the records. First come the fleets in
// orbit by star, those that stay before those that are about to leave, then those on their way by where to and when.
void Sights::need_ships() {
    if (std::exchange(ships_known_, true)) {
        return;
    }
    const sim::EmpireLayout& layout = sim::layout_of(game_.players);
    std::map<std::pair<int, int>, int> star_at;  // where a ship stands that has been ordered to leave
    for (int s = game_.num_stars; s >= 1; --s) {
        star_at[{game_.stars.u16(s - 1, kStarX), game_.stars.u16(s - 1, kStarY)}] = s;
    }
    for (std::size_t side = 0; side < ships_.size(); ++side) {
        ships_.at(side).clear();
        fleets_.at(side).clear();
    }
    const sim::RecordTable& table = game_.ships;
    for (int s = 0; s < std::min(game_.num_ships, table.count()); ++s) {
        const int mode = table.u8(s, kShipMode), owner = table.u8(s, kShipOwner), trip = table.u16(s, kShipTrip);
        const bool empire = layout.empire(owner) && owner < game_.num_players;
        // Above the last monster there is no side: a damaged record, or one without an owner.
        const bool nobody = layout.special(owner) && owner <= layout.code(sim::SpecialOwner::monster_5);
        if (mode > kModeOrdered || (!empire && !nobody)) {
            continue;
        }
        Ship ship{.record = s, .x = table.u16(s, kShipX), .y = table.u16(s, kShipY)};
        if (mode == kModeOrbit) {
            ship.star = is_star(trip + 1) ? trip + 1 : 0;
        } else {
            const int to = trip - (trip >= kOrderedBase ? kOrderedBase : kTripBase) + 1;
            ship.to = is_star(to) ? to : 0;
            ship.turns = ship.to > 0 ? table.u8(s, kShipTurns) : 0;
            const auto here = mode == kModeMoving ? star_at.end() : star_at.find({ship.x, ship.y});
            ship.star = here == star_at.end() ? 0 : here->second;
        }
        ships_.at(empire ? static_cast<std::size_t>(owner) + 1 : 0).push_back(ship);
    }
    const auto fleet_of = [&table](const Ship& s) {
        // At place 0 the monsters and the invaders stand in fleets of their own.
        return std::tuple{
            s.star == 0,          s.star, s.to, s.turns, table.u8(s.record, kShipOwner), s.star == 0 ? s.x : 0,
            s.star == 0 ? s.y : 0};
    };
    for (std::size_t side = 0; side < ships_.size(); ++side) {
        std::vector<Ship>& ships = ships_.at(side);
        std::vector<Fleet>& fleets = fleets_.at(side);
        std::ranges::stable_sort(ships, {}, fleet_of);
        for (std::size_t i = 0; i < ships.size(); ++i) {
            if (i == 0 || fleet_of(ships[i]) != fleet_of(ships[i - 1])) {
                fleets.push_back({.star = ships[i].star, .to = ships[i].to, .turns = ships[i].turns});
            }
            const int kind = table.u8(ships[i].record, kShipKind);
            Fleet& fleet = fleets.back();
            ++fleet.ships;
            fleet.armed += ship_armed(ships[i].record) ? 1 : 0;
            fleet.settlers += kind == kColonyShip || kind == kOutpostShip ? 1 : 0;
            fleet.transports += kind == kTransport ? 1 : 0;
            ships[i].fleet = fleets.size();
        }
    }
}

void Sights::need_star_sums() {
    if (std::exchange(sums_known_, true)) {
        return;
    }
    need_ships();
    const sim::EmpireLayout& layout = sim::layout_of(game_.players);
    sums_.assign(static_cast<std::size_t>(std::max(game_.num_stars, 0)), {});
    for (std::size_t s = 0; s < sums_.size(); ++s) {
        for (int place = 0; place < kPlanetPlaces; ++place) {
            const int colony = colony_on(planet_at(game_, static_cast<int>(s), place));
            sums_[s].colonies += colony >= 0 && game_.colonies.u8(colony, kColonyOutpost) == 0 ? 1 : 0;
        }
    }
    for (std::size_t side = 0; side < ships_.size(); ++side) {
        for (const Ship& ship : ships_.at(side)) {
            if (ship.star == 0) {
                continue;
            }
            StarSum& sum = sums_[static_cast<std::size_t>(ship.star) - 1];
            ++sum.ships.at(side);
            sum.armed += ship_armed(ship.record) ? 1 : 0;
            sum.guarded = sum.guarded || (side == 0 && layout.from_guardian(game_.ships.u8(ship.record, kShipOwner)));
        }
    }
}

// Those of the ships first, then those of the colonies, each in the order of the leaders' own list.
void Sights::need_leaders() {
    if (std::exchange(leaders_known_, true)) {
        return;
    }
    for (std::vector<Leader>& list : leaders_) {
        list.clear();
    }
    sim::LeaderState state{.leaders = game_.leaders, .players = game_.players, .num_players = game_.num_players};
    const sim::Leaders levels(state, rules_.leaders);
    for (const bool governs : {false, true}) {
        for (int l = 0; l < game_.leaders.count(); ++l) {
            const int employer = game_.leaders.i8(l, kLeaderEmployer), status = game_.leaders.u8(l, kLeaderStatus);
            if (employer >= 0 && employer < game_.num_players && status <= 1 &&
                (game_.leaders.u8(l, kLeaderKind) != 0) == governs) {
                leaders_.at(static_cast<std::size_t>(employer) + 1)
                    .push_back({.record = l, .level = levels.officer_level(l), .governs = governs});
            }
        }
    }
}

void Sights::need_travellers() {
    if (std::exchange(travellers_known_, true)) {
        return;
    }
    for (int e = 0; e < game_.num_players; ++e) {
        travellers_.at(static_cast<std::size_t>(e) + 1) = sim::settlers_under_way(game_, e);
    }
}

// Without Tactical Combat a ship has the newest equipment of its owner, whatever was built into it: the game puts it in
// when it fights or is looked at. That equipment stands in the empire's design of its size. The largest size has no
// design that lasts (the sixth place is a scratch place of the game), but the same equipment as the size below it.
// -1 = the ship has its own.
int Sights::newest_design(int ship) const {
    constexpr int kLargest = 5;
    const int owner = game_.ships.u8(ship, kShipOwner), size = game_.ships.u8(ship, kShipHull);
    const bool empire = sim::layout_of(game_.players).empire(owner) && owner < game_.num_players;
    return game_.options.tactical_combat_off != 0 && empire && size <= kLargest ? std::min(size, kDesignCount - 1) : -1;
}

bool Sights::ship_armed(int ship) const {
    const int kept = newest_design(ship);
    return armed(game_.ships, ship, 0) || (kept >= 0 && game_.ships.u8(ship, kShipKind) == 0 &&
                                           armed(game_.players, game_.ships.u8(ship, kShipOwner), design_at(kept)));
}

// ---- the answers ----

Value Sights::star(int star_number, std::string_view what) {
    if (!is_star(star_number)) {
        return {};
    }
    const int s = star_number - 1;
    const auto at = static_cast<std::size_t>(s);
    const sim::RecordTable& stars = game_.stars;
    if (what == "owner") {
        if (owners_.empty()) {
            owners_ = sim::star_owners(game_);
        }
        return number(owners_.at(at) + 1);
    }
    if (what == "wormhole") {
        const int other = stars.u8(s, kStarWormhole);
        return number(other != kNone && is_star(other + 1) ? other + 1 : 0);
    }
    if (what == "colonies" || what == "armed" || what == "guarded") {
        need_star_sums();
        const StarSum& sum = sums_.at(at);
        return what == "colonies" ? number(sum.colonies) : what == "armed" ? number(sum.armed) : yes(sum.guarded);
    }
    return what == "colour" ? number(stars.u8(s, kStarColour))
           : what == "size" ? number(stars.u8(s, kStarSize))
           : what == "x"    ? number(stars.u16(s, kStarX))
           : what == "y"    ? number(stars.u16(s, kStarY))
                            : yes(stars.u8(s, kStarNebula) != 0);
}

// Asteroids and gas giants have neither a climate nor minerals, a size or a gravity.
Value Sights::planet(int record, std::string_view what) const {
    if (record < 0) {
        return {};
    }
    const sim::RecordTable& planets = game_.planets;
    if (what == "kind") {
        return number(planets.u8(record, kPlanetKind));
    }
    if (what == "owner" || what == "outpost") {
        const int colony = colony_on(record);
        return what == "owner" ? number(colony < 0 ? 0 : game_.colonies.i8(colony, kColonyOwner) + 1)
                               : yes(colony >= 0 && game_.colonies.u8(colony, kColonyOutpost) != 0);
    }
    if (planets.u8(record, kPlanetKind) != kKindPlanet) {
        return {};
    }
    return number(planets.u8(record, what == "climate"    ? kPlanetClimate
                                     : what == "minerals" ? kPlanetMinerals
                                     : what == "size"     ? kPlanetSize
                                                          : kPlanetGravity));
}

Value Sights::special(int record) const {
    if (record < 0) {
        return {};
    }
    // In the order of scripting::kPlanetFinds, which ends with what is none of these.
    constexpr std::array<int, scripting::kPlanetFinds.size() - 1> kCodes{0, 4, 5, 10, 6, 7, 11};
    const auto at = std::ranges::find(kCodes, game_.planets.u8(record, kPlanetSpecial)) - kCodes.begin();
    return Value{std::string{scripting::kPlanetFinds.at(static_cast<std::size_t>(at))}};
}

Value Sights::of_colony(Function question, int planet, std::span<const Value> args) {
    const int colony = colony_on(planet);
    const sim::RecordTable& colonies = game_.colonies;
    const bool lives = colony >= 0 && colonies.u8(colony, kColonyOutpost) == 0;
    if (question == Function::building_at) {
        const std::int64_t building = whole(args[2]);
        return Value{lives && building <= kLastBuilding &&
                     colonies.u8(colony, kColonyBuildings + static_cast<int>(building)) != 0};
    }
    if (!lives) {
        return {};
    }
    if (question == Function::item_at) {
        // Counted without the gaps, as the lists of a window are.
        std::int64_t place = whole(args[2]);
        for (int i = 0; i < sim::kQueueSlots; ++i) {
            const auto code = static_cast<std::int16_t>(colonies.i16(colony, kColonyQueue + 2 * i));
            if (code != sim::kQueueEmpty && --place == 0) {
                return number(item_number(code));
            }
        }
        return {};
    }
    const int people = std::min<int>(colonies.u8(colony, kColonyPeople), sim::kMostPeople);
    if (question == Function::workers_at || question == Function::people_of) {
        const std::uint32_t job = job_of(args.back());
        const bool all = question == Function::workers_at;
        const int race = all ? 0 : static_cast<int>(whole(args[2]));
        const sim::EmpireLayout& layout = sim::layout_of(game_.players);
        std::int64_t n = 0;
        for (int k = 0; k < people; ++k) {
            const std::uint32_t person = colonies.u32(colony, kColonyPeopleWords + 4 * k);
            const int kind = sim::EmpireLayout::kind_of(person);
            const bool of_race = race > 0 ? kind == race - 1 : !layout.people_of_empire(kind);
            n += (person & kEmployed) != 0 && ((person >> 7U) & 3U) == job && (all || of_race) ? 1 : 0;
        }
        return number(n);
    }
    const std::string_view what = word(args[2]);
    if (what == "most_population") {
        if (most_people_.empty()) {
            most_people_ = sim::most_people(game_, rules_);
        }
        return number(most_people_.at(static_cast<std::size_t>(planet)));
    }
    return what == "population"   ? number(colonies.u8(colony, kColonyPeople))
           : what == "production" ? number(colonies.i16(colony, kColonyIndustry))
           : what == "food"       ? number(colonies.i16(colony, kColonyFood))
           : what == "research"   ? number(colonies.i16(colony, kColonyResearch))
           : what == "income"     ? number(colonies.i16(colony, kColonyIncome))
                                  : number(std::int64_t{colonies.i8(colony, kColonyMorale)} * kMoralePercent);
}

Value Sights::fleet(const Fleet* f, std::string_view what) const {
    return f == nullptr         ? Value{}
           : what == "star"     ? number(f->star)
           : what == "ships"    ? number(f->ships)
           : what == "armed"    ? number(f->armed)
           : what == "settlers" ? number(f->settlers)
           : what == "to"       ? number(f->to)
           : what == "turns"    ? number(f->turns)
                                : number(f->transports);
}

Value Sights::ship(const Ship* s, int empire, std::string_view what) const {
    if (s == nullptr) {
        return {};
    }
    const sim::RecordTable& ships = game_.ships;
    if (what == "design") {
        if (const int kept = newest_design(s->record); kept >= 0) {
            const bool is_one = ships.u8(s->record, kShipKind) == 0 && ships.u8(s->record, kShipHull) == kept;
            return number(is_one ? kept + 1 : 0);
        }
        const auto his = game_.players.record(empire - 1);
        for (int d = 0; empire > 0 && !his.empty() && d < kDesignCount; ++d) {
            if (same_design(ships.record(s->record),
                            his.subspan(static_cast<std::size_t>(design_at(d)), kDesignBytes))) {
                return number(d + 1);
            }
        }
        return number(0);
    }
    if (what == "armed") {
        return yes(ship_armed(s->record));
    }
    if (const int kept = newest_design(s->record);
        kept >= 0 && (what == "armour" || what == "shield" || what == "computer")) {
        return of_design(game_.players, game_.ships.u8(s->record, kShipOwner), design_at(kept), what);
    }
    return what == "star"    ? number(s->star)
           : what == "to"    ? number(s->to)
           : what == "turns" ? number(s->turns)
           : what == "fleet" ? number(static_cast<std::int64_t>(s->fleet))
           : what == "kind"  ? number(ships.u8(s->record, kShipKind))
                             : of_design(ships, s->record, 0, what);
}

Value Sights::leader(const Leader* l, int empire, std::string_view what) {
    if (l == nullptr || what == "level" || what == "governs") {
        return l == nullptr ? Value{} : what == "level" ? number(l->level) : yes(l->governs);
    }
    const int at = game_.leaders.i16(l->record, kLeaderAt);
    if (what == "turns") {
        // Signed, as the game reads it: below 0 he is there.
        return number(at < 0 ? 0 : std::max(game_.leaders.i8(l->record, kLeaderTimer), 0));
    }
    if (l->governs) {
        return number(what == "star" && at >= 0 && is_star(at + 1) ? at + 1 : 0);
    }
    need_ships();
    const std::vector<Ship>& ships = ships_.at(static_cast<std::size_t>(empire));
    const auto his = at < 0 ? ships.end() : std::ranges::find(ships, at, &Ship::record);
    return number(his == ships.end() ? 0 : what == "star" ? his->star : (his - ships.begin()) + 1);
}

Value Sights::traveller(const sim::SettlerGroup* g, std::string_view what) const {
    return g == nullptr       ? Value{}
           : what == "people" ? number(g->count)
           : what == "turns"  ? number(g->turns)
           : what == "star"   ? number(game_.planets.u8(g->planet, kPlanetStar) + 1)
                              : number(game_.planets.u8(g->planet, kPlanetPlace) + 1);
}

Value Sights::between(int who, int whom, std::string_view what) const {
    const sim::RecordTable& players = game_.players;
    const int me = who - 1, other = whom - 1;
    if (what == "spies") {
        return number(players.u8_of(me, kSpies, other) & kSpyCount);
    }
    const bool trade = what == "trade";
    const bool signed_it = who != whom && players.u8_of(me, trade ? kTrade : kResearch, other) != 0;
    return number(signed_it ? players.i16_of(me, trade ? kTradeBc : kResearchRp, other) : 0);
}

Expected<Value, std::string> Sights::ask(Function question, std::span<const Value> args) {
    const auto place = [&args](std::size_t i) { return static_cast<int>(whole(args[i])); };
    // Every number of an empire among the arguments is asked for first; where 0 is allowed it means "of none".
    const std::span<const scripting::Param> params = scripting::info(question).params;
    for (std::size_t i = 0; i < params.size(); ++i) {
        const bool empire =
            params[i].kind == scripting::Kind::empire || params[i].name == "who" || params[i].name == "race";
        if (empire && whole(args[i]) > game_.num_players) {
            return Unexpected{std::format("there is no empire {}: the game has {}", whole(args[i]), game_.num_players)};
        }
    }
    const auto side = [&] { return static_cast<std::size_t>(place(0)); };
    switch (question) {
        case Function::every_star:
            return number(game_.num_stars);
        case Function::any_star:
            return star(place(0), word(args[1]));
        case Function::explored_by:
            return Value{is_star(place(1)) && game_.stars.mask_has(place(1) - 1, kStarExplored, place(0) - 1)};
        case Function::ships_in_orbit:
            need_star_sums();
            return number(is_star(place(1)) ? sums_.at(static_cast<std::size_t>(place(1)) - 1).ships.at(side()) : 0);
        case Function::planet:
            return planet(planet_at(game_, place(0) - 1, place(1) - 1), word(args[2]));
        case Function::special:
            return special(planet_at(game_, place(0) - 1, place(1) - 1));
        case Function::colony_at:
        case Function::workers_at:
        case Function::people_of:
        case Function::building_at:
        case Function::item_at:
            return of_colony(question, planet_at(game_, place(0) - 1, place(1) - 1), args);
        case Function::empire_fleets:
            need_ships();
            return count(fleets_.at(side()));
        case Function::empire_fleet:
            need_ships();
            return fleet(entry(fleets_.at(side()), args[1]), word(args[2]));
        case Function::empire_ships:
            need_ships();
            return count(ships_.at(side()));
        case Function::empire_ship:
            need_ships();
            return ship(entry(ships_.at(side()), args[1]), place(0), word(args[2]));
        case Function::design:
            return of_design(game_.players, place(0) - 1, design_at(place(1) - 1), word(args[2]));
        case Function::empire_leaders:
            need_leaders();
            return count(leaders_.at(side()));
        case Function::empire_leader:
            need_leaders();
            return leader(entry(leaders_.at(side()), args[1]), place(0), word(args[2]));
        case Function::leader_serves: {
            const int l = place(1);
            return Value{l < game_.leaders.count() && game_.leaders.i8(l, kLeaderEmployer) == place(0) - 1 &&
                         game_.leaders.u8(l, kLeaderStatus) <= 1};
        }
        case Function::between:
            return between(place(0), place(1), word(args[2]));
        case Function::travellers:
            need_travellers();
            return count(travellers_.at(side()));
        case Function::traveller:
            need_travellers();
            return traveller(entry(travellers_.at(side()), args[1]), word(args[2]));
        default:
            return Unexpected{std::string{"this is no question about a single thing"}};
    }
}

}  // namespace openmoo2::mods

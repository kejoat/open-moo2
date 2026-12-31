// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What the orders of this turn have changed at once, for the others as it was before (before_orders.hpp).
#include "openmoo2/save/before_orders.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <set>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

#include "codec.hpp"
#include "openmoo2/core/log.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/sim/colony_orders.hpp"
#include "openmoo2/sim/colony_view.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::save {
namespace {

constexpr std::uint8_t kLastMapMode = 2;  // ship modes 0..2 are on the map: orbit, transit, move ordered
constexpr std::size_t kOfficer = 0x74;    // s16 of a ship record, -1 = none
constexpr std::size_t kShipTripTurnsLeft = 0x6D;
constexpr int kOfficers = 67;

bool on_the_map(const SaveFile& save, std::size_t slot) {
    return slot < save.ships.size() && save.ships[slot].mode <= kLastMapMode;
}

// The bytes of `hex`; nothing when it is not a ship record.
std::optional<std::array<std::uint8_t, kShipSize>> record_of(std::string_view hex) {
    std::array<std::uint8_t, kShipSize> out{};
    if (hex.size() != 2 * out.size()) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < out.size(); ++i) {
        const char* at = hex.data() + 2 * i;
        if (const auto [end, bad] = std::from_chars(at, at + 2, out[i], 16); bad != std::errc{} || end != at + 2) {
            return std::nullopt;
        }
    }
    return out;
}

// Whether the ship can stand on the map of this game: it is an empire's, and its star or goal exists (one more for the
// place behind the last star).
bool fits(const SaveFile& save, const Ship& ship) {
    constexpr int kTripBase = 500, kOrderBase = 1000;
    if (ship.owner >= save.player_count || ship.mode > kLastMapMode) {
        return false;
    }
    const int base = ship.mode == 0 ? 0 : ship.mode == 1 ? kTripBase : kOrderBase;
    const int star = int{ship.star_or_trip} - base;
    return star >= 0 && star < int{save.star_count} + (ship.mode == 0 ? 0 : 1);
}

// Buildings that tell on more than their colony: the two gates of a star, the one that slows foreign ships near it, and
// the shields that make a radiated planet barren.
constexpr unsigned kGateFirstBuilding = 3, kGateSecondBuilding = 14, kZoneBuilding = 45;
constexpr std::uint64_t kShieldBuildings =
    (std::uint64_t{1} << 23) | (std::uint64_t{1} << 24) | (std::uint64_t{1} << 28);
constexpr std::size_t kStarZoneMask = 0x39;
// The bases that give orders to ships under way near their star, once their owner has one of two technologies; each
// has a mask of its own there (sim::ship_takes_orders).
constexpr std::uint64_t kBaseBuildings = (std::uint64_t{1} << 8) | (std::uint64_t{1} << 40) | (std::uint64_t{1} << 41);
struct BaseReach {
    std::size_t technology = 0;  // its state in the player record
    std::size_t mask = 0;        // of the star
};
constexpr std::array<BaseReach, 2> kBaseReach{{{0x1CB, 0x3B}, {0x1C7, 0x3C}}};
constexpr std::uint8_t kKnownTechnology = 3;
constexpr std::uint8_t kRadiated = 1, kBarren = 2;

constexpr std::size_t kMostPeople = 42;  // places of a colony's list
constexpr unsigned kRaceBits = 0xF;      // of an inhabitant's word

std::uint32_t word_of(const Colony& colony, std::size_t place) {
    const std::size_t at = kColonyPopOffset + 4 * place;
    std::uint32_t out = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        out |= std::uint32_t{colony.raw[at + i]} << (8 * i);
    }
    return out;
}

// What others can see of a colony or have worked out from it.
ColonyBefore sight_of(const SaveFile& save, std::size_t slot) {
    const Colony& colony = save.colonies[slot];
    ColonyBefore out{.slot = static_cast<std::uint16_t>(slot)};
    const std::size_t people = std::min<std::size_t>(colony.raw[kColonyPopulationOffset], kMostPeople);
    for (std::size_t k = 0; k < people; ++k) {
        out.people.push_back(word_of(colony, k));
    }
    for (std::size_t id = 0; id < sim::kBuildingFlagCount; ++id) {
        out.buildings |= std::uint64_t{colony.raw[kColonyBuildingFlagsOffset + id] != 0 ? 1U : 0U} << id;
    }
    return out;
}

// The races in the list; their jobs are nobody else's business and nobody sees them.
unsigned races_in(const ColonyBefore& c) {
    unsigned out = 0;
    for (const std::uint32_t word : c.people) {
        out |= 1U << (word & kRaceBits);
    }
    return out;
}

// Puts the people and the buildings of a note into the record of the colony.
void put_back(Colony& colony, const ColonyBefore& was) {
    Bytes record = detail::encode_record(colony);
    record[kColonyPopulationOffset] = static_cast<std::uint8_t>(was.people.size());
    for (std::size_t k = 0; k < was.people.size(); ++k) {
        for (std::size_t i = 0; i < 4; ++i) {
            record[kColonyPopOffset + 4 * k + i] = static_cast<std::uint8_t>((was.people[k] >> (8 * i)) & 0xFF);
        }
    }
    for (std::size_t id = 0; id < sim::kBuildingFlagCount; ++id) {
        std::uint8_t& flag = record[kColonyBuildingFlagsOffset + id];
        const bool stood = ((was.buildings >> id) & 1U) != 0;
        flag = !stood ? std::uint8_t{0} : flag != 0 ? flag : std::uint8_t{1};
    }
    std::uint8_t& type = record[kColonyPlanetTypeOffset];
    if ((was.buildings & kShieldBuildings) != 0 && type == kRadiated) {
        type = kBarren;
    }
    detail::decode_record(record, colony);
}

// Sets the owner's bit in a mask of the star of a colony.
void mark_star(SaveFile& save, std::size_t colony, std::size_t offset) {
    const std::size_t planet = save.colonies[colony].planet;
    if (planet >= save.planets.size() || save.planets[planet].star >= save.stars.size()) {
        return;
    }
    auto& raw = save.stars[save.planets[planet].star].raw;
    sim::set_empire_mask(raw, offset, sim::empire_mask(raw, offset) | (1 << save.colonies[colony].owner));
}

// Calls `mark(star, mask, empire)` for every mask that the bases sold in this turn had set.
template <class Mark>
void each_sold_reach(const SaveFile& save, Mark mark) {
    for (const ColonyBefore& c : save.before_orders.colonies) {
        if ((c.buildings & kBaseBuildings) == 0 || c.slot >= save.colonies.size()) {
            continue;
        }
        const Colony& colony = save.colonies[c.slot];
        if (colony.planet >= save.planets.size() || colony.owner >= save.players.size() ||
            save.planets[colony.planet].star >= save.stars.size()) {
            continue;
        }
        for (const BaseReach& reach : kBaseReach) {
            if (save.players[colony.owner].raw[reach.technology] == kKnownTechnology) {
                mark(std::size_t{save.planets[colony.planet].star}, reach.mask, int{colony.owner});
            }
        }
    }
}

// The next number of a line and the blank behind it; nothing when there is none.
std::optional<std::uint64_t> take_number(std::string_view& rest, std::uint64_t most) {
    std::uint64_t value = 0;
    const auto [end, bad] = std::from_chars(rest.data(), rest.data() + rest.size(), value);
    if (bad != std::errc{} || value > most) {
        return std::nullopt;
    }
    rest.remove_prefix(static_cast<std::size_t>(end - rest.data()));
    if (rest.starts_with(' ')) {
        rest.remove_prefix(1);
    }
    return value;
}

// One line behind its date and its word; false when it does not fit the game.
bool read_ship(SaveFile& save, std::string_view rest) {
    const auto slot = take_number(rest, 0xFFFF);
    const auto record = slot ? record_of(rest) : std::nullopt;
    if (!record || *slot >= save.ships.size() || on_the_map(save, *slot) || gone_ship(save, *slot) != nullptr) {
        return false;
    }
    Ship ship;
    detail::decode_record(*record, ship);
    if (!fits(save, ship)) {
        return false;
    }
    const int officer = static_cast<std::int16_t>(ship.raw[kOfficer] | (ship.raw[kOfficer + 1] << 8));
    if (officer < -1 || officer >= kOfficers) {
        ship.raw[kOfficer] = ship.raw[kOfficer + 1] = 0xFF;
    }
    save.before_orders.ships.push_back({.slot = static_cast<std::uint16_t>(*slot), .record = std::move(ship)});
    return true;
}
// The game writes one note for the others and one for each empire whose own order it was; `seen` has those that were
// read, so another one of the same kind is refused.
using TurnsSeen = std::set<std::pair<std::uint64_t, std::uint64_t>>;
bool read_turns(SaveFile& save, std::string_view rest, TurnsSeen& seen) {
    const auto slot = take_number(rest, 0xFFFF);
    const auto empire = slot ? take_number(rest, 0xFF) : std::nullopt;
    const auto turns = empire ? take_number(rest, 0xFF) : std::nullopt;
    const auto others = turns ? take_number(rest, 1) : std::nullopt;
    if (!others || !rest.empty() || *slot >= save.ships.size() || *empire >= save.player_count) {
        return false;
    }
    // Of two lines about one ship and one empire, or about one ship and the others, the first counts, as for ships and
    // colonies.
    constexpr std::uint64_t kForOthers = 0x100;  // no number of an empire
    if (!seen.emplace(*slot, *others != 0 ? kForOthers : *empire).second) {
        return false;
    }
    save.before_orders.turns.push_back({.slot = static_cast<std::uint16_t>(*slot),
                                        .empire = static_cast<std::uint8_t>(*empire),
                                        .turns = static_cast<std::uint8_t>(*turns),
                                        .others = *others != 0});
    return true;
}
bool may_note(const SaveFile& save, std::uint64_t slot) {
    return slot < save.colonies.size() && save.colonies[slot].used() && colony_before(save, slot) == nullptr;
}
bool read_people(SaveFile& save, std::string_view rest) {
    const auto slot = take_number(rest, 0xFFFF);
    const auto buildings = slot ? take_number(rest, (std::uint64_t{1} << sim::kBuildingFlagCount) - 1) : std::nullopt;
    if (!buildings || !may_note(save, *slot)) {
        return false;
    }
    const int kinds = sim::layout_for_slots(save.players.size()).people_kinds();
    ColonyBefore out{.slot = static_cast<std::uint16_t>(*slot), .buildings = *buildings};
    while (!rest.empty()) {
        const auto word = take_number(rest, 0xFFFFFFFFU);
        if (!word || out.people.size() == kMostPeople ||
            sim::EmpireLayout::kind_of(static_cast<std::uint32_t>(*word)) >= kinds) {
            return false;
        }
        out.people.push_back(static_cast<std::uint32_t>(*word));
    }
    save.before_orders.colonies.push_back(std::move(out));
    return true;
}
// The line of the first version (batch 151): only the number of people and the bases. The rest is taken from the colony
// as it is now; whoever left counts as one like the first.
bool read_colony(SaveFile& save, std::string_view rest) {
    const auto slot = take_number(rest, 0xFFFF);
    const auto population = slot ? take_number(rest, kMostPeople) : std::nullopt;
    const auto bases = population ? take_number(rest, 0x7F) : std::nullopt;
    if (!bases || !rest.empty() || !may_note(save, *slot)) {
        return false;
    }
    ColonyBefore out = sight_of(save, *slot);
    out.people.resize(*population, out.people.empty() ? 0U : out.people.front());
    for (std::size_t n = 0; n < sim::kSpecialBuildingOrder.size(); ++n) {
        const std::uint64_t bit = std::uint64_t{1} << sim::kSpecialBuildingOrder[n];
        out.buildings = ((*bases >> n) & 1U) != 0 ? out.buildings | bit : out.buildings & ~bit;
    }
    save.before_orders.colonies.push_back(std::move(out));
    return true;
}

// Whether the owner of the fleet with this ship has changed the speed of one of its ships in this turn, flying or gone.
bool speed_changed(const SaveFile& save, std::size_t slot) {
    const Ship& ship = shown_ship(save, slot);
    return std::ranges::any_of(save.before_orders.turns, [&](const HeldTurns& h) {
        if (!h.others || h.slot >= save.ships.size()) {
            return false;
        }
        const Ship& other = shown_ship(save, h.slot);
        return other.owner == ship.owner && other.star_or_trip == ship.star_or_trip && other.x == ship.x &&
               other.y == ship.y;
    });
}

// What `seller` reads from now on of the turns of a ship.
void note_for_seller(SaveFile& next, std::size_t slot, sim::PlayerId seller, std::uint8_t turns) {
    auto& held = next.before_orders.turns;
    std::erase_if(held, [&](const HeldTurns& h) { return h.slot == slot && !h.others && h.empire == seller; });
    held.push_back({.slot = static_cast<std::uint16_t>(slot),
                    .empire = static_cast<std::uint8_t>(seller),
                    .turns = turns,
                    .others = false});
}

// The sale of a building that slows ships: those that are gone for their owner alone still fly for the seller, so they
// get faster like the others. The game has no such ships any more; they are put back into a copy and counted there.
void count_gone_ships(SaveFile& next, const sim::TurnState& state, const sim::TurnRules& rules, sim::PlayerId seller) {
    const auto flies = [&](const GoneShip& g) {
        return g.record.owner != seller && (g.record.mode == 1 || g.record.mode == 2) && g.slot < state.ships.count() &&
               gone_ship(next, g.slot) != nullptr;
    };
    if (std::ranges::none_of(next.before_orders.ships, flies)) {
        return;
    }
    const auto shown = std::make_unique<sim::TurnState>(state);
    show_gone_ships(next, shown->ships, seller);
    for (const GoneShip& g : next.before_orders.ships) {
        if (flies(g)) {
            shown->num_ships = std::max(shown->num_ships, int{g.slot} + 1);
        }
    }
    sim::count_turns_of_others(*shown, rules, seller);
    for (const GoneShip& g : next.before_orders.ships) {
        if (!flies(g)) {
            continue;
        }
        const auto turns = static_cast<std::uint8_t>(shown->ships.u8(g.slot, static_cast<int>(kShipTripTurnsLeft)));
        if (turns != g.record.trip_turns_left && !speed_changed(next, g.slot)) {
            note_for_seller(next, g.slot, seller, turns);
        }
    }
}

}  // namespace

void note_before_orders(SaveFile& next, const SaveFile& before, const sim::Command& command) {
    if (std::holds_alternative<sim::LeaveGame>(command.order) ||  // everybody sees at once that the empire is gone
        std::holds_alternative<sim::ColoniseShip>(command.order) ||
        std::holds_alternative<sim::SettleStar>(command.order) ||
        std::holds_alternative<sim::FoundByShip>(command.order)) {
        return;
    }
    for (std::size_t slot = 0; slot < before.ships.size() && slot < next.ships.size(); ++slot) {
        if (before.ships[slot].owner != command.player || !on_the_map(before, slot) || on_the_map(next, slot)) {
            continue;
        }
        std::erase_if(next.before_orders.ships, [slot](const GoneShip& g) { return g.slot == slot; });
        next.before_orders.ships.push_back({.slot = static_cast<std::uint16_t>(slot), .record = before.ships[slot]});
        OPENMOO2_LOG_DEBUG("save", "ship {} of empire {} is gone for its owner alone until the turn runs", slot,
                           command.player);
    }
    for (std::size_t slot = 0; slot < before.colonies.size() && slot < next.colonies.size(); ++slot) {
        if (before.colonies[slot].owner != command.player || next.colonies[slot].owner != command.player ||
            colony_before(next, slot) != nullptr) {
            continue;  // what the turn began with is noted already
        }
        ColonyBefore was = sight_of(before, slot);
        const ColonyBefore now = sight_of(next, slot);
        if (was.people.size() != now.people.size() || races_in(was) != races_in(now) ||
            was.buildings != now.buildings) {
            next.before_orders.colonies.push_back(std::move(was));
        }
    }
}

void hold_back_orders(SaveFile& next, const SaveFile& before, const sim::Command& command, const sim::TurnState& state,
                      const sim::TurnRules& rules) {
    auto& held = next.before_orders.turns;
    const std::size_t ships = std::min(next.ships.size(), before.ships.size());
    for (std::size_t i = 0; i < ships; ++i) {
        const Ship& was = before.ships[i];
        const Ship& now = next.ships[i];
        if (gone_ship(next, i) != nullptr) {
            continue;  // the others still see it fly, with the turns they have read so far
        }
        if (was.star_or_trip != now.star_or_trip || was.mode != now.mode || was.owner != now.owner) {
            std::erase_if(held, [i](const HeldTurns& h) { return h.slot == i; });  // another trip: nothing old counts
        } else if (now.owner == command.player && (now.mode == 1 || now.mode == 2) &&
                   now.trip_turns_left != was.trip_turns_left &&
                   std::ranges::none_of(held, [i](const HeldTurns& h) { return h.slot == i && h.others; })) {
            // Only an officer who makes the flight faster or no longer does changes this without a new trip.
            held.push_back({.slot = static_cast<std::uint16_t>(i),
                            .empire = static_cast<std::uint8_t>(command.player),
                            .turns = was.trip_turns_left,
                            .others = true});
        }
    }
    for (const ColonyBefore& c : next.before_orders.colonies) {
        if (((c.buildings >> kZoneBuilding) & 1U) == 0 || c.slot >= next.colonies.size() ||
            c.slot >= before.colonies.size()) {
            continue;
        }
        const Colony& colony = next.colonies[c.slot];
        const std::size_t flag = kColonyBuildingFlagsOffset + kZoneBuilding;
        if (colony.raw[flag] != 0 || before.colonies[c.slot].owner != colony.owner ||
            colony.planet >= next.planets.size()) {
            continue;
        }
        const std::size_t star = next.planets[colony.planet].star;
        if (star >= next.stars.size() || star >= before.stars.size() ||
            !sim::empire_mask_has(before.stars[star].raw, kStarZoneMask, colony.owner)) {
            continue;
        }
        mark_star(next, c.slot, kStarZoneMask);  // also when a later order has rebuilt the star's masks
        if (before.colonies[c.slot].raw[flag] == 0) {
            continue;  // not this order's sale
        }
        for (std::size_t i = 0; i < ships; ++i) {
            Ship& ship = next.ships[i];
            if (ship.owner == command.player || ship.trip_turns_left == before.ships[i].trip_turns_left) {
                continue;
            }
            const std::uint8_t now = ship.trip_turns_left;
            ship.trip_turns_left = before.ships[i].trip_turns_left;
            ship.raw[kShipTripTurnsLeft] = before.ships[i].raw[kShipTripTurnsLeft];
            // Its owner has changed its speed in this turn: the new count would tell the seller, so he keeps the old.
            if (!speed_changed(next, i)) {
                note_for_seller(next, i, command.player, now);
            }
        }
        count_gone_ships(next, state, rules, command.player);
        OPENMOO2_LOG_DEBUG("save", "colony {}: the sold building slows the others' ships until the turn runs", c.slot);
    }
}

std::uint8_t shown_turns(const SaveFile& save, std::size_t slot, int viewer) {
    std::uint8_t out = shown_ship(save, slot).trip_turns_left;
    for (const HeldTurns& h : save.before_orders.turns) {
        if (h.slot != slot) {
            continue;
        }
        if (!h.others && viewer == h.empire) {
            return h.turns;  // what his own order brought counts before what is kept from him
        }
        if (h.others && viewer != h.empire) {
            out = h.turns;
        }
    }
    return out;
}

const SaveFile& with_held_turns(const SaveFile& save, int viewer, std::optional<SaveFile>& copy) {
    // Every note is looked at once: a save of somebody else may have very many. Which one counts is as in
    // shown_turns(): the first of his own order, else the last one that was kept from him.
    std::vector<const HeldTurns*> counts(save.before_orders.turns.empty() ? 0 : save.ships.size(), nullptr);
    for (const HeldTurns& h : save.before_orders.turns) {
        if (h.slot < counts.size() && h.others == (viewer != h.empire) &&
            (counts[h.slot] == nullptr || counts[h.slot]->others)) {
            counts[h.slot] = &h;
        }
    }
    for (std::size_t slot = 0; slot < counts.size(); ++slot) {
        if (counts[slot] == nullptr || counts[slot]->turns == shown_ship(save, slot).trip_turns_left) {
            continue;
        }
        if (!copy) {
            copy = save;
        }
        const auto put = [turns = counts[slot]->turns](Ship& ship) {
            ship.trip_turns_left = turns;
            ship.raw[kShipTripTurnsLeft] = turns;
        };
        if (gone_ship(save, slot) == nullptr) {
            put(copy->ships[slot]);
            continue;
        }
        for (GoneShip& g : copy->before_orders.ships) {  // the slot is free or has a new ship in work
            if (g.slot == slot) {
                put(g.record);
            }
        }
    }
    return copy ? *copy : save;
}

std::uint8_t shown_planet_type(const SaveFile& save, std::size_t slot, sim::PlayerId viewer,
                               const sim::ViewOptions& options) {
    const Colony& colony = save.colonies.at(slot);
    const ColonyBefore* was =
        options.orders_of_others_hidden && colony.owner != viewer ? colony_before(save, slot) : nullptr;
    const std::uint8_t type = colony.raw[kColonyPlanetTypeOffset];
    return was != nullptr && (was->buildings & kShieldBuildings) != 0 && type == kRadiated ? kBarren : type;
}

std::vector<std::string> before_orders_lines(const SaveFile& save) {
    std::vector<std::string> out;
    const std::uint32_t today = full_stardate(save);
    for (const GoneShip& g : save.before_orders.ships) {
        if (gone_ship(save, g.slot) == nullptr) {
            continue;
        }
        std::string line = std::format("{} ship {} ", today, g.slot);
        for (const std::uint8_t byte : detail::encode_record(g.record)) {
            line += std::format("{:02x}", byte);
        }
        out.push_back(std::move(line));
    }
    for (const ColonyBefore& c : save.before_orders.colonies) {
        std::string line = std::format("{} people {} {}", today, c.slot, c.buildings);
        for (const std::uint32_t word : c.people) {
            line += std::format(" {}", word);
        }
        out.push_back(std::move(line));
    }
    for (const HeldTurns& h : save.before_orders.turns) {
        out.push_back(std::format("{} turns {} {} {} {}", today, h.slot, h.empire, h.turns, h.others ? 1 : 0));
    }
    // More than a section of a save holds: the game stays savable, and the last notes are left out.
    std::size_t bytes = 0;
    const auto over = std::ranges::find_if(out, [&bytes](const std::string& line) {
        bytes += line.size() + 1;
        return bytes > kRemakeMaxTextSection;
    });
    if (over != out.end()) {
        OPENMOO2_LOG_WARN("save", "{} of {} notes about the orders of this turn do not fit the save", out.end() - over,
                          out.size());
        out.erase(over, out.end());
    }
    return out;
}

void read_before_orders(SaveFile& save, const std::vector<std::string>& lines, bool tell) {
    save.before_orders = {};
    const std::string today = std::format("{} ", full_stardate(save));
    TurnsSeen turns_seen;
    for (const std::string& line : lines) {
        if (!line.starts_with(today)) {
            continue;  // of an earlier turn
        }
        const std::string_view rest = std::string_view{line}.substr(today.size());
        constexpr std::string_view kShip = "ship ", kPeople = "people ", kColony = "colony ", kTurns = "turns ";
        const bool fitted = rest.starts_with(kShip)     ? read_ship(save, rest.substr(kShip.size()))
                            : rest.starts_with(kPeople) ? read_people(save, rest.substr(kPeople.size()))
                            : rest.starts_with(kColony) ? read_colony(save, rest.substr(kColony.size()))
                            : rest.starts_with(kTurns)  ? read_turns(save, rest.substr(kTurns.size()), turns_seen)
                                                        : false;
        if (!fitted && tell) {
            OPENMOO2_LOG_WARN("save", "a line about the orders of this turn does not fit the game and is left out: {}",
                              log::untrusted(rest.substr(0, 40)));
        }
    }
}

const GoneShip* gone_ship(const SaveFile& save, std::size_t slot) {
    if (save.before_orders.ships.empty() || slot >= save.ships.size() || on_the_map(save, slot)) {
        return nullptr;
    }
    const auto found =
        std::ranges::find_if(save.before_orders.ships, [slot](const GoneShip& g) { return g.slot == slot; });
    return found != save.before_orders.ships.end() ? &*found : nullptr;
}

bool counts_on_map(const SaveFile& save, std::size_t slot) {
    return on_the_map(save, slot) || gone_ship(save, slot) != nullptr;
}

const Ship& shown_ship(const SaveFile& save, std::size_t slot) {
    const GoneShip* gone = gone_ship(save, slot);
    return gone != nullptr ? gone->record : save.ships.at(slot);
}

void show_gone_ships(const SaveFile& save, sim::RecordTable& ships, int viewer) {
    for (const GoneShip& g : save.before_orders.ships) {
        if (gone_ship(save, g.slot) == nullptr || g.slot >= ships.count() || g.record.owner == viewer) {
            continue;
        }
        const Bytes record = detail::encode_record(g.record);
        for (std::size_t i = 0; i < record.size(); ++i) {
            ships.w8(g.slot, static_cast<int>(i), record[i]);
        }
    }
}

void show_sold_bases(const SaveFile& save, sim::RecordTable& stars) {
    each_sold_reach(save, [&stars](std::size_t star, std::size_t mask, int empire) {
        if (star < static_cast<std::size_t>(stars.count())) {
            stars.add_to_mask(static_cast<int>(star), static_cast<int>(mask), 1 << empire);
        }
    });
}

const ColonyBefore* colony_before(const SaveFile& save, std::size_t slot) {
    const auto& notes = save.before_orders.colonies;
    const auto found = std::ranges::find_if(notes, [slot](const ColonyBefore& c) { return c.slot == slot; });
    return found != notes.end() ? &*found : nullptr;
}

std::uint8_t shown_population(const SaveFile& save, std::size_t slot, sim::PlayerId viewer,
                              const sim::ViewOptions& options) {
    const Colony& colony = save.colonies.at(slot);
    const ColonyBefore* was =
        options.orders_of_others_hidden && colony.owner != viewer ? colony_before(save, slot) : nullptr;
    return was != nullptr ? static_cast<std::uint8_t>(was->people.size()) : colony.raw[kColonyPopulationOffset];
}

Expected<sim::EconomyState, SaveError> to_economy_state_for(const SaveFile& save, sim::PlayerId viewer,
                                                            const sim::ViewOptions& options, std::string_view name) {
    auto state = to_economy_state(save, name);
    if (!state || !options.orders_of_others_hidden) {
        return state;
    }
    for (const ColonyBefore& c : save.before_orders.colonies) {
        if (c.slot >= save.colonies.size() || c.slot >= state->colonies.count() ||
            save.colonies[c.slot].owner == viewer) {
            continue;
        }
        Colony shown = save.colonies[c.slot];
        put_back(shown, c);
        const Bytes record = detail::encode_record(shown);
        for (std::size_t i = 0; i < record.size(); ++i) {
            state->colonies.w8(c.slot, static_cast<int>(i), record[i]);
        }
    }
    return state;
}

SaveFile as_seen_by(SaveFile save, int viewer) {
    {
        std::optional<SaveFile> with;
        if (&with_held_turns(save, viewer, with) != &save) {
            save = std::move(*with);
        }
    }
    std::vector<GoneShip> ships;
    for (const GoneShip& g : save.before_orders.ships) {
        if (gone_ship(save, g.slot) != nullptr && g.record.owner != viewer) {
            ships.push_back(g);
        }
    }
    for (GoneShip& g : ships) {
        save.ships[g.slot] = std::move(g.record);
    }
    for (const ColonyBefore& c : save.before_orders.colonies) {
        if (c.slot < save.colonies.size() && save.colonies[c.slot].owner != viewer) {
            put_back(save.colonies[c.slot], c);
            if (((c.buildings >> kGateFirstBuilding) & 1U) != 0) {
                mark_star(save, c.slot, kStarGateFirstOffset);
            }
            if (((c.buildings >> kGateSecondBuilding) & 1U) != 0) {
                mark_star(save, c.slot, kStarGateSecondOffset);
            }
        }
    }
    each_sold_reach(save, [&save, viewer](std::size_t star, std::size_t mask, int empire) {
        if (empire != viewer) {
            auto& raw = save.stars[star].raw;
            sim::set_empire_mask(raw, mask, sim::empire_mask(raw, mask) | (1 << empire));
        }
    });
    save.before_orders = {};
    return save;
}

}  // namespace openmoo2::save

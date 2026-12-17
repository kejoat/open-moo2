// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Player commands (docs/design/commands.md): validation and application of the colony production orders as the 1.31
// build screen and BUY do them (docs/re/build-queue.md). The economy and the AI port lend their checks: the colony
// recalculation of the screens (Ai::colony_calculation), the build check (Ai::can_build) and the cost to buy
// (Economy::cost_to_buy).
#include "openmoo2/sim/commands.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

#include "economy_internal.hpp"
#include "movement_internal.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/movement.hpp"
#include "openmoo2/sim/research.hpp"

namespace openmoo2::sim {
using namespace econ;

namespace {

constexpr int kEliminated = 0x24;  // player byte: out of the game
constexpr int kStarBlockade = 0x2A;
constexpr int kShipMode = 0x64;
constexpr int kShipDestination = 0x65;
constexpr int kShipOfficer = 0x74;
constexpr int kShipModeFree = 5;
constexpr int kPlanetKind = 4;
constexpr int kPlanetKindPlanet = 3;
constexpr int kStarOrbits = 0x4A;  // five s16 planet numbers, -1 empty

// The economy shell borrows the turn state's tables (no copy) for the scope of one command; the generator travels
// with them although no command draws.
class EconomyLoan {
public:
    explicit EconomyLoan(TurnState& ts) : ts_(ts) {
        EconomyState& st = ts.economy_shell;
        swap_all(st);
        st.num_colonies = ts.num_colonies;
        st.num_players = ts.num_players;
        st.num_ships = ts.num_ships;
        st.difficulty = ts.difficulty;
        std::swap(st.rng, ts.rng);
    }
    EconomyLoan(const EconomyLoan&) = delete;
    EconomyLoan& operator=(const EconomyLoan&) = delete;
    ~EconomyLoan() {
        EconomyState& st = ts_.economy_shell;
        std::swap(st.rng, ts_.rng);
        swap_all(st);
        st.effects.clear();
        st.notes.clear();
    }

private:
    void swap_all(EconomyState& st) {
        std::swap(st.colonies, ts_.colonies);
        std::swap(st.planets, ts_.planets);
        std::swap(st.stars, ts_.stars);
        std::swap(st.leaders, ts_.leaders);
        std::swap(st.players, ts_.players);
        std::swap(st.events, ts_.events);
        std::swap(st.ships, ts_.ships);
    }
    TurnState& ts_;
};

CommandResult refuse(CommandRefusal why, std::string message, std::int32_t bc = 0) {
    return {.refusal = why, .message = std::move(message), .bc = bc, .production = 0};
}

bool is_building(int q) {
    return q >= 1 && q <= 0x30;
}
bool is_queued_ship(int q) {
    return q <= -100;
}
bool is_new_ship(int q) {
    return (q <= -50 && q >= -99) || q == -11 || q == -12 || q == -13 || q == -16 || q == -17;
}
bool is_special_item(int q) {  // special pops (-4..-6), spy (-7), freighters (-15): repeatable, need the build check
    return (q >= -7 && q <= -4) || q == kQueueFreighters;
}

// Common checks of every colony order: the empire exists and plays, the colony is its own and not an outpost.
CommandResult check_colony(const EconomyState& st, PlayerId player, int c) {
    if (static_cast<int>(player) >= st.num_players || st.players.u8(player, kEliminated) != 0) {
        return refuse(CommandRefusal::unknown_player,
                      std::format("empire {} is not in the game ({} empires)", player, st.num_players));
    }
    if (c >= st.num_colonies || st.colonies.u8(c, cOwner) == 0xFF) {
        return refuse(CommandRefusal::unknown_colony,
                      std::format("colony slot {} holds no colony (high-water mark {})", c, st.num_colonies));
    }
    if (st.colonies.i8(c, cOwner) != static_cast<int>(player)) {
        return refuse(CommandRefusal::not_owner, std::format("colony {} belongs to empire {}, not to empire {}", c,
                                                             st.colonies.i8(c, cOwner), player));
    }
    if (st.colonies.u8(c, cInactive) != 0) {
        return refuse(CommandRefusal::outpost, std::format("colony {} is an outpost and has no production", c));
    }
    return {};
}

// Planets of the colony's star that building 11 could settle: kind "planet" without a colony, or with an outpost
// (the build screen offers building 11 while fewer are queued).
int free_planets_at_star(const EconomyState& st, int c) {
    const int star = st.planets.u8(st.colonies.i16(c, cPlanet), 2);
    int n = 0;
    for (int k = 0; k < 5; ++k) {
        const int planet = st.stars.i16(star, kStarOrbits + 2 * k);
        if (planet == -1) {
            continue;
        }
        const int col = st.planets.i16(planet, 0);
        if ((col == -1 || st.colonies.u8(col, cInactive) != 0) &&
            st.planets.u8(planet, kPlanetKind) == kPlanetKindPlanet) {
            ++n;
        }
    }
    return n;
}

std::array<std::int16_t, kQueueSlots> current_queue(const EconomyState& st, int c) {
    std::array<std::int16_t, kQueueSlots> q{};
    for (int k = 0; k < kQueueSlots; ++k) {
        q[static_cast<std::size_t>(k)] = static_cast<std::int16_t>(st.colonies.i16(c, cQueue0 + 2 * k));
    }
    return q;
}

// Every item of the new queue must be one the build screen could have put there (docs/re/build-queue.md "Rules").
CommandResult check_items(const EconomyState& st, const Ai& ai, int c, const std::vector<std::int16_t>& items,
                          const std::array<std::int16_t, kQueueSlots>& old_queue) {
    const auto was_queued = [&](int q) { return std::ranges::find(old_queue, q) != old_queue.end(); };
    const auto available = [&](int q) { return was_queued(q) || ai.can_build(c, q) == 1; };
    int colony_bases = 0;
    for (std::size_t k = 0; k < items.size(); ++k) {
        const int q = items[k];
        const auto count = std::ranges::count(items, items[k]);
        if (q == kQueueRepeat) {
            const int before = k == 0 ? kQueueEmpty : items[k - 1];
            if (k == 0 || before == kQueueRepeat || before == kQueueHousing || before == kQueueTradeGoods) {
                return refuse(CommandRefusal::misplaced_repeat,
                              std::format("colony {}: a repeat marker in slot {} after item {}", c, k, before));
            }
        } else if (q == kQueueTradeGoods || q == kQueueHousing) {
            if (count > 1) {
                return refuse(CommandRefusal::duplicate_item, std::format("colony {}: item {} twice", c, q));
            }
        } else if (is_building(q)) {
            if (q != kColonyBaseBuilding && count > 1) {
                return refuse(CommandRefusal::duplicate_item, std::format("colony {}: building {} twice", c, q));
            }
            if (!available(q)) {
                return refuse(CommandRefusal::item_not_available,
                              std::format("colony {} cannot build building {} now", c, q));
            }
            colony_bases += q == kColonyBaseBuilding ? 1 : 0;
        } else if (is_special_item(q)) {
            if (!available(q)) {
                return refuse(CommandRefusal::item_not_available,
                              std::format("colony {} cannot build item {} now", c, q));
            }
        } else if (is_queued_ship(q)) {
            if (!was_queued(q) || count > 1) {
                return refuse(CommandRefusal::ship_not_queued,
                              std::format("colony {}: ship code {} (ship slot {}) is not under construction in its "
                                          "queue",
                                          c, q, -(q + 100)));
            }
        } else if (is_new_ship(q)) {
            return refuse(CommandRefusal::unsupported,
                          std::format("colony {}: new ships in the queue (item {}) are not modelled yet", c, q));
        } else {
            return refuse(CommandRefusal::bad_item, std::format("colony {}: {} is not a queue item", c, q));
        }
    }
    const int free = free_planets_at_star(st, c);
    if (colony_bases > free) {
        return refuse(CommandRefusal::duplicate_item,
                      std::format("colony {}: building 11 queued {} times for {} free planets at the star", c,
                                  colony_bases, free));
    }
    return {};
}

CommandResult set_build_queue(EconomyState& st, const TurnRules& rules, PlayerId player, const SetBuildQueue& order) {
    const int c = order.colony;
    if (CommandResult r = check_colony(st, player, c); !r.ok()) {
        return r;
    }
    const auto old_queue = current_queue(st, c);
    // The build screen closes gaps after every change; the committed queue never has one.
    std::vector<std::int16_t> items;
    for (const std::int16_t q : order.items) {
        if (q != kQueueEmpty) {
            items.push_back(q);
        }
    }
    if (st.colonies.u16(c, cCarry) != 0 && (items.empty() || items.front() != old_queue.front())) {
        return refuse(
            CommandRefusal::bought_item_locked,
            std::format("colony {}: the first item {} was bought this turn and must stay first", c, old_queue.front()));
    }
    std::vector<int> released;  // ships under construction that the new queue drops
    for (const std::int16_t q : old_queue) {
        if (is_queued_ship(q) && std::ranges::find(items, q) == items.end()) {
            released.push_back(-(q + 100));
        }
    }
    for (const int ship : released) {
        if (st.ships.i16(ship, kShipOfficer) != -1) {
            return refuse(CommandRefusal::unsupported,
                          std::format("colony {}: dropping ship {} under construction with officer {} assigned is "
                                      "not modelled yet",
                                      c, ship, st.ships.i16(ship, kShipOfficer)));
        }
    }
    Ai ai(st, rules.economy, rules.ai);
    if (CommandResult r = check_items(st, ai, c, items, old_queue); !r.ok()) {
        return r;
    }
    // The build screen's commit: dropped ships are released, the seven slots and the flag written, then the colony and
    // its empire recalculated.
    for (const int ship : released) {
        st.ships.w8(ship, kShipMode, kShipModeFree);
        st.ships.w16(ship, kShipDestination, 0xFFFF);
    }
    for (int k = 0; k < kQueueSlots; ++k) {
        const std::size_t i = static_cast<std::size_t>(k);
        st.colonies.w16(c, cQueue0 + 2 * k, i < items.size() ? items[i] : kQueueEmpty);
    }
    st.colonies.w8(c, cAutobuild, order.autobuild ? 1 : 0);
    ai.colony_calculation(c);
    return {.refusal = CommandRefusal::none,
            .message = std::format("colony {}: queue set ({} items, automatic build {})", c, items.size(),
                                   order.autobuild ? "on" : "off"),
            .bc = 0,
            .production = 0};
}

CommandResult buy_production(EconomyState& st, const TurnRules& rules, PlayerId player, const BuyProduction& order) {
    const int c = order.colony;
    if (CommandResult r = check_colony(st, player, c); !r.ok()) {
        return r;
    }
    if (st.colonies.u16(c, cCarry) != 0) {
        return refuse(CommandRefusal::already_bought, std::format("colony {}: already bought this turn ({} production)",
                                                                  c, st.colonies.u16(c, cCarry)));
    }
    const int star = st.planets.u8(st.colonies.i16(c, cPlanet), 2);
    if (((st.stars.u8(star, kStarBlockade) >> player) & 1) != 0) {
        return refuse(CommandRefusal::blockaded, std::format("colony {}: star {} is blockaded", c, star));
    }
    Economy economy(st, rules.economy);
    const int q = st.colonies.i16(c, cQueue0);
    const int to_buy = q == kQueueTradeGoods || q == kQueueHousing ? 0 : economy.cost_to_buy(c);
    if (to_buy <= 0) {
        return refuse(CommandRefusal::not_buyable, std::format("colony {}: item {} cannot be bought", c, q));
    }
    const auto treasury = static_cast<std::int32_t>(st.players.u32(player, pTreasury));
    if (to_buy > treasury) {
        return refuse(
            CommandRefusal::cannot_afford,
            std::format("colony {}: buying item {} costs {} BC, the treasury holds {}", c, q, to_buy, treasury),
            to_buy - treasury);
    }
    const int cost = s16(economy.item_cost(c, q));
    const int bought = s16(cost - st.colonies.i16(c, cProgress));
    st.players.w32(player, pTreasury, static_cast<std::int64_t>(treasury) - to_buy);
    st.colonies.w16(c, cCarry, bought);
    Ai(st, rules.economy, rules.ai).colony_calculation(c);
    return {.refusal = CommandRefusal::none,
            .message = std::format("colony {}: bought {} production of item {} for {} BC", c, bought, q, to_buy),
            .bc = to_buy,
            .production = bought};
}

// ---- colony jobs (docs/re/colony-jobs.md) ----

constexpr std::uint32_t kPopEmployed = 0x200;
constexpr std::uint32_t kPopConquered = 0x400;
constexpr int kPopKindRequiredFarmer = 9;  // kinds 8 / 9: required colonists (docs/re/economy.md "Pop entries")
constexpr int kPopKindRequiredFixed = 8;

int pop_job(std::uint32_t pop) {
    return static_cast<int>((pop >> 7) & 3U);
}
int pop_state(std::uint32_t pop) {  // the original's three classes: 3 = kind 9, 4 = kind 8, 2 = every other
    const std::uint32_t kind = pop & 0xFU;
    return kind == kPopKindRequiredFarmer ? 3 : kind == kPopKindRequiredFixed ? 4 : 2;
}
// Same job, class, race nibble and origin (the employed bit does not count): the colonists a click picks up together.
bool pops_identical(std::uint32_t a, std::uint32_t b) {
    return pop_job(a) == pop_job(b) && pop_state(a) == pop_state(b) && (a & 0xFU) == (b & 0xFU) &&
           (a & kPopConquered) == (b & kPopConquered);
}

CommandResult move_colonists(EconomyState& st, const TurnRules& rules, PlayerId player, const MoveColonists& o) {
    if (CommandResult r = check_colony(st, player, o.colony); !r.ok()) {
        return r;
    }
    const int c = o.colony;
    const int count = st.colonies.u8(c, cPops);
    if (o.job > 2) {
        return refuse(CommandRefusal::bad_pop, std::format("colony {}: job {} is not 0 (farmers), 1 (workers) or "
                                                           "2 (scientists)",
                                                           c, o.job));
    }
    if (o.pop >= count) {
        return refuse(CommandRefusal::bad_pop,
                      std::format("colony {}: colonist {} does not exist ({} colonists)", c, o.pop, count));
    }
    std::vector<std::uint32_t> pops(static_cast<std::size_t>(count));
    for (int k = 0; k < count; ++k) {
        pops[static_cast<std::size_t>(k)] = st.colonies.u32(c, cPopList + 4 * k);
    }
    const std::uint32_t picked = pops[o.pop];
    if ((picked & 0xFU) == kPopKindRequiredFarmer) {
        return refuse(CommandRefusal::pop_locked,
                      std::format("colony {}: colonist {} is of a kind that cannot be moved", c, o.pop));
    }
    // Pick up: the colonist and every identical colonist after it stop working.
    for (int k = o.pop; k < count; ++k) {
        auto& pop = pops[static_cast<std::size_t>(k)];
        if (pops_identical(picked, pop)) {
            pop &= ~kPopEmployed;
        }
    }
    // Drop: every idle colonist of the colony (also ones that were idle before) goes to the job.
    const bool grows_food = st.colonies.u8(c, cHasFood) != 0;
    int moved = 0;
    for (int k = 0; k < count; ++k) {
        auto& pop = pops[static_cast<std::size_t>(k)];
        if ((pop & kPopEmployed) != 0) {
            continue;
        }
        if (pop_job(pop) != o.job) {
            const int state = pop_state(pop);
            if (state == 3 && o.job != 0) {
                return refuse(CommandRefusal::pop_locked,
                              std::format("colony {}: colonist {} (kind 9) can only farm", c, k));
            }
            if (state == 4) {
                return refuse(CommandRefusal::pop_locked,
                              std::format("colony {}: colonist {} (kind 8) cannot change its job", c, k));
            }
            if (o.job == 0 && !grows_food) {
                return refuse(CommandRefusal::no_food_here,
                              std::format("colony {}: the planet grows no food, nobody can farm", c));
            }
            pop = (pop & ~(3U << 7)) | (static_cast<std::uint32_t>(o.job) << 7);
            ++moved;
        }
        pop |= kPopEmployed;
    }
    for (int k = 0; k < count; ++k) {
        st.colonies.w32(c, cPopList + 4 * k, pops[static_cast<std::size_t>(k)]);
    }
    Ai(st, rules.economy, rules.ai).colony_calculation(c);
    return {.refusal = CommandRefusal::none,
            .message = std::format("colony {}: {} colonist(s) now work as job {}", c, moved, o.job)};
}

// ---- research choice (docs/re/research.md 4.1) ----

constexpr int kPlayerResearchField = 0x321;
constexpr int kPlayerResearchApp = 0x322;

CommandResult choose_research(TurnState& ts, const TurnRules& rules, PlayerId player, const ChooseResearch& o) {
    if (static_cast<int>(player) >= ts.num_players || ts.players.u8(player, kEliminated) != 0) {
        return refuse(CommandRefusal::unknown_player,
                      std::format("empire {} is not in the game ({} empires)", player, ts.num_players));
    }
    ResearchState& rs = ts.research_shell;
    std::swap(rs.players, ts.players);
    rs.num_players = ts.num_players;
    rs.options = ts.options;
    const int old_field = rs.players.u8(player, kPlayerResearchField);
    // The box lists the research target's own field too: its list is built with the target set to 0.
    rs.players.w8(player, kPlayerResearchField, 0);
    const auto choices = Research(rs, rules.research).human_choices(player);
    rs.players.w8(player, kPlayerResearchField, old_field);
    CommandResult result;
    if (!choices) {
        result = refuse(CommandRefusal::bad_field, "the research chains do not end: no list can be built");
    } else {
        const auto hit =
            std::ranges::find_if(*choices, [&](const Research::HumanChoice& h) { return h.field == o.field; });
        if (hit == choices->end()) {
            result = refuse(CommandRefusal::bad_field,
                            std::format("research field {} is not offered to empire {} now", o.field, player));
        } else if (std::ranges::find(hit->apps, static_cast<int>(o.app)) == hit->apps.end()) {
            result = refuse(CommandRefusal::bad_app,
                            std::format("application {} is not offered by research field {}", o.app, o.field));
        } else {
            rs.players.w8(player, kPlayerResearchField, o.field);
            rs.players.w8(player, kPlayerResearchApp, o.app);
            result = {.refusal = CommandRefusal::none,
                      .message = std::format("empire {}: research target is field {}, application {}", player, o.field,
                                             o.app)};
        }
    }
    std::swap(rs.players, ts.players);
    return result;
}

// ---- move orders (docs/re/fleet-movement.md "The trip planner and the move order") ----

constexpr int kShipColoniseWord = 0x1C;  // planet number of a colonise order
constexpr int kShipColoniseFlag = 0x24;  // 1 = the ship has a colonise order
constexpr int kShipKindColony = 1;
constexpr int kShipKindOutpost = 4;

std::string trip_reason(const std::array<std::uint8_t, kTripSize>& trip) {
    if (trip[mov::kTrRefused] != 0) {
        return "the hyperspace flux forbids moves to stars";
    }
    if (trip[mov::kTrOutOfRange] != 0) {
        return std::format("the star is out of supply range by {} parsecs", trip[mov::kTrRangeGap]);
    }
    if (trip[mov::kTrBlocked] != 0) {
        return "a black hole blocks the lane";
    }
    if (trip[mov::kTrNoDrive] != 0) {
        return "the empire has no drive";
    }
    return "the trip planner finds no trip";
}

CommandResult move_ships(TurnState& ts, const TurnRules& rules, PlayerId player, const MoveShips& o) {
    if (static_cast<int>(player) >= ts.num_players || ts.players.u8(player, kEliminated) != 0) {
        return refuse(CommandRefusal::unknown_player,
                      std::format("empire {} is not in the game ({} empires)", player, ts.num_players));
    }
    if (o.ships.empty()) {
        return refuse(CommandRefusal::no_ships, "the ship list is empty");
    }
    if (o.star >= ts.num_stars) {
        return refuse(CommandRefusal::bad_star, std::format("star {} does not exist ({} stars)", o.star, ts.num_stars));
    }
    std::vector<int> ships;
    for (const std::uint16_t slot : o.ships) {
        if (slot >= ts.num_ships || ts.ships.u8(slot, mov::kShMode) == mov::kModeFree) {
            return refuse(CommandRefusal::bad_ship, std::format("ship slot {} holds no ship", slot));
        }
        if (ts.ships.u8(slot, mov::kShOwner) != player) {
            return refuse(CommandRefusal::bad_ship, std::format("ship {} belongs to empire {}, not to empire {}", slot,
                                                                ts.ships.u8(slot, mov::kShOwner), player));
        }
        const int mode = ts.ships.u8(slot, mov::kShMode);
        if (mode > 2) {
            return refuse(CommandRefusal::bad_ship,
                          std::format("ship {} is in mode {} and cannot be ordered", slot, mode));
        }
        if (std::ranges::find(ships, static_cast<int>(slot)) != ships.end()) {
            return refuse(CommandRefusal::bad_ship, std::format("ship {} is listed twice", slot));
        }
        if (!ships.empty() && (ts.ships.u16(slot, mov::kShX) != ts.ships.u16(ships.front(), mov::kShX) ||
                               ts.ships.u16(slot, mov::kShY) != ts.ships.u16(ships.front(), mov::kShY))) {
            return refuse(
                CommandRefusal::bad_ship,
                std::format("ship {} is not where ship {} is: a fleet moves from one place", slot, ships.front()));
        }
        ships.push_back(slot);
    }
    if (o.colonise_planet >= 0) {
        const int planet = o.colonise_planet;
        const int kind = ts.ships.u8(ships.front(), mov::kShKind);
        if (ships.size() != 1 || (kind != kShipKindColony && kind != kShipKindOutpost)) {
            return refuse(CommandRefusal::bad_ship, "a colonise order goes to one colony or outpost ship");
        }
        if (planet >= ts.num_planets || ts.planets.u8(planet, 2) != o.star ||
            ts.planets.u8(planet, kPlanetKind) != kPlanetKindPlanet) {
            return refuse(CommandRefusal::bad_planet,
                          std::format("planet {} is not a planet of star {}", planet, o.star));
        }
    }
    // The planner and the order work on the movement port's tables, which are borrowed for this command.
    MovementState& m = ts.movement_shell;
    m.num_ships = ts.num_ships;
    m.num_stars = ts.num_stars;
    m.num_players = ts.num_players;
    m.num_colonies = ts.num_colonies;
    m.game_mode = ts.game_mode;
    m.restrict_mode = ts.diplomacy.flux_state;
    m.moved = ts.interesting;
    std::swap(m.players, ts.players);
    std::swap(m.ships, ts.ships);
    std::swap(m.leaders, ts.leaders);
    std::swap(m.colonies, ts.colonies);
    std::swap(m.planets, ts.planets);
    std::copy(ts.stars.bytes().begin(), ts.stars.bytes().end(), m.stars.bytes().begin());
    CommandResult result;
    {
        Movement mv(m, rules.movement, rules.leaders);
        const auto trip = mv.plan_trip(ships, o.star);
        if (!trip) {
            result = refuse(CommandRefusal::trip_refused, "the trip planner does not end for this trip");
        } else if ((*trip)[mov::kTrOk] == 0) {
            result = refuse(CommandRefusal::trip_refused, std::format("ships {} cannot go to star {}: {}",
                                                                      ships.front(), o.star, trip_reason(*trip)));
        } else {
            mv.set_destination(ships, o.star, *trip);
            if (o.colonise_planet >= 0) {
                m.ships.w16(ships.front(), kShipColoniseWord, o.colonise_planet);
                m.ships.w16(ships.front(), kShipColoniseFlag, 1);
            } else {
                // Sending a colony ship anywhere else clears its target planet (verified: 0 becomes 0xFFFF).
                for (const int slot : ships) {
                    if (m.ships.u8(slot, mov::kShKind) == kShipKindColony) {
                        m.ships.w16(slot, kShipColoniseWord, 0xFFFF);
                    }
                }
            }
            result = {.refusal = CommandRefusal::none,
                      .message = std::format("{} ship(s) ordered to star {}, {} turn(s)", ships.size(), o.star,
                                             (*trip)[mov::kTrEta]),
                      .bc = 0,
                      .production = (*trip)[mov::kTrEta]};
        }
    }
    std::swap(m.players, ts.players);
    std::swap(m.ships, ts.ships);
    std::swap(m.leaders, ts.leaders);
    std::swap(m.colonies, ts.colonies);
    std::swap(m.planets, ts.planets);
    m.effects.clear();
    return result;
}

}  // namespace

std::optional<MovePlan> plan_move(TurnState& ts, const TurnRules& rules, PlayerId player,
                                  const std::vector<std::uint16_t>& slots, std::uint8_t star) {
    if (static_cast<int>(player) >= ts.num_players || slots.empty() || star >= ts.num_stars) {
        return std::nullopt;
    }
    std::vector<int> ships;
    for (const std::uint16_t slot : slots) {
        if (slot >= ts.num_ships || ts.ships.u8(slot, mov::kShMode) > 2 || ts.ships.u8(slot, mov::kShOwner) != player) {
            return std::nullopt;
        }
        ships.push_back(slot);
    }
    MovementState& m = ts.movement_shell;
    m.num_ships = ts.num_ships;
    m.num_stars = ts.num_stars;
    m.num_players = ts.num_players;
    m.num_colonies = ts.num_colonies;
    m.game_mode = ts.game_mode;
    m.restrict_mode = ts.diplomacy.flux_state;
    m.moved = ts.interesting;
    std::swap(m.players, ts.players);
    std::swap(m.ships, ts.ships);
    std::swap(m.leaders, ts.leaders);
    std::swap(m.colonies, ts.colonies);
    std::swap(m.planets, ts.planets);
    std::copy(ts.stars.bytes().begin(), ts.stars.bytes().end(), m.stars.bytes().begin());
    std::optional<MovePlan> plan;
    {
        Movement mv(m, rules.movement, rules.leaders);
        if (const auto trip = mv.plan_trip(ships, star)) {
            const auto& t = *trip;
            plan = MovePlan{.ok = t[mov::kTrOk] != 0,
                            .eta = t[mov::kTrEta],
                            .blocked = t[mov::kTrBlocked] != 0,
                            .no_drive = t[mov::kTrNoDrive] != 0,
                            .out_of_range = t[mov::kTrOutOfRange] != 0,
                            .range_gap = t[mov::kTrRangeGap],
                            .refused = t[mov::kTrRefused] != 0};
        }
    }
    std::swap(m.players, ts.players);
    std::swap(m.ships, ts.ships);
    std::swap(m.leaders, ts.leaders);
    std::swap(m.colonies, ts.colonies);
    std::swap(m.planets, ts.planets);
    m.effects.clear();
    return plan;
}

CommandResult apply_command(TurnState& state, const TurnRules& rules, const Command& command) {
    if (const auto* research = std::get_if<ChooseResearch>(&command.order)) {
        return choose_research(state, rules, command.player, *research);
    }
    if (const auto* move = std::get_if<MoveShips>(&command.order)) {
        return move_ships(state, rules, command.player, *move);
    }
    EconomyLoan loan(state);
    EconomyState& st = state.economy_shell;
    // A refused order must leave no trace: the checks run before the first write, so only the counts the loan set
    // could differ, and those are not written back.
    return std::visit(
        [&](const auto& order) -> CommandResult {
            using T = std::decay_t<decltype(order)>;
            if constexpr (std::is_same_v<T, SetBuildQueue>) {
                return set_build_queue(st, rules, command.player, order);
            } else if constexpr (std::is_same_v<T, BuyProduction>) {
                return buy_production(st, rules, command.player, order);
            } else if constexpr (std::is_same_v<T, MoveColonists>) {
                return move_colonists(st, rules, command.player, order);
            } else {
                return refuse(CommandRefusal::unsupported, "order handled before the economy loan");
            }
        },
        command.order);
}

std::string_view to_string(CommandRefusal refusal) noexcept {
    switch (refusal) {
        case CommandRefusal::none:
            return "none";
        case CommandRefusal::unknown_player:
            return "unknown-player";
        case CommandRefusal::unknown_colony:
            return "unknown-colony";
        case CommandRefusal::not_owner:
            return "not-owner";
        case CommandRefusal::outpost:
            return "outpost";
        case CommandRefusal::bad_item:
            return "bad-item";
        case CommandRefusal::item_not_available:
            return "item-not-available";
        case CommandRefusal::duplicate_item:
            return "duplicate-item";
        case CommandRefusal::ship_not_queued:
            return "ship-not-queued";
        case CommandRefusal::misplaced_repeat:
            return "misplaced-repeat";
        case CommandRefusal::bought_item_locked:
            return "bought-item-locked";
        case CommandRefusal::unsupported:
            return "unsupported";
        case CommandRefusal::already_bought:
            return "already-bought";
        case CommandRefusal::blockaded:
            return "blockaded";
        case CommandRefusal::not_buyable:
            return "not-buyable";
        case CommandRefusal::cannot_afford:
            return "cannot-afford";
        case CommandRefusal::bad_pop:
            return "bad-pop";
        case CommandRefusal::pop_locked:
            return "pop-locked";
        case CommandRefusal::no_food_here:
            return "no-food-here";
        case CommandRefusal::bad_field:
            return "bad-field";
        case CommandRefusal::bad_app:
            return "bad-app";
        case CommandRefusal::no_ships:
            return "no-ships";
        case CommandRefusal::bad_ship:
            return "bad-ship";
        case CommandRefusal::bad_star:
            return "bad-star";
        case CommandRefusal::trip_refused:
            return "trip-refused";
        case CommandRefusal::bad_planet:
            return "bad-planet";
    }
    return "?";
}

std::string to_text(const Command& command) {
    return std::visit(
        [&](const auto& order) -> std::string {
            using T = std::decay_t<decltype(order)>;
            if constexpr (std::is_same_v<T, SetBuildQueue>) {
                std::string out =
                    std::format("build-queue {} {} {}", command.player, order.colony, order.autobuild ? 1 : 0);
                for (const std::int16_t q : order.items) {
                    out += std::format(" {}", q);
                }
                return out;
            } else if constexpr (std::is_same_v<T, BuyProduction>) {
                return std::format("buy {} {}", command.player, order.colony);
            } else if constexpr (std::is_same_v<T, MoveColonists>) {
                return std::format("jobs {} {} {} {}", command.player, order.colony, order.pop, order.job);
            } else if constexpr (std::is_same_v<T, ChooseResearch>) {
                return std::format("research {} {} {}", command.player, order.field, order.app);
            } else {
                std::string out = std::format("move {} {} {}", command.player, order.star, order.colonise_planet);
                for (const std::uint16_t ship : order.ships) {
                    out += std::format(" {}", ship);
                }
                return out;
            }
        },
        command.order);
}

namespace {

std::vector<std::string_view> words_of(std::string_view text) {
    std::vector<std::string_view> words;
    std::size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t' || text[i] == '\r' || text[i] == '\n')) {
            ++i;
        }
        const std::size_t start = i;
        while (i < text.size() && text[i] != ' ' && text[i] != '\t' && text[i] != '\r' && text[i] != '\n') {
            ++i;
        }
        if (i > start) {
            words.push_back(text.substr(start, i - start));
        }
    }
    return words;
}

Expected<std::int64_t, std::string> number(std::string_view text, std::string_view what, std::int64_t lo,
                                           std::int64_t hi) {
    std::int64_t v = 0;
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), v);
    if (ec != std::errc{} || end != text.data() + text.size() || v < lo || v > hi) {
        return Unexpected<std::string>{std::format("{} \"{}\" is not a number in {}..{}", what, text, lo, hi)};
    }
    return v;
}

}  // namespace

Expected<Command, std::string> parse_command(std::string_view text) {
    const auto words = words_of(text);
    if (words.empty()) {
        return Unexpected<std::string>{"empty command"};
    }
    const std::string_view kind = words.front();
    const auto bad_count = [&](std::size_t want) {
        return Unexpected<std::string>{
            std::format("command \"{}\" needs {} words after the name, found {}", kind, want, words.size() - 1)};
    };
    Command out;
    if (kind == "build-queue") {
        if (words.size() != 4 + kQueueSlots) {
            return bad_count(3 + kQueueSlots);
        }
    } else if (kind == "buy") {
        if (words.size() != 3) {
            return bad_count(2);
        }
    } else if (kind == "jobs") {
        if (words.size() != 5) {
            return bad_count(4);
        }
    } else if (kind == "research") {
        if (words.size() != 4) {
            return bad_count(3);
        }
    } else if (kind == "move") {
        if (words.size() < 5) {
            return bad_count(4);
        }
    } else {
        return Unexpected<std::string>{
            std::format("unknown command \"{}\" (known: build-queue, buy, jobs, research, move)", kind)};
    }
    auto player = number(words[1], "player", 0, 7);
    if (!player) {
        return Unexpected<std::string>{player.error()};
    }
    if (kind == "research") {
        auto field = number(words[2], "research field", 0, 255);
        auto app = number(words[3], "application", 0, 255);
        if (!field || !app) {
            return Unexpected<std::string>{!field ? field.error() : app.error()};
        }
        out.player = static_cast<PlayerId>(*player);
        out.order = ChooseResearch{.field = static_cast<std::uint8_t>(*field), .app = static_cast<std::uint16_t>(*app)};
        return out;
    }
    if (kind == "move") {
        auto star = number(words[2], "star", 0, 71);
        auto planet = number(words[3], "colonise planet", -1, 359);
        if (!star || !planet) {
            return Unexpected<std::string>{!star ? star.error() : planet.error()};
        }
        MoveShips order{.ships = {},
                        .star = static_cast<std::uint8_t>(*star),
                        .colonise_planet = static_cast<std::int16_t>(*planet)};
        for (std::size_t k = 4; k < words.size(); ++k) {
            auto ship = number(words[k], "ship slot", 0, 499);
            if (!ship) {
                return Unexpected<std::string>{ship.error()};
            }
            order.ships.push_back(static_cast<std::uint16_t>(*ship));
        }
        out.player = static_cast<PlayerId>(*player);
        out.order = std::move(order);
        return out;
    }
    auto colony = number(words[2], "colony", 0, 249);
    if (!colony) {
        return Unexpected<std::string>{colony.error()};
    }
    out.player = static_cast<PlayerId>(*player);
    if (kind == "buy") {
        out.order = BuyProduction{.colony = static_cast<std::uint16_t>(*colony)};
        return out;
    }
    if (kind == "jobs") {
        auto pop = number(words[3], "colonist", 0, 41);
        auto job = number(words[4], "job", 0, 2);
        if (!pop || !job) {
            return Unexpected<std::string>{!pop ? pop.error() : job.error()};
        }
        out.order = MoveColonists{.colony = static_cast<std::uint16_t>(*colony),
                                  .pop = static_cast<std::uint8_t>(*pop),
                                  .job = static_cast<std::uint8_t>(*job)};
        return out;
    }
    auto autobuild = number(words[3], "automatic build flag", 0, 1);
    if (!autobuild) {
        return Unexpected<std::string>{autobuild.error()};
    }
    SetBuildQueue order{.colony = static_cast<std::uint16_t>(*colony), .items = {}, .autobuild = *autobuild == 1};
    for (int k = 0; k < kQueueSlots; ++k) {
        auto q = number(words[static_cast<std::size_t>(4 + k)], std::format("queue slot {}", k), -32768, 32767);
        if (!q) {
            return Unexpected<std::string>{q.error()};
        }
        order.items[static_cast<std::size_t>(k)] = static_cast<std::int16_t>(*q);
    }
    out.order = order;
    return out;
}

}  // namespace openmoo2::sim

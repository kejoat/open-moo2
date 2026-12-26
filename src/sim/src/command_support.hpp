// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#pragma once
// Helpers the command layer and the build screen's view share (not part of the public interface): the loan of a turn
// state's tables to the economy shell and the free-planet count of a colony's star.
#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "economy_internal.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/movement.hpp"
#include "openmoo2/sim/turn.hpp"

namespace openmoo2::sim {
using namespace econ;

namespace cmd {

constexpr int kPlanetKind = 4;
constexpr int kPlanetKindPlanet = 3;
constexpr int kStarOrbits = 0x4A;  // five s16 planet numbers, -1 empty

// A colony or outpost ship that gets any other destination forgets the planet it was to settle (0xA1C0D).
inline void clear_colonise_orders(MovementState& m, const std::vector<int>& ships) {
    constexpr int kKind = 0x11, kTarget = 0x1C, kOrdered = 0x24;
    for (const int slot : ships) {
        if (const int kind = m.ships.u8(slot, kKind); kind == 1 || kind == 4) {
            m.ships.w16(slot, kTarget, 0xFFFF);
            m.ships.w16(slot, kOrdered, 0);
        }
    }
}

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
        // A founding can raise the colony count; a colony beyond it would be left out of every turn (#255).
        ts_.num_colonies = st.num_colonies;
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

// Ship records of `player` that a new ship can take: free ones and the ones beyond the ship count.
inline int free_ship_records(const EconomyState& st, PlayerId player) {
    constexpr int kShipOwner = 0x63, kShipMode = 0x64, kShipModeFree = 5;
    int n = 0;
    for (int i = 0; i < st.ships.count(); ++i) {
        if (st.ships.i8(i, kShipOwner) == static_cast<int>(player) &&
            (st.ships.u8(i, kShipMode) == kShipModeFree || st.num_ships <= i)) {
            ++n;
        }
    }
    return n;
}

// May the empire refit ships? 1.31 wants two technologies; `as_warship` (fix.design.refit_condition) the first of them
// and what the smallest warship needs: fuel and a drive.
inline bool refit_known(const RecordTable& players, int player, bool as_warship) {
    constexpr int kFieldA = 0xDA, kFieldB = 0xDB, kRange = 0x324, kSpeed = 0x5A0, kKnown = 3;
    return players.u8(player, kFieldA) == kKnown &&
           (players.u8(player, kFieldB) == kKnown ||
            (as_warship && players.i16(player, kRange) != 0 && players.u8(player, kSpeed) != 0));
}

// Planets of the colony's star that building 11 could settle: kind "planet" without a colony, or with an outpost
// (the build screen offers building 11 while fewer are queued). 1.31 counts foreign outposts too and not the bases of
// other colonies of the star; `needs_place` (fix.colony.base_needs_place) counts what a base can really get.
inline int free_planets_at_star(const EconomyState& st, int c, bool needs_place) {
    constexpr int kBaseReady = 0x136 + kColonyBaseBuilding;
    const int owner = st.colonies.i8(c, cOwner);
    const int star = st.planets.u8(st.colonies.i16(c, cPlanet), 2);
    int n = 0;
    for (int k = 0; k < 5; ++k) {
        const int planet = st.stars.i16(star, kStarOrbits + 2 * k);
        if (planet == -1) {
            continue;
        }
        const int col = st.planets.i16(planet, 0);
        if (needs_place && col != -1 && st.colonies.i8(col, cOwner) != owner) {
            continue;
        }
        if (needs_place && col != -1 && st.colonies.u8(col, cInactive) == 0) {
            // An own colony: the bases it has finished or, in another one, ordered need a planet as well.
            n -= st.colonies.u8(col, kBaseReady) != 0 ? 1 : 0;
            for (int slot = 0; slot < kQueueSlots && col != c; ++slot) {
                n -= st.colonies.i16(col, cQueue0 + 2 * slot) == kColonyBaseBuilding ? 1 : 0;
            }
        }
        if ((col == -1 || st.colonies.u8(col, cInactive) != 0) &&
            st.planets.u8(planet, kPlanetKind) == kPlanetKindPlanet) {
            ++n;
        }
    }
    return std::max(n, 0);
}

}  // namespace cmd

// The diplomacy orders (commands_diplomacy.cpp): they work on the player table and the generator, not on the economy.
[[nodiscard]] bool is_diplomacy_order(const Command& command);
[[nodiscard]] CommandResult apply_diplomacy_command(TurnState& ts, const TurnRules& rules, const Command& command);
// Founding colonies and outposts (commands_colonise.cpp).
// The settlers that ask at the star wait for a free colony record; the star is done for this turn.
[[nodiscard]] CommandResult settlers_wait(TurnState& ts, const TurnRules& rules, PlayerId player, int star);
[[nodiscard]] CommandResult apply_colonise_command(TurnState& ts, const TurnRules& rules, PlayerId player,
                                                   const ColoniseShip& order);
[[nodiscard]] CommandResult apply_colonise_command(TurnState& ts, const TurnRules& rules, PlayerId player,
                                                   const SettleStar& order);
[[nodiscard]] CommandResult apply_colonise_command(TurnState& ts, const TurnRules& rules, PlayerId player,
                                                   const FoundByShip& order);
// The orders of the galaxy map's right panel (commands_empire.cpp).
[[nodiscard]] bool is_empire_order(const Command& command);
[[nodiscard]] CommandResult apply_empire_command(TurnState& ts, const TurnRules& rules, const Command& command);

// The leader orders (commands_leaders.cpp): they run on the turn loop's leader shell, not on the economy loan.
[[nodiscard]] CommandResult apply_leader_orders(TurnState& ts, const TurnRules& rules, PlayerId player,
                                                const LeaderOrders& order);
[[nodiscard]] CommandResult apply_leader_answer(TurnState& ts, const TurnRules& rules, PlayerId player,
                                                const AnswerLeaderOffer& order);
[[nodiscard]] std::string leader_orders_text(PlayerId player, const LeaderOrders& order);
[[nodiscard]] Expected<Command, std::string> parse_leader_command(const std::vector<std::string_view>& words);
// Reading the windows after a turn (turn_windows.cpp); what a statement of another empire does is diplomacy
// (commands_diplomacy.cpp).
[[nodiscard]] CommandResult apply_read_report(TurnState& ts, const TurnRules& rules, PlayerId player,
                                              const ReadReport& order);
// The race picks chosen again (picks_again.cpp).
[[nodiscard]] CommandResult apply_picks_again(TurnState& ts, const TurnRules& rules, PlayerId player,
                                              const ChoosePicksAgain& order);
[[nodiscard]] std::string picks_again_text(PlayerId player, const ChoosePicksAgain& order);
[[nodiscard]] Expected<Command, std::string> parse_picks_again(const std::vector<std::string_view>& words);
void hear_empire_message(TurnState& ts, const TurnRules& rules, int player, int empire, int message);
[[nodiscard]] CommandResult apply_empire_answer(TurnState& ts, const TurnRules& rules, PlayerId player,
                                                const AnswerEmpire& order);

// The fleet orders besides MoveShips (commands_fleet.cpp).
[[nodiscard]] bool is_fleet_order(const Command& command);
[[nodiscard]] CommandResult apply_fleet_command(TurnState& ts, const TurnRules& rules, const Command& command);
[[nodiscard]] std::string fleet_order_text(const Command& command);
// Nothing when the first word is no fleet order.
[[nodiscard]] std::optional<Expected<Command, std::string>> parse_fleet_order(
    const std::vector<std::string_view>& words);
}  // namespace openmoo2::sim

// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Nobody orders what belongs to somebody else (docs/design/commands.md): every kind of order that names a colony, a
// ship, a leader or a star, given by empire 0 for a thing of empire 1, is refused and changes no byte. The single tests
// ask this of half of the kinds; the build queue, selling, unloading, the attack through a portal, relocations,
// engaging and the three ways to settle are not among them (#1167). The number at the end makes a new kind of order
// think of this list.
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <string>
#include <variant>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr int kShipOwner = 0x63, kShipMode = 0x64, kShipStar = 0x65;

bool same_tables(const TurnState& a, const TurnState& b) {
    return a.colonies.bytes() == b.colonies.bytes() && a.players.bytes() == b.players.bytes() &&
           a.ships.bytes() == b.ships.bytes() && a.planets.bytes() == b.planets.bytes() &&
           a.stars.bytes() == b.stars.bytes() && a.leaders.bytes() == b.leaders.bytes() && a.rng.seed() == b.rng.seed();
}

}  // namespace

TEST_CASE("commands: an order for a thing of another empire is refused and changes nothing", "[commands][save]") {
    const auto game = save::build_new_game_save(test::make_input(5, 1, 1, 0x13572468), "test");
    REQUIRE(game.has_value());
    auto state = save::to_turn_state(*game, "test");
    REQUIRE(state.has_value());
    const TurnRules rules = test::turn_rules();
    // Empire 1's home colony, its star, one of its ships there and a leader in its service.
    std::uint16_t colony = 0xFFFF;
    std::uint16_t own = 0xFFFF;
    for (int c = 0; c < state->num_colonies; ++c) {
        const int owner = state->colonies.i8(c, 0);
        if (owner == 0) {
            own = static_cast<std::uint16_t>(c);
        } else if (owner == 1) {
            colony = static_cast<std::uint16_t>(c);
        }
    }
    REQUIRE(colony != 0xFFFF);
    REQUIRE(own != 0xFFFF);
    const auto star = static_cast<std::uint8_t>(state->planets.u8(state->colonies.i16(colony, 2), 2));
    const auto own_star = static_cast<std::uint8_t>(state->planets.u8(state->colonies.i16(own, 2), 2));
    std::uint16_t ship = 0xFFFF;
    for (int i = 0; i < state->num_ships && ship == 0xFFFF; ++i) {
        if (state->ships.i8(i, kShipOwner) == 1 && state->ships.u8(i, kShipMode) == 0 &&
            state->ships.u16(i, kShipStar) == star) {
            ship = static_cast<std::uint16_t>(i);
        }
    }
    REQUIRE(ship != 0xFFFF);
    constexpr std::uint8_t kLeader = 3;
    state->leaders.w8(kLeader, 0x3A, 1);       // employer
    state->leaders.w8(kLeader, 0x39, 1);       // at work
    state->colonies.w8(colony, 0x136 + 1, 1);  // a building that could be sold

    SetBuildQueue queue{.colony = colony};
    queue.items[0] = kQueueTradeGoods;
    const std::vector<Command> orders{
        {.player = 0, .order = queue},
        {.player = 0, .order = BuyProduction{.colony = colony}},
        {.player = 0, .order = MoveColonists{.colony = colony, .pop = 0, .job = 1}},
        {.player = 0, .order = SendColonists{.from = colony, .pop = 0, .to = own}},
        {.player = 0, .order = SendColonists{.from = own, .pop = 0, .to = colony}},
        {.player = 0, .order = SellBuilding{.colony = colony, .building = 1}},
        {.player = 0, .order = TreatConquered{.colony = colony, .annihilate = true}},
        {.player = 0, .order = TreatConquered{.colony = colony, .annihilate = false}},
        {.player = 0, .order = MoveShips{.ships = {ship}, .star = own_star}},
        {.player = 0, .order = ScrapShips{.ships = {ship}}},
        {.player = 0, .order = RenameShip{.ship = ship, .name = "Mine"}},
        {.player = 0, .order = UnloadTransports{.colony = own, .ships = {ship}}},
        {.player = 0, .order = UnloadTransports{.colony = colony, .ships = {ship}}},
        {.player = 0, .order = PortalAttack{.ships = {ship}}},
        {.player = 0, .order = ColoniseShip{.ship = ship, .accept = true}},
        {.player = 0, .order = ColoniseShip{.ship = ship, .accept = false}},
        {.player = 0, .order = FoundByShip{.ship = ship, .planet = -1}},
        {.player = 0, .order = SettleStar{.star = star, .planet = -1}},
        {.player = 0, .order = NameStar{.star = star, .name = "Mine"}},
        {.player = 0, .order = RelocateShips{.from = star, .to = own_star}},
        {.player = 0, .order = EngageStar{.star = star}},
        {.player = 0, .order = LeaderOrders{.steps = {{LeaderAction::dismiss, kLeader}}}},
        {.player = 0, .order = LeaderOrders{.steps = {{LeaderAction::pool, kLeader}}}},
        {.player = 0, .order = LeaderOrders{.steps = {{LeaderAction::assign, kLeader, own_star}}}}};
    for (const Command& order : orders) {
        INFO(to_text(order));
        TurnState after = *state;
        const CommandResult r = apply_command(after, rules, order);
        CHECK_FALSE(r.ok());
        CHECK_FALSE(r.message.empty());
        CHECK(same_tables(after, *state));
    }
    // The others name nothing of an empire's, or another empire on purpose (talks, spies).
    // Numbers no game of this size has, as the text of an order allows them (#1382).
    constexpr auto kNoSuchShip = static_cast<std::uint16_t>(kMostShipSlots - 1);
    constexpr auto kNoSuchColony = static_cast<std::uint16_t>(kMostColonySlots - 1);
    SetBuildQueue nowhere{.colony = kNoSuchColony};
    nowhere.items[0] = kQueueTradeGoods;
    for (const Command& order : std::vector<Command>{
             {.player = 0, .order = nowhere},
             {.player = 0, .order = BuyProduction{.colony = kNoSuchColony}},
             {.player = 0, .order = MoveColonists{.colony = kNoSuchColony, .pop = 0, .job = 1}},
             {.player = 0, .order = SendColonists{.from = kNoSuchColony, .pop = 0, .to = own}},
             {.player = 0, .order = SendColonists{.from = own, .pop = 0, .to = kNoSuchColony}},
             {.player = 0, .order = SellBuilding{.colony = kNoSuchColony, .building = 1}},
             {.player = 0, .order = TreatConquered{.colony = kNoSuchColony, .annihilate = true}},
             {.player = 0, .order = MoveShips{.ships = {kNoSuchShip}, .star = own_star}},
             {.player = 0, .order = ScrapShips{.ships = {kNoSuchShip}}},
             {.player = 0, .order = RenameShip{.ship = kNoSuchShip, .name = "Mine"}},
             {.player = 0, .order = UnloadTransports{.colony = own, .ships = {kNoSuchShip}}},
             {.player = 0, .order = PortalAttack{.ships = {kNoSuchShip}}},
             {.player = 0, .order = ColoniseShip{.ship = kNoSuchShip, .accept = true}},
             {.player = 0, .order = FoundByShip{.ship = kNoSuchShip, .planet = 0}},
             {.player = 0, .order = LeaderOrders{.steps = {{LeaderAction::assign, kLeader, kNoSuchShip}}}}}) {
        INFO(to_text(order));
        const auto read = parse_command(to_text(order));
        REQUIRE(read.has_value());
        CHECK(*read == order);
        TurnState after = *state;
        CHECK_FALSE(apply_command(after, rules, order).ok());
        CHECK(same_tables(after, *state));
    }
    static_assert(std::variant_size_v<decltype(Command::order)> == 40, "does the new order name somebody's thing?");
}

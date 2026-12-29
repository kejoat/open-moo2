// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Several people at one computer: what one orders, the next one must not read off his map in the same turn (docs/re/
// hotseat.md, "nobody sees anything of another empire"). The older test (tests/save/seats_test.cpp) looks at a game in
// which the two have not met, and only counts ships: neither the place of an icon nor a course (#1185).
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "../../src/app/src/turn_windows.hpp"
#include "../new_game_input.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/save/fleet_panel.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/player_view.hpp"

using namespace openmoo2;

namespace {

constexpr int kShipOwner = 0x63, kShipMode = 0x64, kShipStar = 0x65, kShipX = 0x67, kShipY = 0x69, kShipKind = 0x11,
              kShipTurns = 0x6D;
constexpr int kStarX = 0x0F, kStarY = 0x11, kMet = 0x584;

// Everything the first person is shown of the fleets of the second one: by the map itself, by what the find window,
// the notes and the message log ask, by the box of the star and by the box a click on the fleet opens.
std::string seen_of_second(const save::SaveFile& game, save::SidecarMode mode = save::SidecarMode::modern) {
    app::Session s;
    s.save = std::make_shared<const save::SaveFile>(game);
    s.game_mode = mode;
    s.viewer = 0;
    const sim::ViewOptions options = app::session_view_options(s);
    const auto map = app::map_game_state(s, game, "test");
    REQUIRE(map.has_value());
    const auto asked = app::session_galaxy_view(s);
    REQUIRE(asked.has_value());
    std::string out;
    for (const sim::GalaxyView& view : {sim::galaxy_view(*map, s.viewer, options), *asked}) {
        for (const sim::FleetSight& f : view.fleets) {
            if (f.owner != 1) {
                continue;
            }
            for (const int v : {static_cast<int>(f.spot), static_cast<int>(f.star), static_cast<int>(f.x),
                                static_cast<int>(f.y), static_cast<int>(f.ships), static_cast<int>(f.line_to),
                                static_cast<int>(f.eta), static_cast<int>(f.route_to), static_cast<int>(f.route_eta)}) {
                out += std::to_string(v) + " ";
            }
            sim::StarSystemView box{.star = f.star};
            sim::fill_system_fleets(box, view);
            out += "box " + std::to_string(box.fleets.size()) + " / ";
        }
    }
    const auto fleets = save::to_fleets_view(game, 0, "test", options);
    REQUIRE(fleets.has_value());
    for (std::size_t icon = 0; icon < fleets->icons.size(); ++icon) {
        const auto panel = save::to_fleet_panel_view(game, 0, icon, "test", options);
        REQUIRE(panel.has_value());
        if (panel->owner == 1) {
            for (const int v : {static_cast<int>(panel->first_mode), static_cast<int>(panel->star),
                                static_cast<int>(panel->transit_star), static_cast<int>(panel->transit_eta),
                                static_cast<int>(panel->ships.size())}) {
                out += std::to_string(v) + " ";
            }
            out += "/ ";
        }
    }
    return out;
}

// The star of the first colony of an empire.
int home_of(const sim::TurnState& t, int empire) {
    for (int c = 0; c < t.num_colonies; ++c) {
        if (t.colonies.i8(c, 0) == empire) {
            return t.planets.u8(t.colonies.i16(c, 2), 2);
        }
    }
    return -1;
}

}  // namespace

TEST_CASE("seats: the next person's map does not show where the ships of the one before will go", "[app][hotseat]") {
    constexpr std::array<sim::HumanSetup, 2> kHumans{{{5, 0}, {2, 3}}};
    sim::NewGameSettings s;
    s.players = 4;
    s.galaxy_size = 1;
    s.tech_level = 1;
    auto game = save::build_new_game_save(
        test::make_input(s, 0x13572468, test::plain_picks(), std::span<const sim::HumanSetup>{kHumans}), "test");
    REQUIRE(game.has_value());
    REQUIRE(save::game_mode(*game) == save::GameMode::hotseat);
    auto state = save::to_turn_state(*game, "test");
    REQUIRE(state.has_value());
    state->movement_shell.nebulae_asked = true;  // the length of a trip does not matter here
    const sim::TurnRules rules = test::turn_rules();
    // They have met; two warships of the second one stand at the home of the first one, where he sees them.
    const int theirs = home_of(*state, 0), own = home_of(*state, 1);
    REQUIRE(theirs >= 0);
    REQUIRE(own >= 0);
    state->players.w8(0, kMet + 1, 1);
    state->players.w8(1, kMet, 1);
    std::vector<std::uint16_t> ships;
    for (int i = 0; i < state->num_ships && ships.size() < 2; ++i) {
        if (state->ships.i8(i, kShipOwner) == 1 && state->ships.u8(i, kShipMode) == 0 &&
            state->ships.u8(i, kShipKind) == 0) {
            state->ships.w16(i, kShipStar, theirs);
            state->ships.w16(i, kShipX, state->stars.u16(theirs, kStarX));
            state->ships.w16(i, kShipY, state->stars.u16(theirs, kStarY));
            ships.push_back(static_cast<std::uint16_t>(i));
        }
    }
    REQUIRE(ships.size() == 2);
    REQUIRE_FALSE(save::apply_turn_state(*game, *state, "test").has_value());
    const std::string before = seen_of_second(*game);
    REQUIRE_FALSE(before.empty());  // else the test would say nothing
    const std::string classic = seen_of_second(*game, save::SidecarMode::classic);

    // The second person sends one of them home, then the other one as well.
    for (const std::uint16_t ship : ships) {
        const sim::CommandResult r = sim::apply_command(
            *state, rules,
            {.player = 1, .order = sim::MoveShips{.ships = {ship}, .star = static_cast<std::uint8_t>(own)}});
        INFO(r.message);
        REQUIRE(r.ok());
        REQUIRE(state->ships.u8(ship, kShipMode) == 2);
        REQUIRE_FALSE(save::apply_turn_state(*game, *state, "test").has_value());
        CHECK(seen_of_second(*game) == before);
        CHECK(seen_of_second(*game, save::SidecarMode::classic) != classic);  // Classic is left as it is
    }
    // The second person sees the own orders.
    app::Session own_map;
    own_map.save = std::make_shared<const save::SaveFile>(*game);
    own_map.game_mode = save::SidecarMode::modern;
    own_map.viewer = 1;
    const auto view = app::session_galaxy_view(own_map);
    REQUIRE(view.has_value());
    CHECK(std::ranges::any_of(view->fleets, [own](const sim::FleetSight& f) {
        return f.owner == 1 && f.spot == sim::FleetSpot::star_ordered && f.route_to == own;
    }));
}

// The demand "remove your fleets" of a talk, and its refusal (#1509).
TEST_CASE("seats: the demands of a talk do not tell that the other one has sent his fleet away", "[app][hotseat]") {
    constexpr std::array<sim::HumanSetup, 2> kHumans{{{5, 0}, {2, 3}}};
    constexpr std::size_t kRemoveFleet = 8;
    sim::NewGameSettings s;
    s.players = 4;
    s.galaxy_size = 1;
    s.tech_level = 1;
    auto game = save::build_new_game_save(
        test::make_input(s, 0x13572468, test::plain_picks(), std::span<const sim::HumanSetup>{kHumans}), "test");
    REQUIRE(game.has_value());
    auto state = save::to_turn_state(*game, "test");
    REQUIRE(state.has_value());
    state->movement_shell.nebulae_asked = true;  // the length of a trip does not matter here
    const sim::TurnRules rules = test::turn_rules();
    const int theirs = home_of(*state, 0), own = home_of(*state, 1);
    state->players.w8(0, kMet + 1, 1);
    state->players.w8(1, kMet, 1);
    int ship = -1;
    for (int i = 0; i < state->num_ships; ++i) {
        if (state->ships.i8(i, kShipOwner) == 1 && state->ships.u8(i, kShipMode) == 0) {
            ship = i;
        }
    }
    REQUIRE(ship >= 0);
    const auto offered = [&](bool hidden) {
        return sim::audience_offers(*state, rules, 0, 1, hidden).demand[kRemoveFleet];
    };
    CHECK_FALSE(offered(true));  // no fleet of his stands there
    CHECK_FALSE(offered(false));
    state->ships.w16(ship, kShipStar, theirs);
    state->ships.w16(ship, kShipX, state->stars.u16(theirs, kStarX));
    state->ships.w16(ship, kShipY, state->stars.u16(theirs, kStarY));
    CHECK(offered(true));
    CHECK(offered(false));
    const auto r = sim::apply_command(
        *state, rules,
        {.player = 1,
         .order = sim::MoveShips{.ships = {static_cast<std::uint16_t>(ship)}, .star = static_cast<std::uint8_t>(own)}});
    INFO(r.message);
    REQUIRE(r.ok());
    REQUIRE(state->ships.u8(ship, kShipMode) == 2);
    CHECK(offered(true));         // the Remake: as his map shows it
    CHECK_FALSE(offered(false));  // Classic: as the original
    const auto demanded = sim::apply_command(
        *state, rules, {.player = 0, .order = sim::Demand{.other = 1, .kind = kRemoveFleet}, .consent = true});
    INFO(demanded.message);
    CHECK(demanded.ok());
    CHECK(demanded.answer == 1);
}

// Ships between two stars that their owner can still send elsewhere (#1265).
TEST_CASE("seats: the goal of a fleet in flight that still takes orders is not shown to the next person",
          "[app][hotseat]") {
    constexpr std::array<sim::HumanSetup, 2> kHumans{{{5, 0}, {2, 3}}};
    sim::NewGameSettings s;
    s.players = 4;
    s.galaxy_size = 1;
    s.tech_level = 1;
    auto game = save::build_new_game_save(
        test::make_input(s, 0x13572468, test::plain_picks(), std::span<const sim::HumanSetup>{kHumans}), "test");
    REQUIRE(game.has_value());
    REQUIRE(save::game_mode(*game) == save::GameMode::hotseat);
    auto state = save::to_turn_state(*game, "test");
    REQUIRE(state.has_value());
    state->movement_shell.nebulae_asked = true;  // the length of a trip does not matter here
    const sim::TurnRules rules = test::turn_rules();
    // They have met; two warships of the second one stand at the home of the first one, where he sees them.
    const int theirs = home_of(*state, 0), own = home_of(*state, 1);
    REQUIRE(theirs >= 0);
    REQUIRE(own >= 0);
    state->players.w8(0, kMet + 1, 1);
    state->players.w8(1, kMet, 1);
    std::vector<std::uint16_t> ships;
    for (int i = 0; i < state->num_ships && ships.size() < 2; ++i) {
        if (state->ships.i8(i, kShipOwner) == 1 && state->ships.u8(i, kShipMode) == 0 &&
            state->ships.u8(i, kShipKind) == 0) {
            state->ships.w8(i, kShipMode, 1);  // on their way to the first one's home, a few steps before it
            state->ships.w16(i, kShipStar, 500 + theirs);
            state->ships.w8(i, kShipTurns, 3);
            state->ships.w16(i, kShipX, state->stars.u16(theirs, kStarX) + 7);
            state->ships.w16(i, kShipY, state->stars.u16(theirs, kStarY));
            ships.push_back(static_cast<std::uint16_t>(i));
        }
    }
    REQUIRE(ships.size() == 2);
    REQUIRE_FALSE(save::apply_turn_state(*game, *state, "test").has_value());
    // Out of his reach they fly on for sure, and everybody sees where, as in the original.
    const std::string sure = seen_of_second(*game);
    REQUIRE_FALSE(sure.empty());
    CHECK(sure == seen_of_second(*game, save::SidecarMode::classic));
    CHECK(sure.find(" " + std::to_string(theirs) + " 3 ") != std::string::npos);

    state->players.w8(1, 0x117 + 0x5B, 3);  // the technology that reaches every ship in flight
    REQUIRE_FALSE(save::apply_turn_state(*game, *state, "test").has_value());
    const std::string open = seen_of_second(*game);
    CHECK(open != sure);
    CHECK(open.find(" " + std::to_string(theirs) + " 3 ") == std::string::npos);
    CHECK(seen_of_second(*game, save::SidecarMode::classic) == sure);  // Classic is left as it is
    // He sends one of them home, then the other one: nothing of it is to be seen.
    for (const std::uint16_t ship : ships) {
        const sim::CommandResult r = sim::apply_command(
            *state, rules,
            {.player = 1, .order = sim::MoveShips{.ships = {ship}, .star = static_cast<std::uint8_t>(own)}});
        INFO(r.message);
        REQUIRE(r.ok());
        REQUIRE_FALSE(save::apply_turn_state(*game, *state, "test").has_value());
        CHECK(seen_of_second(*game) == open);
    }
    // On its way it can pass right over a star that is not its goal: that one stays a secret, too.
    int third = 0;
    while (third == theirs || third == own) {
        ++third;
    }
    REQUIRE(third < state->num_stars);
    state->stars.w16(third, kStarX, state->stars.u16(theirs, kStarX) + 7);
    state->stars.w16(third, kStarY, state->stars.u16(theirs, kStarY));
    for (const std::uint16_t ship : ships) {
        state->ships.w8(ship, kShipMode, 1);
        state->ships.w16(ship, kShipStar, 500 + theirs);
        state->ships.w8(ship, kShipTurns, 3);
        state->ships.w16(ship, kShipX, state->stars.u16(third, kStarX));
        state->ships.w16(ship, kShipY, state->stars.u16(third, kStarY));
    }
    REQUIRE_FALSE(save::apply_turn_state(*game, *state, "test").has_value());
    CHECK(seen_of_second(*game).find(" " + std::to_string(theirs) + " 3 ") == std::string::npos);
    CHECK(seen_of_second(*game, save::SidecarMode::classic).find(" " + std::to_string(theirs) + " 3 ") !=
          std::string::npos);
    // One person at the computer against computer players sees what he always saw.
    state->players.w8(1, 0x28, 1);
    REQUIRE_FALSE(save::apply_turn_state(*game, *state, "test").has_value());
    CHECK(seen_of_second(*game) == seen_of_second(*game, save::SidecarMode::classic));
}

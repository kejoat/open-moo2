// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Hidden things stay hidden, asked the other way round (docs/design/network-steps.md, "twin worlds"): two games that
// differ only in what an unknown empire did in secret look the same to the player. The single tests ask for one leak
// each and find only the one somebody thought of (#1167).
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <string>

#include "../new_game_input.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/player_view.hpp"

using namespace openmoo2;

namespace {

constexpr std::uint16_t kMe = 0;
constexpr int kStranger = 2;

// Every value of the map as one text, so that a difference can be read.
std::string map_of(const save::SaveFile& game) {
    const auto state = save::to_game_state(game, "test");
    REQUIRE(state.has_value());
    const sim::GalaxyView v = sim::galaxy_view(*state, kMe, {});
    std::string out = std::to_string(v.stardate_x10) + (v.hyperspace_flux ? " flux\n" : "\n");
    const auto add = [&out](int value) { out += std::to_string(value) + " "; };
    for (const sim::StarSight& s : v.stars) {
        // A name the player does not know may stand in the view, but never without the sign that hides it.
        out += s.name_tone == sim::NameTone::hidden ? std::string{"? "} : s.name + " ";
        add(static_cast<int>(s.name_tone));
        add(s.name_tone == sim::NameTone::owner ? s.owner_colour : 0);
        for (const int value :
             {static_cast<int>(s.explored), static_cast<int>(s.wormhole_to), static_cast<int>(s.relocation_to),
              static_cast<int>(s.foreign_unexplored), static_cast<int>(s.outposts_only),
              static_cast<int>(s.shares.size()), static_cast<int>(s.promised_to_colour), static_cast<int>(s.gate_first),
              static_cast<int>(s.gate_second)}) {
            add(value);
        }
        out += "\n";
    }
    for (const sim::FleetSight& f : v.fleets) {
        for (const int value : {static_cast<int>(f.owner), static_cast<int>(f.picture), static_cast<int>(f.spot),
                                static_cast<int>(f.star), static_cast<int>(f.x), static_cast<int>(f.y),
                                static_cast<int>(f.ships), static_cast<int>(f.line_to), static_cast<int>(f.eta),
                                static_cast<int>(f.route_to), static_cast<int>(f.route_eta)}) {
            add(value);
        }
        out += "\n";
    }
    return out;
}

// The screen of the races before anybody was met: no row, only the player's own numbers.
std::string races_of(const save::SaveFile& game) {
    const auto& r = test::rules();
    auto v = save::to_races_view(game, kMe, r.economy, r.research, r.diplomacy, r.espionage, "test");
    REQUIRE(v.has_value());
    REQUIRE(v->rows.empty());
    std::string out;
    for (const int own :
         {static_cast<int>(v->viewer_race), static_cast<int>(v->spy_attack), static_cast<int>(v->spy_defence),
          static_cast<int>(v->spies_home), static_cast<int>(v->difficulty), static_cast<int>(v->sees_all)}) {
        out += std::to_string(own) + " ";
    }
    return out;
}

}  // namespace

TEST_CASE("twin worlds: what an unknown empire does in secret changes nothing the player sees", "[save][view]") {
    const auto game = save::build_new_game_save(test::make_input(5, 2, 1, 0x2468ACE0), "test");
    REQUIRE(game.has_value());
    const std::string map = map_of(*game);
    const std::string races = races_of(*game);

    auto state = save::to_turn_state(*game, "test");
    REQUIRE(state.has_value());
    // The stranger's money, taxes, research and its points.
    state->players.w32(kStranger, 0x32, 54321);
    state->players.w8(kStranger, 0x31, 50);
    state->players.w8(kStranger, 0x321, 7);
    state->players.w32(kStranger, 0x1EB, 4444);
    // His treaties and what he thinks of the others, his spies at the player.
    for (int p = 1; p < 5; ++p) {
        if (p != kStranger) {
            state->players.w8(kStranger, 0x584 + p, 1);
            state->players.w8(p, 0x584 + kStranger, 1);
            state->players.w8(kStranger, 0x627 + p, 5);
            state->players.w8(p, 0x627 + kStranger, 5);
        }
    }
    // His colonies build something else and have more troops, his ships have orders.
    int colonies = 0;
    for (int c = 0; c < state->num_colonies; ++c) {
        if (state->colonies.i8(c, 0) == kStranger) {
            state->colonies.w16(c, 0x115, 0xFFF9);
            state->colonies.w16(c, 0x130, 30);
            state->colonies.w8(c, 0x136 + 5, 1);
            ++colonies;
        }
    }
    int ships = 0;
    for (int s = 0; s < state->num_ships; ++s) {
        if (state->ships.i8(s, 0x63) == kStranger && state->ships.u8(s, 0x64) == 0) {
            state->ships.w8(s, 0x64, 2);
            state->ships.w16(s, 0x65, 1000 + (state->ships.u16(s, 0x65) + 1) % state->num_stars);
            ++ships;
        }
    }
    REQUIRE(colonies > 0);
    REQUIRE(ships > 0);
    save::SaveFile other = *game;
    REQUIRE_FALSE(save::apply_turn_state(other, *state, "test").has_value());
    CHECK(map_of(other) == map);
    CHECK(races_of(other) == races);
}

// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The planets list in a galaxy of 254 stars with 80 own stars, an ally and 20 colony ships (#1516): what is in reach is
// the same as with the plain search in the original's order, and a hidden test measures how long the list takes to
// open with 100 of them (#1957):
//   MOO2_LBX_DIR=<data folder> openmoo2_tests "[.planets-perf]"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../new_game_input.hpp"
#include "../test_tmp.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/economy_state.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/save_with_sidecar.hpp"
#include "openmoo2/save/trip_planner.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/movement.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/ui/screen.hpp"

using namespace openmoo2;
namespace fs = std::filesystem;

namespace {

constexpr int kStars = 254, kOwnStars = 80, kSettlers = 20;
constexpr int kColour = 0x16, kWormhole = 0x29, kVisited = 0x33, kColonised = 0x38;
constexpr int kBlackHole = 6, kShipKind = 0x11, kShipOwner = 0x63, kTreaty = 0x627, kRange = 0x324;
constexpr std::uint8_t kAlliance = 2;

// The game: 213 stars of the generator, the others beside the first ones, every ninth of them a black hole. The own
// stars are spread over the galaxy, the ally has every tenth star.
save::SaveFile large_game(int settlers = kSettlers) {
    auto in = test::make_input(8, 3, 1, 0x1516'0254);
    auto settings = sim::new_game_galaxy_settings(in.settings, in.start, test::rules().leaders, 0x1516'0254);
    settings.options = sim::galaxy_options_from({"opt.galaxy.triple_stars"});
    auto made = sim::generate_galaxy(test::rules().galaxy, test::synthetic_inputs(), settings);
    REQUIRE(made.has_value());
    in.galaxy = std::move(*made);
    in.room_for_ships = true;
    auto built = save::build_new_game_save(in, "planets");
    REQUIRE(built.has_value());
    save::SaveFile game = std::move(*built);
    const std::size_t first = game.star_count;
    REQUIRE(first < static_cast<std::size_t>(kStars));
    const save::Star free_point = game.stars.back();
    const save::Planet no_planet = game.planets.back();
    game.stars.resize(kStars + 1, free_point);
    game.planets.resize(5 * game.stars.size(), no_planet);
    for (std::size_t s = first; s < static_cast<std::size_t>(kStars); ++s) {
        save::Star star = game.stars[s - first];
        const bool right = star.x > 1300;
        star.x = static_cast<std::uint16_t>(right ? star.x - 47 : star.x + 47);
        star.y = static_cast<std::uint16_t>(star.y > 1000 ? star.y - 31 : star.y + 31);
        star.color = s % 9 == 0 ? kBlackHole : 2;
        star.orbit.fill(0xFFFF);
        game.stars[s] = star;
    }
    game.star_count = kStars;

    auto state = save::to_turn_state(game, "planets");
    REQUIRE(state.has_value());
    sim::RecordTable &stars = state->stars, &colonies = state->colonies, &ships = state->ships;
    for (int s = static_cast<int>(first); s < kStars; ++s) {
        stars.w8(s, kWormhole, 0xFF);
        stars.set_mask(s, kColonised, 0);
    }
    int home = 0;
    while (colonies.u8(home, 0) != 0) {
        ++home;
    }
    int own = 0;
    for (int s = 0; s < kStars; ++s) {
        stars.add_to_mask(s, kVisited, 3);
        if (s % 10 == 5) {
            stars.add_to_mask(s, kColonised, 2);
        }
    }
    // A copy of the home on one free planet of every third star, then of others until there are enough.
    for (const int start : {0, 1, 2}) {
        for (int s = start; s < static_cast<int>(first) && own < kOwnStars; s += 3) {
            int planet = -1;
            for (int p = 0; p < state->num_planets && planet < 0; ++p) {
                if (state->planets.u8(p, 2) == s && state->planets.u8(p, 4) == 3 &&
                    state->planets.u16(p, 0) == 0xFFFF) {
                    planet = p;
                }
            }
            if (planet < 0 || stars.u8(s, kColour) == kBlackHole || stars.mask(s, kColonised) != 0) {
                continue;
            }
            const int c = state->num_colonies++;
            for (int at = 0; at < colonies.record_size(); ++at) {
                colonies.w8(c, at, colonies.u8(home, at));
            }
            colonies.w16(c, 2, planet);
            state->planets.w16(planet, 0, c);
            stars.add_to_mask(s, kColonised, 1);
            ++own;
        }
    }
    REQUIRE(own == kOwnStars);
    int settler = -1;
    for (int s = 0; s < state->num_ships && settler < 0; ++s) {
        if (ships.u8(s, kShipOwner) == 0 && ships.u8(s, kShipKind) == 1) {
            settler = s;
        }
    }
    REQUIRE(settler >= 0);
    for (int k = 1; k < settlers; ++k) {
        const int ship = state->num_ships++;
        for (int at = 0; at < ships.record_size(); ++at) {
            ships.w8(ship, at, ships.u8(settler, at));
        }
    }
    REQUIRE_FALSE(save::apply_turn_state(game, *state, "planets").has_value());
    return game;
}

// The plain search in the original's order: the lane first, then the distance.
bool plainly_near(const save::SaveFile& game, std::size_t star, int empire, int range) {
    for (std::size_t s = game.star_count; s-- > 0;) {
        if (((game.stars[s].raw[kColonised] >> empire) & 1) == 0 || save::star_lane_blocked(game, s, star)) {
            continue;
        }
        const std::int64_t dx = std::int64_t{game.stars[star].x} - game.stars[s].x;
        const std::int64_t dy = std::int64_t{game.stars[star].y} - game.stars[s].y;
        if (dx * dx + dy * dy <= std::int64_t{range} * range * 900) {
            return true;
        }
    }
    return false;
}

// The same for the nearest own colony star.
int plainly_nearest(const save::SaveFile& game, std::size_t star, int empire) {
    std::int64_t best_d = 0xFFFFFFFFLL;
    int best = -1;
    for (std::size_t c = game.header.colony_slot_high_water; c-- > 0;) {
        if (game.colonies[c].owner != empire) {
            continue;
        }
        const std::size_t at = game.planets[game.colonies[c].planet].star;
        if (at == star || static_cast<int>(at) == best || save::star_lane_blocked(game, star, at)) {
            continue;
        }
        const std::int64_t dx = std::int64_t{game.stars[star].x} - game.stars[at].x;
        const std::int64_t dy = std::int64_t{game.stars[star].y} - game.stars[at].y;
        if (dx * dx + dy * dy < best_d) {
            best_d = dx * dx + dy * dy;
            best = static_cast<int>(at);
        }
    }
    return best;
}

}  // namespace

TEST_CASE("planets list: with 254 stars the reach is the same as by the plain search (#1516)",
          "[app][planets][large]") {
    const save::SaveFile game = large_game();
    auto state = save::to_turn_state(game, "planets");
    REQUIRE(state.has_value());
    sim::MovementState ms;
    ms.players = state->players;
    ms.ships = state->ships;
    ms.colonies = state->colonies;
    ms.planets = state->planets;
    ms.take_stars(state->stars, true);
    ms.num_ships = state->num_ships;
    ms.num_stars = state->num_stars;
    ms.num_players = state->num_players;
    ms.num_colonies = state->num_colonies;
    const sim::Movement movement(ms, test::rules().movement, test::rules().leaders);
    int blocked_near = 0, far = 0;
    for (const int range : {4, 9}) {
        for (std::size_t star = 0; star < static_cast<std::size_t>(kStars); ++star) {
            INFO("star " << star << ", range " << range);
            for (const int empire : {0, 1}) {
                const bool near = plainly_near(game, star, empire, range);
                CHECK(movement.near_supply(static_cast<int>(star), empire, range) == near);
                far += star >= 72 && !near ? 1 : 0;
            }
            for (std::size_t s = 0; s < game.star_count; ++s) {
                const std::int64_t dx = std::int64_t{game.stars[star].x} - game.stars[s].x;
                const std::int64_t dy = std::int64_t{game.stars[star].y} - game.stars[s].y;
                blocked_near += star >= 72 && (game.stars[s].raw[kColonised] & 1) != 0 &&
                                        dx * dx + dy * dy <= std::int64_t{range} * range * 900 &&
                                        save::star_lane_blocked(game, s, star)
                                    ? 1
                                    : 0;
            }
            CHECK(movement.nearest_colony_star(0, static_cast<int>(star)) == plainly_nearest(game, star, 0));
        }
    }
    CHECK(blocked_near > 0);  // else the order of the two tests is not tried
    CHECK(far > 0);

    // The planner of the lists, and the list's own mark, which looks half as far again. With and without an ally.
    for (const bool ally : {false, true}) {
        INFO("ally " << ally);
        save::SaveFile now = game;
        now.players[0].raw[kTreaty + 1] = ally ? kAlliance : std::uint8_t{0};
        now.players[1].raw[kTreaty] = now.players[0].raw[kTreaty + 1];
        const auto supplied = [&](std::size_t star, int range) {
            for (int empire = 0; empire <= (ally ? 1 : 0); ++empire) {
                const std::size_t partner = now.stars[star].raw[kWormhole];
                if (((now.stars[star].raw[kColonised] >> empire) & 1) != 0 || plainly_near(now, star, empire, range) ||
                    (partner < now.star_count && plainly_near(now, partner, empire, range))) {
                    return true;
                }
            }
            return false;
        };
        std::size_t ship = 0;
        while (now.ships[ship].owner != 0 || now.ships[ship].raw[kShipKind] != 1) {
            ++ship;
        }
        const auto range = static_cast<int>(now.players[0].raw[kRange] | (now.players[0].raw[kRange + 1] << 8));
        REQUIRE(range > 0);
        REQUIRE(range < 100);
        // A ship with the larger tanks (special 11) goes half as far again.
        const bool tanks = ((now.ships[ship].raw[save::kShipSpecialsOffset + 1] >> 3) & 1) != 0;
        const int reach = tanks ? (range * 3 + 1) / 2 : range;
        for (std::size_t star = 0; star < now.star_count; ++star) {
            INFO("star " << star << ", reach " << reach);
            CHECK(save::plan_trip(now, ship, star).out_of_range == !supplied(star, reach));
        }
        const auto view = save::to_planets_list_view(now, 0, test::rules().economy, "planets", {});
        REQUIRE(view.has_value());
        CHECK(view->ships.size() == static_cast<std::size_t>(kSettlers));
        REQUIRE_FALSE(view->planets.empty());
        for (const sim::PlanetsListPlanet& row : view->planets) {
            INFO("planet " << row.planet << " at star " << row.star);
            CHECK(row.in_range == supplied(row.star, 3 * range / 2));
        }
    }
}

TEST_CASE("planets list: how long it takes to open with 254 stars (#1516)", "[.planets-perf]") {
    const std::string data = content::environment_variable("MOO2_LBX_DIR");
    if (data.empty()) {
        SKIP("MOO2_LBX_DIR is not set");
    }
    const fs::path root = test::unique_root("openmoo2-planets-perf");
    fs::create_directories(root);
    auto loaded = content::load_game_rules(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
    REQUIRE(loaded.has_value());
    save::Sidecar beside;
    beside.remake_version = "0.1.0";
    beside.mode = save::SidecarMode::modern;
    beside.rules_hash = loaded->rules_hash;
    beside.options =
        sim::preset_options(sim::rule_option_registry(), sim::RuleMode::remake, sim::RulePreset::recommended);
    save::SaveFile game = large_game(100);
    game.players[0].raw[kTreaty + 1] = kAlliance;
    game.players[1].raw[kTreaty] = kAlliance;
    const std::string error = save::write_remake_game(root / "a.omsave", game, beside, save::kOriginNewGame, "");
    INFO(error);
    REQUIRE(error.empty());
    app::Options options;
    options.load = content::to_utf8(root / "a.omsave");
    options.data_dir = data;
    app::Session s;
    s.rules = std::make_shared<const content::GameRules>(std::move(*loaded));
    s.game_mode = save::SidecarMode::modern;
    s.program_mode = save::SidecarMode::modern;
    s.comforts = ComfortFeatures{};
    const auto map = app::open_galaxy_map(options, s);
    INFO((map ? std::string{} : map.error()));
    REQUIRE(map.has_value());
    const auto ms = [](const auto& work) {
        const auto start = std::chrono::steady_clock::now();
        work();
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    };
    for (int round = 0; round < 5; ++round) {
        const double list = ms([&] { REQUIRE(app::open_planets_list(s).has_value()); });
        const double view = ms([&] {
            REQUIRE(save::to_planets_list_view(*s.save, 0, play_rules(s)->economy, "planets", {}).has_value());
        });
        std::cout << "planets list: opened in " << list << " ms, the view alone " << view << " ms\n";
    }
    fs::remove_all(root);
}

// The list plans each trip once, and who needs none of them asks for none.
TEST_CASE("planets list: the trips of a ship to all stars at once are those to each star (#1957)",
          "[app][planets][large]") {
    save::SaveFile game = large_game();
    auto state = save::to_turn_state(game, "planets");
    REQUIRE(state.has_value());
    state->movement_shell.nebulae_asked = true;  // both ways count without them
    std::vector<std::uint16_t> settlers;
    for (std::size_t s = 0; s < game.ship_count; ++s) {
        if (game.ships[s].owner == 0 && game.ships[s].raw[kShipKind] == 1) {
            settlers.push_back(static_cast<std::uint16_t>(s));
        }
    }
    REQUIRE(settlers.size() == static_cast<std::size_t>(kSettlers));
    const auto file =
        content::load_rule_set(fs::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto turn = sim::TurnRules::from_rule_file(*file);
    REQUIRE(turn.has_value());
    const auto all_equal = [&](const std::vector<std::uint16_t>& ships) {
        const auto plans = sim::plan_moves(*state, *turn, 0, ships);
        REQUIRE(plans.size() == static_cast<std::size_t>(kStars));
        std::size_t going = 0;
        for (std::size_t star = 0; star < plans.size(); ++star) {
            INFO("star " << star);
            CHECK(plans[star] == sim::plan_move(*state, *turn, 0, ships, static_cast<std::uint8_t>(star)));
            going += plans[star] && plans[star]->ok ? std::size_t{1} : std::size_t{0};
        }
        CHECK(going > 0);
    };
    all_equal({settlers.front()});
    all_equal(settlers);
    CHECK(sim::plan_moves(*state, *turn, 1, {settlers.front()}).empty());  // of another empire
    CHECK(sim::plan_moves(*state, *turn, 0, {}).empty());

    const auto with = save::to_planets_list_view(game, 0, test::rules().economy, "planets", {});
    auto without = save::to_planets_list_view(game, 0, test::rules().economy, "planets", {}, save::ListTrips::left_out);
    REQUIRE((with && without));
    REQUIRE(without->ships.size() == with->ships.size());
    REQUIRE(without->planets.size() == with->planets.size());
    for (std::size_t p = 0; p < with->planets.size(); ++p) {
        CHECK(without->planets[p].planet == with->planets[p].planet);
        CHECK(without->planets[p].guarded == with->planets[p].guarded);
        CHECK(without->planets[p].colony_label == with->planets[p].colony_label);
        CHECK(without->planets[p].in_range == with->planets[p].in_range);
    }
    CHECK(without->colony_ship == with->colony_ship);
    CHECK(without->outpost_ship == with->outpost_ship);
    for (std::size_t n = 0; n < with->ships.size(); ++n) {
        sim::PlanetsListShip& ship = without->ships[n];
        CHECK(ship.free == with->ships[n].free);
        CHECK(std::ranges::all_of(ship.eta, [](std::uint8_t turns) { return turns == save::kNoEta; }));
        for (std::size_t star = 0; star < ship.eta.size(); ++star) {
            save::plan_list_trip(game, *without, ship, star);
        }
        CHECK(ship.eta == with->ships[n].eta);
        CHECK(ship.blocked == with->ships[n].blocked);
    }
}

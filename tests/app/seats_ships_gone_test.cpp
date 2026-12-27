// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Several people at one computer: ships that one of them scraps or unloads stand on the maps of the others until the
// turn runs (#1617), like ships that were sent away (seats_orders_seen_test.cpp). No game data.
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/app/app.hpp"
#include "openmoo2/app/turn_events.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/fleet_panel.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/save/gone_ships.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/save/save.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/sidecar.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/player_view.hpp"

using namespace openmoo2;

namespace {

constexpr int kShipOwner = 0x63, kShipMode = 0x64, kShipStar = 0x65, kShipX = 0x67, kShipY = 0x69, kShipKind = 0x11,
              kShipTurns = 0x6D;
constexpr int kStarX = 0x0F, kStarY = 0x11, kMet = 0x584, kSeesAll = 0x8BA, kTechnology = 0x117 + 0x5B;
constexpr std::size_t kRemoveFleet = 8;  // the demand of a talk

// The star of the first colony of an empire, and that colony.
std::pair<int, std::uint16_t> home_of(const sim::TurnState& t, int empire) {
    for (int c = 0; c < t.num_colonies; ++c) {
        if (t.colonies.i8(c, 0) == empire) {
            return {t.planets.u8(t.colonies.i16(c, 2), 2), static_cast<std::uint16_t>(c)};
        }
    }
    return {-1, std::uint16_t{0}};
}

// Two people who have met; the first one sees every fleet. Three ships of the second one, the last a transport.
struct Game {
    app::Session s{};
    std::vector<std::uint16_t> ships{};
    int theirs = -1;  // the home of the first person
    int own = -1;     // that of the second one
    std::uint16_t colony = 0;

    explicit Game(save::SidecarMode mode = save::SidecarMode::modern) {
        constexpr std::array<sim::HumanSetup, 2> kHumans{{{5, 0}, {2, 3}}};
        sim::NewGameSettings settings;
        settings.players = 4;
        settings.galaxy_size = 1;
        settings.tech_level = 1;
        auto made = save::build_new_game_save(
            test::make_input(settings, 0x13572468, test::plain_picks(), std::span<const sim::HumanSetup>{kHumans}),
            "test");
        REQUIRE(made.has_value());
        s.save = std::make_shared<const save::SaveFile>(std::move(*made));
        s.game_mode = mode;
        s.program_mode = mode;
        s.comforts = ComfortFeatures{};  // orders can be taken back
        auto rules = content::load_game_rules(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules");
        REQUIRE(rules.has_value());
        s.rules = std::make_shared<content::GameRules>(std::move(*rules));
        edit([this](sim::TurnState& t) {
            theirs = home_of(t, 0).first;
            std::tie(own, colony) = home_of(t, 1);
            REQUIRE(theirs >= 0);
            REQUIRE(own >= 0);
            t.players.w8(0, kMet + 1, 1);
            t.players.w8(1, kMet, 1);
            t.players.w8(0, kSeesAll, 1);
            for (int i = 0; i < t.num_ships && ships.size() < 3; ++i) {
                if (t.ships.i8(i, kShipOwner) == 1 && t.ships.u8(i, kShipMode) == 0) {
                    ships.push_back(static_cast<std::uint16_t>(i));
                }
            }
            REQUIRE(ships.size() == 3);
            t.ships.w8(ships[0], kShipKind, 0);
            t.ships.w8(ships[1], kShipKind, 0);
            t.ships.w8(ships[2], kShipKind, 2);
        });
    }

    // Changes the game beside its orders.
    template <class Change>
    void edit(Change change) {
        auto next = std::make_shared<save::SaveFile>(*s.save);
        auto state = save::to_turn_state(*next, "test");
        REQUIRE(state.has_value());
        change(*state);
        REQUIRE_FALSE(save::apply_turn_state(*next, *state, "test").has_value());
        s.save = std::move(next);
    }
    void put(std::uint16_t ship, int star) {
        edit([&](sim::TurnState& t) {
            t.ships.w16(ship, kShipStar, star);
            t.ships.w16(ship, kShipX, t.stars.u16(star, kStarX));
            t.ships.w16(ship, kShipY, t.stars.u16(star, kStarY));
        });
    }
    // An order of the second person.
    template <class Order>
    void order(Order what) {
        s.viewer = 1;
        s.undo.observe(s);
        const auto r = app::issue_command(s, {.player = 1, .order = std::move(what)});
        INFO(r.message);
        REQUIRE(r.ok());
        s.undo.observe(s);
    }
    // What `viewer` is shown of the fleets of the second person: by the map, by the lists and by the fleets' boxes,
    // and whether a talk offers to demand that they go.
    std::string seen(std::uint16_t viewer = 0) {
        s.viewer = viewer;
        const sim::ViewOptions options = app::session_view_options(s);
        const auto map = app::session_galaxy_view(s);
        REQUIRE(map.has_value());
        std::string out;
        const auto add = [&out](auto... values) { ((out += std::to_string(static_cast<int>(values)) + " "), ...); };
        for (const sim::FleetSight& f : map->fleets) {
            if (f.owner != 1) {
                continue;
            }
            add(f.spot, f.star, f.x, f.y, f.ships, f.line_to, f.eta, f.route_to, f.route_eta, f.goal_hidden,
                f.counts.by_hull[0], f.counts.by_hull[1], f.counts.transports);
            // The two ways between a number of the view and a slot agree.
            const auto slot = save::slot_of_fleet(*s.save, f);
            REQUIRE(slot.has_value());
            const auto back = save::fleet_of_slot(*s.save, *map, *slot);
            REQUIRE(back.has_value());
            CHECK(&map->fleets[*back] == &f);
            add(*slot);
            out += f.head_name + " / ";
        }
        const auto fleets = save::to_fleets_view(*s.save, viewer, "test", options);
        REQUIRE(fleets.has_value());
        add(fleets->own_ships);
        for (std::size_t icon = 0; icon < fleets->icons.size(); ++icon) {
            const auto box = save::to_fleet_panel_view(*s.save, viewer, icon, "test", options);
            REQUIRE(box.has_value());
            if (box->owner == 1) {
                add(box->first_mode, box->star, box->transit_star, box->transit_eta, box->takes_orders);
                for (const sim::FleetsShip& ship : box->ships) {
                    add(ship.slot, ship.kind, ship.hull);
                }
                out += "/ ";
            }
        }
        if (viewer == 0) {
            const auto talk = save::to_audience_view(*s.save, 0, 1, app::play_rules(s)->diplomacy,
                                                     app::play_rules(s)->research, "test", options);
            REQUIRE(talk.has_value());
            add(talk->offers.demand[kRemoveFleet]);
        }
        return out;
    }
    // Writes the game with its journal and reads both, as a save does.
    void save_and_load() {
        const auto bytes = save::serialize_save(*s.save, "test");
        REQUIRE(bytes.has_value());
        auto read = save::parse_save(*bytes, "test");
        REQUIRE(read.has_value());
        CHECK(read->gone_ships.empty());
        save::Sidecar kept;
        kept.remake_version = "1.0.0";
        kept.rules_hash = kept.save_sha256 = std::string(64, '0');
        kept.journal = s.journal;
        const auto text = save::serialize_sidecar(kept);
        REQUIRE(text.has_value());
        const auto sidecar = save::parse_sidecar(*text);
        REQUIRE(sidecar.has_value());
        s.journal = sidecar->journal;
        save::restore_gone_ships(*read, s.journal);
        s.save = std::make_shared<const save::SaveFile>(std::move(*read));
    }
};

}  // namespace

TEST_CASE("seats: ships another person has scrapped stay on the map until the turn runs", "[app][hotseat]") {
    Game g;
    g.put(g.ships[0], g.theirs);
    g.put(g.ships[1], g.theirs);
    const std::string before = g.seen(), own_before = g.seen(1);
    REQUIRE(before.ends_with(" 1 "));  // the demand to remove them is offered

    g.order(sim::ScrapShips{.ships = {g.ships[0]}});
    REQUIRE(g.s.save->ships[g.ships[0]].mode == save::kShipFreeMode);
    CHECK(g.seen() == before);
    CHECK(g.seen(1) != own_before);  // their owner sees his order
    // The other one goes as well, after it was sent home first.
    g.order(sim::MoveShips{.ships = {g.ships[1]}, .star = static_cast<std::uint8_t>(g.own)});
    g.order(sim::ScrapShips{.ships = {g.ships[1]}});
    CHECK(g.seen() == before);

    // The demand itself does not tell it either.
    auto state = save::to_turn_state(*g.s.save, "test");
    REQUIRE(state.has_value());
    const auto demanded =
        sim::apply_command(*state, *app::play_rules(g.s),
                           {.player = 0, .order = sim::Demand{.other = 1, .kind = kRemoveFleet}, .consent = true});
    INFO(demanded.message);
    CHECK(demanded.ok());

    SECTION("a save keeps it") {
        g.save_and_load();
        CHECK(g.seen() == before);
        CHECK(g.s.save->gone_ships.size() == 2);
        // Without a journal (an original save) nobody knows it.
        auto bare = std::make_shared<save::SaveFile>(*g.s.save);
        save::restore_gone_ships(*bare, {});
        CHECK(bare->gone_ships.empty());
        // The orders of an earlier turn count no more.
        ++bare->header.stardate_x10;
        save::restore_gone_ships(*bare, g.s.journal);
        CHECK(bare->gone_ships.empty());
    }
    SECTION("taken back") {
        g.s.viewer = 1;
        for (int k = 0; k < 3; ++k) {
            REQUIRE(g.s.undo.take_back(g.s).has_value());
        }
        CHECK(g.s.save->gone_ships.empty());
        CHECK(g.seen() == before);
        CHECK(g.seen(1) == own_before);
    }
}

TEST_CASE("seats: transports another person has unloaded stay on the map until the turn runs", "[app][hotseat]") {
    Game g;
    g.put(g.ships[2], g.own);
    g.edit([&](sim::TurnState& t) { t.colonies.w16(g.colony, 0x130, 0); });  // room in the barracks
    const std::string before = g.seen(), own_before = g.seen(1);
    g.order(sim::UnloadTransports{.colony = g.colony, .ships = {g.ships[2]}});
    REQUIRE(g.s.save->ships[g.ships[2]].mode == save::kShipFreeMode);
    CHECK(g.seen() == before);
    CHECK(g.seen(1) != own_before);
    g.save_and_load();
    CHECK(g.seen() == before);
}

TEST_CASE("seats: a ship scrapped between two stars flies on for the others", "[app][hotseat]") {
    for (const bool reached : {false, true}) {  // with the technology it still takes orders: its goal is a secret
        INFO(reached);
        Game g;
        g.edit([&](sim::TurnState& t) {
            t.ships.w8(g.ships[0], kShipMode, 1);
            t.ships.w16(g.ships[0], kShipStar, 500 + g.theirs);
            t.ships.w8(g.ships[0], kShipTurns, 3);
            t.ships.w16(g.ships[0], kShipX, t.stars.u16(g.theirs, kStarX) + 7);
            t.ships.w16(g.ships[0], kShipY, t.stars.u16(g.theirs, kStarY));
            t.players.w8(1, kTechnology, reached ? 3 : 0);
        });
        const std::string before = g.seen();
        g.order(sim::ScrapShips{.ships = {g.ships[0]}});
        CHECK(g.seen() == before);
        // A save does not hold the goal of such a ship any more: the ship stays, its goal is not shown.
        g.save_and_load();
        CHECK((g.seen() == before) == reached);
        const auto map = app::session_galaxy_view(g.s);
        REQUIRE(map.has_value());
        CHECK(save::fleet_of_slot(*g.s.save, *map, g.ships[0]).has_value());
    }
}

TEST_CASE("seats: Classic and a game of one person show no ship that is gone", "[app][hotseat]") {
    Game classic(save::SidecarMode::classic);
    classic.put(classic.ships[0], classic.theirs);
    const std::string before = classic.seen();
    classic.order(sim::ScrapShips{.ships = {classic.ships[0]}});
    CHECK(classic.seen() != before);

    Game one;
    auto alone = std::make_shared<save::SaveFile>(*one.s.save);
    save::set_game_mode(*alone, save::GameMode::single);
    one.s.save = std::move(alone);
    one.order(sim::ScrapShips{.ships = {one.ships[0]}});
    CHECK(one.s.save->gone_ships.empty());
}

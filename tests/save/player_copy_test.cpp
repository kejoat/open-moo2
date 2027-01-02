// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The copy of a game for one person (#1567, docs/design/player-copy.md) without data of the original: what his views
// show is the same from the copy as from the game, nothing he may not know changes a byte of it, and the orders that
// can be taken back do the same to both. The screens themselves are compared in tests/app/player_copy_data_test.cpp.
#include "openmoo2/save/player_copy.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <functional>
#include <iostream>
#include <map>
#include <set>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "../../src/save/src/player_copy_rules.hpp"
#include "../new_game_input.hpp"
#include "openmoo2/content/paths.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/build_screen.hpp"
#include "openmoo2/save/colonies_list.hpp"
#include "openmoo2/save/colony_panel.hpp"
#include "openmoo2/save/colony_state.hpp"
#include "openmoo2/save/fields.hpp"
#include "openmoo2/save/fleets.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/leaders_screen.hpp"
#include "openmoo2/save/links.hpp"
#include "openmoo2/save/map_values.hpp"
#include "openmoo2/save/message_queue.hpp"
#include "openmoo2/save/names.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/planets_list.hpp"
#include "openmoo2/save/races_screen.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/fleet_details.hpp"
#include "openmoo2/sim/galaxy_settings.hpp"
#include "openmoo2/sim/info_view.hpp"
#include "openmoo2/sim/map_overlay.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/sim/summary_messages.hpp"
#include "openmoo2/sim/turn.hpp"
#include "wide_game.hpp"

using namespace openmoo2;

namespace {

constexpr std::size_t kMet = 0x584, kTreaty = 0x627, kLore = 0xE75, kSeesAll = 0x8BA;
constexpr std::size_t kShipKind = 0x11, kShipOwner = 0x63, kShipMode = 0x64;
constexpr std::uint32_t kSeed = 0x0515'6700;

const sim::TurnRules& rules() {
    static const sim::TurnRules r = test::turn_rules();
    return r;
}
// The value of a view, or a failure that says why there is none.
template <class T>
T must(Expected<T, save::SaveError> value) {
    INFO((value ? std::string{} : value.error().message));
    REQUIRE(value.has_value());
    return std::move(*value);
}
sim::ViewOptions options() {
    return {.cloaked_ships_stay_hidden = true,
            .count_seen_ships = true,
            .orders_of_others_hidden = true,
            .unmet_hidden = true};
}

save::Bytes bytes_of(const save::SaveFile& game) {
    auto bytes = save::serialize_save(game);
    REQUIRE(bytes.has_value());
    return std::move(*bytes);
}
save::SaveFile copy_of(const save::SaveFile& game, sim::PlayerId person) {
    auto copy = save::copy_for(game, person, options());
    INFO((copy ? std::string{} : copy.error().message));
    REQUIRE(copy.has_value());
    return std::move(*copy);
}

// The first places in which two images of the same layout differ, with the record they lie in.
std::string differences(const save::SaveFile& like, const save::Bytes& a, const save::Bytes& b) {
    const save::SaveLayout l = save::SaveLayout::of(like);
    struct Part {
        const char* name;
        std::size_t at, size;
    };
    const std::array<Part, 8> parts{{{"header", 0, save::kHeaderSize},
                                     {"colony", save::kColonyOffset, l.colony_size()},
                                     {"planet", l.at(save::kPlanetOffset), save::kPlanetSize},
                                     {"star", l.star_offset(), l.star_size()},
                                     {"leader", l.star_gap_offset(), save::copy_rules::kLeaderBytes},
                                     {"empire", l.at(save::kPlayerOffset), l.player_size()},
                                     {"ship", l.at(save::kShipOffset), save::kShipSize},
                                     {"tail", l.tail_offset(), a.size()}}};
    std::string out = a.size() == b.size() ? "" : "other sizes";
    int found = 0;
    for (std::size_t i = 0; i < std::min(a.size(), b.size()) && found < 12; ++i) {
        if (a[i] == b[i]) {
            continue;
        }
        ++found;
        const auto part = std::ranges::find_if(parts.rbegin(), parts.rend(), [i](const Part& p) { return p.at <= i; });
        out += std::format("\n  {} {} +0x{:X}: {} / {}", part->name, (i - part->at) / part->size,
                           (i - part->at) % part->size, a[i], b[i]);
    }
    return out;
}

// ---- games ----

struct Setup {
    std::size_t humans = 2;
    std::uint8_t players = 5, size = 1, level = 1;
    std::vector<std::string> galaxy{};
    bool room = false;  // opt.newgame.room_for_ships
};

save::SaveFile new_game(const Setup& with) {
    constexpr std::array<sim::HumanSetup, 4> kHumans{{{5, 0}, {2, 3}, {7, 1}, {11, 6}}};
    sim::NewGameSettings s;
    s.players = with.players;
    s.galaxy_size = with.size;
    s.tech_level = with.level;
    const auto humans = std::span{kHumans}.first(with.humans);
    auto input = test::make_input(s, kSeed, test::plain_picks(), humans);
    input.room_for_ships = with.room;
    if (!with.galaxy.empty()) {
        static const sim::GalaxyInputs inputs = test::synthetic_inputs();
        auto gs = sim::new_game_galaxy_settings(s, input.start, test::rules().leaders, kSeed);
        gs.options = sim::galaxy_options_from(with.galaxy);
        const auto galaxy = sim::generate_galaxy(test::rules().galaxy, inputs, gs);
        REQUIRE(galaxy.has_value());
        input.galaxy = *galaxy;
    }
    auto built = save::build_new_game_save(input, "copy");
    INFO((built ? std::string{} : built.error().message));
    REQUIRE(built.has_value());
    return std::move(*built);
}

sim::TurnState state_of(const save::SaveFile& game) {
    auto state = save::to_turn_state(game, "copy");
    INFO((state ? std::string{} : state.error().message));
    REQUIRE(state.has_value());
    return std::move(*state);
}
void store(save::SaveFile& game, const sim::TurnState& state) {
    const auto error = save::apply_turn_state(game, state, "copy");
    INFO((error ? error->message : std::string{}));
    REQUIRE_FALSE(error.has_value());
}

// Every order of this list can be taken back (app/src/undo.cpp), so a guest's program may carry it out on its copy.
std::vector<sim::Command> orders_for(const sim::TurnState& state, std::uint16_t me, std::uint32_t roll) {
    std::vector<sim::Command> out;
    const auto add = [&](auto order) { out.push_back({.player = me, .order = std::move(order)}); };
    add(sim::SetTaxRate{.percent = static_cast<std::uint8_t>(10 * (roll % 6))});
    for (int field = 1; field < 83; field += 7) {
        for (int app = 1 + static_cast<int>(roll % 5); app < 212; app += 5) {
            add(sim::ChooseResearch{.field = static_cast<std::uint8_t>(field), .app = static_cast<std::uint16_t>(app)});
        }
    }
    for (int c = 0; c < state.num_colonies; ++c) {
        const auto colony = static_cast<std::uint16_t>(c);
        const bool his = state.colonies.i8(c, 0) == static_cast<int>(me);
        if (!his && c % 3 != 0) {
            continue;  // also some that are not his: refused, with the same reason
        }
        for (const int item : {-50, -51, 1 + static_cast<int>(roll % 48), 7, 20, -2, -15, -7}) {
            sim::SetBuildQueue queue{.colony = colony};
            queue.items[0] = static_cast<std::int16_t>(item);
            queue.items[1] = item == -2 ? std::int16_t{-1} : std::int16_t{-2};
            add(queue);
        }
        add(sim::BuyProduction{.colony = colony});
        for (std::uint8_t job = 0; job < 3; ++job) {
            add(sim::MoveColonists{.colony = colony, .pop = static_cast<std::uint8_t>(roll % 4), .job = job});
        }
        add(sim::SellBuilding{.colony = colony, .building = static_cast<std::uint8_t>(1 + roll % 48)});
    }
    for (int s = 0; s < state.num_ships; ++s) {
        if (state.ships.i8(s, kShipOwner) != static_cast<int>(me) || state.ships.u8(s, kShipMode) > 2) {
            continue;
        }
        const auto ship = static_cast<std::uint16_t>(s);
        for (std::uint32_t k = 0; k < 6; ++k) {
            const auto star = (roll * 7 + k * 11 + ship) % static_cast<std::uint32_t>(state.num_stars);
            add(sim::MoveShips{.ships = {ship}, .star = static_cast<std::uint8_t>(star)});
        }
        add(sim::RenameShip{.ship = ship, .name = std::format("Name {}", s % 50)});
        if (s % 5 == 0) {
            add(sim::ScrapShips{.ships = {ship}});
        }
    }
    for (int star = 0; star < state.num_stars; star += 3) {
        add(sim::RelocateShips{.from = static_cast<std::int16_t>(star),
                               .to = static_cast<std::int16_t>((star + static_cast<int>(roll)) % state.num_stars)});
        add(sim::EngageStar{.star = static_cast<std::uint8_t>(star)});
    }
    for (int e = 0; e < state.num_players; ++e) {
        const auto other = static_cast<std::uint8_t>(e);
        add(sim::ToggleIgnore{.other = other});
        add(sim::SetSpyMode{.other = other, .mode = static_cast<std::uint8_t>(roll % 3)});
        add(sim::SendSpies{.from = static_cast<std::uint8_t>(me), .to = other, .count = 1});
    }
    add(sim::ScrapFreighters{.count = 1});
    return out;
}

// One turn: every human does what he can, then the turn runs.
void play_turn(save::SaveFile& game, int turn) {
    for (const save::Seat& seat : save::living_seats(game)) {
        sim::TurnState state = state_of(game);
        sim::take_seat(state, rules(), seat.empire);
        for (const sim::Command& order :
             orders_for(state, seat.empire, static_cast<std::uint32_t>(turn * 5 + seat.empire * 3))) {
            if (!std::holds_alternative<sim::ScrapShips>(order.order)) {
                (void)sim::apply_command(state, rules(), order);
            }
        }
        store(game, state);
    }
    sim::TurnState state = state_of(game);
    const sim::TurnReport report = sim::run_turn(state, rules());
    INFO("turn " << turn << ": " << report.error);
    REQUIRE(report.ok);
    store(game, state);
    save::clear_turn_done(game);
    save::clear_news_shown(game);
}

void meet(save::SaveFile& game, std::size_t a, std::size_t b, std::uint8_t treaty) {
    for (const auto& [p, q] : {std::pair{a, b}, std::pair{b, a}}) {
        sim::set_empire_u8(game.players[p].raw, kMet, q, 1);
        sim::set_empire_u8(game.players[p].raw, kTreaty, q, treaty);
    }
}

// Ships of the others over the capital of the first human: one damaged, one with orders, one between two stars; and a
// colony of another empire at a star he has explored, with buildings, and one at a star he has not seen.
void visitors(save::SaveFile& game) {
    sim::TurnState s = state_of(game);
    const int home = s.planets.u8(s.players.u16(0, 0x29), 2);
    const int x = s.stars.u16(home, 0x0F), y = s.stars.u16(home, 0x11);
    int moved = 0;
    for (int i = 0; i < s.num_ships && moved < 6; ++i) {
        const int owner = s.ships.i8(i, kShipOwner);
        if (owner < 1 || owner > 3 || s.ships.u8(i, kShipMode) != 0) {
            continue;
        }
        ++moved;
        s.ships.w16(i, 0x65, home);
        s.ships.w16(i, 0x67, x);
        s.ships.w16(i, 0x69, y);
        if (moved % 3 == 1) {
            s.ships.w8(i, kShipKind, 0);
            s.ships.w8(i, 0x16, 2);
            s.ships.w16(i, 0x1C, 3);
            s.ships.w8(i, 0x1E, 4);
            s.ships.w16(i, 0x7B, 1);
        } else if (moved % 3 == 2) {
            s.ships.w8(i, kShipMode, 2);
            s.ships.w16(i, 0x65, 1000 + (home + 1) % s.num_stars);
            s.ships.w8(i, 0x6D, 3);
        } else {
            s.ships.w8(i, kShipMode, 1);
            s.ships.w16(i, 0x65, 500 + home);
            s.ships.w16(i, 0x67, x > 40 ? x - 25 : x + 25);
            s.ships.w8(i, 0x6D, 2);
        }
    }
    REQUIRE(moved > 3);
    int settled = 0;
    for (int p = 0; p < s.num_planets && settled < 4; ++p) {
        const int star = s.planets.u8(p, 2);
        const bool seen = s.stars.mask_has(star, 0x33, 0);
        if (s.planets.u16(p, 0) != 0xFFFF || s.planets.u8(p, 4) != 3 || s.stars.mask(star, 0x38) != 0 ||
            seen != (settled % 2 == 0)) {
            continue;
        }
        const int owner = 2 + settled / 2, like = s.planets.u16(s.players.u16(owner, 0x29), 0), slot = s.num_colonies++;
        for (int b = 0; b < s.colonies.record_size(); ++b) {
            s.colonies.w8(slot, b, s.colonies.u8(like, b));
        }
        s.colonies.w16(slot, 2, p);
        s.colonies.w8(slot, 0x136 + 8, 1);
        s.colonies.w8(slot, 0x136 + 3, 1);
        s.planets.w16(p, 0, slot);
        s.stars.add_to_mask(star, 0x38, 1 << owner);
        s.stars.add_to_mask(star, 0x33, 1 << owner);
        ++settled;
    }
    REQUIRE(settled == 4);
    store(game, s);
}

// He sits down: what the program does before his screens open.
save::SaveFile seated(const save::SaveFile& game, std::uint16_t person) {
    save::SaveFile out = game;
    sim::TurnState state = state_of(out);
    sim::take_seat(state, rules(), person);
    store(out, state);
    save::show_whole_galaxy(out);
    return out;
}

// The games the tests look at, by name. Played, so that there are explored stars, new colonies and ships on their way.
const std::map<std::string, save::SaveFile>& games() {
    static const std::map<std::string, save::SaveFile> kGames = [] {
        std::map<std::string, save::SaveFile> out;
        save::SaveFile game = new_game({});
        for (int turn = 0; turn < 12; ++turn) {
            play_turn(game, turn);
        }
        out["twelve turns"] = game;
        for (int turn = 12; turn < 45; ++turn) {
            play_turn(game, turn);
        }
        out["forty-five turns"] = game;
        out["ships and colonies of strangers"] = game;
        visitors(out["ships and colonies of strangers"]);
        save::SaveFile friends = game;
        meet(friends, 0, 1, 2);
        meet(friends, 0, 2, 4);
        meet(friends, 1, 2, 1);
        meet(friends, 2, 3, 5);
        friends.players[2].raw[0x63F] = 1;  // empire 2 pays the first human
        friends.players[2].raw[0x31] = 40;
        out["allies, a war, a tribute"] = friends;
        visitors(friends);
        save::SaveFile lore = friends;
        lore.players[0].raw[kLore] = 1;
        lore.players[1].raw[kSeesAll] = 1;
        out["an officer who knows the galaxy, a race that sees all"] = lore;
        out["13 empires"] = test::many_empires(game);
        for (std::size_t e = 8; e < 13; ++e) {
            meet(out["13 empires"], 0, e, e == 9 ? 2 : 0);
        }
        save::SaveFile large = new_game({.humans = 4, .players = 8, .size = 3, .galaxy = {"opt.galaxy.triple_stars"}});
        for (int turn = 0; turn < 6; ++turn) {
            play_turn(large, turn);
        }
        out["the most stars"] = large;
        save::SaveFile roomy = new_game({.players = 8, .size = 3, .galaxy = {"opt.galaxy.triple_stars"}, .room = true});
        REQUIRE(save::SaveLayout::of(roomy).more_room());
        for (int turn = 0; turn < 6; ++turn) {
            play_turn(roomy, turn);
        }
        out["room for 2000 ships"] = roomy;
        return out;
    }();
    return kGames;
}

// ---- what he sees, as text ----

class Text {
public:
    template <class... T>
    void line(std::string_view what, const T&... values) {
        out_ += what;
        (add(values), ...);
        out_ += '\n';
    }
    [[nodiscard]] const std::string& str() const { return out_; }

private:
    void add(const std::string& s) { out_ += " '" + s + "'"; }
    template <class T>
        requires(std::is_arithmetic_v<T> || std::is_enum_v<T>)
    void add(T v) {
        out_ += ' ' + std::to_string(static_cast<long long>(v));
    }
    template <class T>
    void add(const std::vector<T>& list) {
        for (const auto& v : list) {
            add(static_cast<T>(v));
        }
        out_ += " |";
    }
    template <class T, std::size_t N>
    void add(const std::array<T, N>& list) {
        for (const T& v : list) {
            add(v);
        }
    }
    std::string out_{};
};

void add_counts(Text& t, const sim::FleetCounts& c) {
    t.line("   ships", c.by_hull, c.colony_ships, c.transports, c.outpost_ships);
}

// The map, the star boxes, the small maps and the lists. Names the player does not know stand in a view of the whole
// game beside the sign that hides them, so they are left out here.
std::string seen_by(const save::SaveFile& game, sim::PlayerId me) {
    Text t;
    const auto state = save::to_game_state(game, "copy");
    INFO((state ? std::string{} : state.error().message));
    REQUIRE(state.has_value());
    const sim::GalaxyView map = sim::galaxy_view(*state, me, options());
    t.line("map", map.width, map.height, map.stardate_x10, map.hyperspace_flux, map.nebulae.size());
    for (std::size_t s = 0; s < map.stars.size(); ++s) {
        const sim::StarSight& v = map.stars[s];
        t.line("star", s, v.name_tone == sim::NameTone::hidden ? std::string{"?"} : v.name, v.x, v.y, v.size,
               v.spectral, v.name_tone, v.owner_colour, v.explored, v.wormhole_to, v.relocation_to,
               v.foreign_unexplored, v.promised_to_colour, v.gate_first, v.gate_second, v.outposts_only);
        for (const sim::StarShare& share : v.shares) {
            t.line("  share", share.colour, share.colonies);
        }
        auto box = save::to_star_system_view(game, static_cast<std::uint16_t>(s), me, "copy", options());
        REQUIRE(box.has_value());
        sim::fill_system_fleets(*box, map);
        t.line("  box", box->explored, box->monster_guard, box->owner_known, box->star_class);
        if (!box->explored) {
            continue;
        }
        t.line("  explored", box->gate_first_empires, box->gate_second_empires, box->wormhole,
               box->wormhole_end_explored, box->wormhole_end_explored ? box->wormhole_end_name : std::string{});
        for (const sim::SystemSlot& p : box->slots) {
            t.line("  planet", p.present, p.planet_type, p.kind, p.size, p.colony, p.owner, p.owner_colour, p.own,
                   p.outpost, p.gravity, p.richness, p.special, p.population, p.max_population, p.owner_race,
                   sim::sees_buildings(*box) ? p.special_buildings : std::vector<std::uint8_t>{});
        }
        for (const sim::SystemFleet& f : box->fleets) {
            t.line("  fleet", f.owner, f.picture, f.head_name);
            add_counts(t, f.counts);
        }
    }
    // The order of two fleets at one place can depend on a hidden ship of the first one, which the copy does not have.
    std::vector<std::string> fleets_seen;
    for (const sim::FleetSight& f : map.fleets) {
        Text one;
        one.line("fleet", f.owner, f.picture, f.spot, f.star, f.x, f.y, f.ships, f.head_name, f.line_to, f.eta,
                 f.route_to, f.route_eta, f.order_eta, f.goal_hidden, f.range);
        add_counts(one, f.counts);
        fleets_seen.push_back(one.str());
    }
    std::ranges::sort(fleets_seen);
    for (const std::string& fleet : fleets_seen) {
        t.line(fleet);
    }
    const sim::MapOverlayView overlay = sim::map_overlay_view(*state, map);
    t.line("overlay", overlay.supply, overlay.ship_range, overlay.viewer_colour);

    const auto fleets = save::to_fleets_view(game, me, "copy", options());
    REQUIRE(fleets.has_value());
    auto with_details = *fleets;
    sim::TurnState turn = state_of(game);
    sim::fill_fleet_details(with_details, turn, rules(), options().unmet_hidden);
    std::vector<std::string> ships_seen;
    for (const auto& ships : with_details.ships) {
        for (const sim::FleetsShip& ship : ships) {
            Text one;
            // The damage bar shows a share, not the points.
            one.line("ship", ship.slot, ship.owner, ship.colour, ship.picture, ship.hull, ship.name, ship.kind,
                     ship.armed, ship.max_hits > 0 ? ship.hits * 1000 / ship.max_hits : 0);
            ships_seen.push_back(one.str());
        }
    }
    std::ranges::sort(ships_seen);
    for (const std::string& ship : ships_seen) {
        t.line(ship);
    }
    const auto planets = save::to_planets_list_view(game, me, rules().economy, "copy", options());
    REQUIRE(planets.has_value());
    for (const sim::PlanetsListPlanet& p : planets->planets) {
        t.line("row", p.planet, p.star, p.name, p.climate, p.size, p.gravity, p.richness, p.food, p.max_population,
               p.minerals, p.special, p.colony_owner, p.colony_colour, p.colony_label, p.guarded, p.guard_owner,
               p.enemy_present, p.in_range);
    }
    for (const sim::PlanetsMapStar& s : planets->stars) {
        t.line("small", s.x, s.y, s.marker, s.home_colour, s.explored,
               s.explored || s.home_colour >= 0 ? s.name : std::string{});
    }
    for (const sim::PlanetsListShip& s : planets->ships) {
        t.line("settler", s.slot, s.kind, s.star, s.colonise_planet, s.free, s.name, s.eta, s.blocked);
    }
    const auto colonies = save::to_colonies_list_view(game, me, rules().economy, "copy", options());
    REQUIRE(colonies.has_value());
    for (const sim::ColoniesListRow& r : colonies->rows) {
        t.line("colony", r.colony, r.planet_name, r.max_population, r.growth, r.blockaded, r.item, r.item_label,
               r.turns, r.buyable, r.food, r.industry, r.science, r.bc, r.morale, r.event, r.distance);
        for (const sim::PopSight& p : r.view.pops) {
            t.line("  one", p.race, p.job, p.empire, p.kind);
        }
    }
    // His colonies: what can be built, how long it takes, the numbers of the panel; and the facts of every known
    // planet.
    for (std::uint16_t c = 0; c < game.colonies.size(); ++c) {
        if (!game.colonies[c].used() || game.colonies[c].owner != me) {
            continue;
        }
        const auto p = must(save::to_colony_panel_view(game, rules().economy, c, me, "copy", {}));
        t.line("panel", c, p.star_name, p.planet_numeral, p.focus, p.settled, p.blockaded, p.plague, p.boom, p.growth,
               p.employed, p.morale, p.grows_food, p.marines, p.armour, p.officer_name, p.officer_turns, p.autobuild,
               p.head.item, p.head.label, p.head.cost, p.head.progress, p.head.turns, p.buyable);
        for (const sim::PanelPlanet& planet : p.planets) {
            t.line("  planet", planet.present, planet.planet, planet.kind, planet.planet_type, planet.size,
                   planet.gravity, planet.richness, planet.max_population, planet.colony, planet.owner, planet.outpost,
                   planet.population, planet.owner_race, planet.owner_colour);
        }
        if (game.colonies[c].raw[6] != 0) {
            continue;
        }
        const auto b = must(save::to_build_screen_view(game, rules(), me, c, "copy"));
        t.line("build", b.star_name, b.planet_numeral, b.bought, b.treasury, b.max_population, b.industry,
               b.industry_upkeep, b.progress, b.building_ids, b.building11_listed, b.free_planets, b.free_ship_records,
               b.refit_known, b.titan_known, b.largest_hull_known);
        for (const std::string& design : b.design_names) {
            t.line("  design", design);
        }
        for (const auto& [code, ship] : b.ship_names) {
            t.line("  ship", code, ship);
        }
    }
    for (std::uint16_t p = 0; p < game.planet_count; ++p) {
        const bool known = p < game.planets.size() && game.planets[p].star < map.stars.size() &&
                           (map.stars[game.planets[p].star].explored || game.players[me].raw[kLore] != 0 ||
                            game.players[me].raw[kSeesAll] != 0);
        if (known && game.planets[p].kind == 3) {
            const auto facts = must(save::to_planet_facts(game, me, p, rules().economy, "copy", options()));
            t.line("facts", p, facts.max_population);
        }
    }
    const auto leaders = save::to_leaders_view_after(game, me, rules(), {}, "copy", sim::kNoLeaderStar,
                                                     save::WaitingHeroes::hidden, options());
    REQUIRE(leaders.has_value());
    for (const auto& kind : leaders->rows) {
        for (const sim::LeaderRow& r : kind) {
            t.line("leader", r.record, r.status, r.timer, r.level, r.cost, r.upkeep, r.name, r.title, r.place);
        }
    }
    for (std::size_t s = 0; s < leaders->stars.size(); ++s) {
        t.line("leaders star", s, leaders->stars[s].map.marker, leaders->stars[s].leader, leaders->stars[s].leader_eta);
    }
    for (const sim::MessageRecord& m : save::queued_messages(game, static_cast<int>(me))) {
        t.line("message", m);
    }
    return t.str();
}

// The races screen; of an empire he has not met it shows who it is and nothing else.
std::string races_text(const sim::RacesView& v) {
    Text t;
    t.line("me", v.viewer_race, v.spies_home, v.difficulty, v.sees_all, v.spy_attack, v.spy_defence);
    for (const sim::RaceRow& r : v.rows) {
        t.line("race", r.empire, r.race, r.colour, r.eliminated, r.contact, r.leader);
        if (r.contact && !r.eliminated) {
            t.line("  met", r.attitude, r.treaty, r.trade, r.trade_bc, r.research, r.research_rp, r.tribute_paid,
                   r.tribute_taken, r.spies, r.spy_mode, r.ignored);
        }
    }
    return t.str();
}

// The screen INFO: the graph draws the history alone, the statistics print the traits alone.
sim::InfoView info_of(const save::SaveFile& game, sim::PlayerId me) {
    sim::InfoView v = sim::make_info_view(state_of(game), me, save::queued_messages(game, static_cast<int>(me)));
    for (sim::InfoEmpire& e : v.graph_empires) {
        e.picks = {};
    }
    for (sim::InfoEmpire& e : v.stat_empires) {
        e.history = {};
    }
    return v;
}

// A talk without what only the computer that decides can list: the systems and the pairs of an exchange, which hang on
// the supply range and the research of the other side (docs/design/player-copy.md).
// Of the empires a demand can be about, those he has met and who are still there: contact is mutual in a played game,
// not in every save made by hand.
std::string talk_text(const save::SaveFile& game, sim::PlayerId me, sim::AudienceView v) {
    std::ranges::sort(v.offers.demand_techs);
    std::ranges::sort(v.offers.gift_techs);
    v.enabled[static_cast<std::size_t>(sim::AudienceEntry::exchange_tech)] = false;
    v.offers.gift[3] = false;
    for (const std::size_t open : {std::size_t{0}, std::size_t{1}, std::size_t{2}, std::size_t{7}}) {
        v.offers.demand[open] = false;
    }
    Text t;
    t.line("talk", v.empire, v.race, v.colour, v.race_name, v.leader, v.talks, v.dislikes, v.refusal_message, v.enabled,
           v.treaty_enabled, v.break_enabled, v.entry_count);
    t.line("demand", v.offers.demand, v.offers.demand_techs);
    for (auto& empires : v.offers.demand_empires) {
        std::erase_if(empires, [&](std::uint8_t e) {
            return sim::empire_u8(game.players[me].raw, kMet, e) == 0 || game.players[e].raw[0x24] != 0;
        });
        t.line("  about", empires);
    }
    t.line("gift", v.offers.gift, v.offers.gift_money);
    return t.str();
}

// The first lines in which two texts differ.
std::string first_differences(const std::string& a, const std::string& b) {
    std::string out;
    std::size_t i = 0, j = 0;
    for (int found = 0; (i < a.size() || j < b.size()) && found < 6;) {
        const std::string left = a.substr(i, a.find('\n', i) - i), right = b.substr(j, b.find('\n', j) - j);
        if (left != right) {
            out += "\n  game: " + left + "\n  copy: " + right;
            ++found;
        }
        i = std::min(a.size(), i + left.size() + 1);
        j = std::min(b.size(), j + right.size() + 1);
    }
    return out;
}

template <class Do>
void for_everybody(Do what) {
    for (const auto& [name, game] : games()) {
        for (const save::Seat& seat : save::living_seats(game)) {
            DYNAMIC_SECTION(name << ", empire " << seat.empire) {
                what(game, seat.empire);
            }
        }
    }
}

}  // namespace

TEST_CASE("player copy: every rule has a name and a reason", "[save][copy]") {
    for (const save::copy_rules::List& list : save::copy_rules::kLists) {
        for (const save::copy_rules::Field& f : list.fields) {
            INFO(list.record << " +0x" << std::hex << f.at);
            CHECK_FALSE(std::string_view{f.name}.empty());
            CHECK_FALSE(std::string_view{f.why}.empty());
        }
    }
}

namespace {

// Everybody sees the same from his copy as from the game.
void sees_the_same(const save::SaveFile& game, std::uint16_t me) {
    const save::SaveFile whole = seated(game, me);
    const save::SaveFile copy = copy_of(whole, me);
    CHECK(first_differences(seen_by(whole, me), seen_by(copy, me)) == "");

    const auto& r = rules();
    CHECK(must(save::to_map_values(whole, me, r.research)) == must(save::to_map_values(copy, me, r.research)));
    const auto races = must(save::to_races_view(whole, me, r.economy, r.research, r.diplomacy, r.espionage));
    const auto races_copy = must(save::to_races_view(copy, me, r.economy, r.research, r.diplomacy, r.espionage));
    CHECK(first_differences(races_text(races), races_text(races_copy)) == "");
    for (const sim::RaceRow& row : races.rows) {
        INFO("report about empire " << static_cast<int>(row.empire));
        if (row.contact && !row.eliminated) {
            CHECK(must(save::to_report_view(whole, row.empire)) == must(save::to_report_view(copy, row.empire)));
        }
    }
    // The menus of a talk, with the luck of the game, which picks their words.
    save::SaveFile lucky = copy;
    lucky.header.rng_seed = whole.header.rng_seed;
    for (const sim::RaceRow& row : races.rows) {
        INFO("talk with empire " << static_cast<int>(row.empire));
        if (row.contact && !row.eliminated) {
            const auto a = must(save::to_audience_view(whole, me, row.empire, r, "copy", options()));
            const auto b = must(save::to_audience_view(lucky, me, row.empire, r, "copy", options()));
            CHECK(first_differences(talk_text(whole, me, a), talk_text(whole, me, b)) == "");
        }
    }
    CHECK(info_of(whole, me) == info_of(copy, me));
    const auto offer = must(save::to_leader_offer_view(whole, me, r.economy, r.leaders));
    CHECK(offer.has_value() == must(save::to_leader_offer_view(copy, me, r.economy, r.leaders)).has_value());
}

// It does not matter who sat there last, a copy of a copy is the same, and a copy is a sound game.
void is_sound(const save::SaveFile& game, std::uint16_t me) {
    const save::Bytes copy = bytes_of(copy_of(seated(game, me), me));
    const auto other = static_cast<std::uint16_t>((me + 1) % game.player_count);
    // Only the marks "the reports are through" may move when somebody sits down; they are not compared here.
    save::SaveFile elsewhere = game;
    save::set_current_player(elsewhere, other);
    save::SaveFile here = game;
    save::set_current_player(here, me);
    const save::Bytes one = bytes_of(copy_of(elsewhere, me)), two = bytes_of(copy_of(here, me));
    CHECK(differences(game, one, two) == "");
    const save::SaveFile first = copy_of(game, me);
    CHECK(differences(game, bytes_of(copy_of(first, me)), bytes_of(first)) == "");
    // A copy is a sound game: it can be read again.
    CHECK(save::parse_save(copy, "copy", save::SaveLayout::of(game)).has_value());
    // The only odd number a copy may have: the goal 1500 of a ship whose order is open and hidden.
    const auto broken = save::broken_link(first);
    CHECK((!broken || save::broken_link(game) || (broken->kind == save::RecordKind::ship && broken->number == 1000)));
}

// Orders that can be taken back do the same to the copy as to the game. Returns how many of them were carried out.
std::size_t obeys_the_same(const save::SaveFile& game, std::uint16_t me) {
    const save::SaveFile whole = seated(game, me);
    const save::SaveFile copy = copy_of(whole, me);
    const sim::TurnState from_game = state_of(whole), from_copy = state_of(copy);
    std::size_t taken = 0, refused = 0, compared = 0;
    const auto orders = orders_for(from_game, me, 17);
    for (const sim::Command& order : orders) {
        sim::TurnState a = from_game, b = from_copy;
        const sim::CommandResult at_host = sim::apply_command(a, rules(), order);
        const sim::CommandResult at_home = sim::apply_command(b, rules(), order);
        INFO(sim::to_text(order) << "\n  game: " << at_host.message << "\n  copy: " << at_home.message);
        CHECK(at_host.ok() == at_home.ok());
        // About a colony of others the reasons may differ: the copy does not know that there is one. So the
        // computer that decides answers what the copy says (docs/design/player-copy.md).
        if (at_host.refusal != sim::CommandRefusal::not_owner) {
            CHECK(sim::to_string(at_host.refusal) == sim::to_string(at_home.refusal));
        }
        CHECK(at_host.bc == at_home.bc);
        CHECK(at_host.production == at_home.production);
        ++(at_host.ok() ? taken : refused);
        // The whole comparison costs more: for some orders of every kind.
        if (at_host.ok() && at_home.ok() && (taken % 5 == 1 || taken < 20)) {
            save::SaveFile after = whole, home = copy;
            store(after, a);
            store(home, b);
            ++compared;
            CHECK(differences(game, bytes_of(copy_of(after, me)), bytes_of(copy_of(home, me))) == "");
        }
    }
    CHECK(refused > 10);
    CHECK(compared > 5);
    return taken;
}

}  // namespace

TEST_CASE("player copy: everybody sees the same from his copy as from the game", "[save][copy]") {
    for_everybody(sees_the_same);
}

TEST_CASE("player copy: it does not matter who sat there last, and a copy of a copy is the same", "[save][copy]") {
    for_everybody(is_sound);
}

TEST_CASE("player copy: orders that can be taken back do the same to the copy as to the game", "[save][copy]") {
    std::size_t taken = 0;
    for_everybody([&taken](const save::SaveFile& game, std::uint16_t me) { taken += obeys_the_same(game, me); });
    CHECK(taken > 5);
}

// Real games: every living empire looks and orders, also the computer players, as if a person played them.
TEST_CASE("player copy: the same with real saves (needs MOO2_SAVE_DIR)", "[save][copy][data]") {
    const std::string dir = content::environment_variable("MOO2_SAVE_DIR");
    if (dir.empty()) {
        SKIP("MOO2_SAVE_DIR is not set");
    }
    int looked = 0, files = 0;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(content::from_utf8(dir))) {
        if (entry.path().extension() != ".GAM") {
            continue;
        }
        auto game = save::read_save_file(entry.path());
        if (!game || !save::to_turn_state(*game).has_value() || !save::to_game_state(*game).has_value()) {
            continue;  // a damaged one of another test
        }
        INFO(content::to_utf8(entry.path().filename()));
        ++files;
        for (std::uint16_t e = 0; e < game->player_count; ++e) {
            const bool human = game->players[e].raw[save::kSeatControlOffset] == save::kHumanControl;
            if (game->players[e].raw[0x24] != 0 || (!human && (files + e) % 4 != 0)) {
                continue;
            }
            INFO("empire " << e);
            ++looked;
            sees_the_same(*game, e);
            is_sound(*game, e);
            if ((files + e) % 5 == 0) {
                (void)obeys_the_same(*game, e);
            }
        }
    }
    CHECK(looked > 0);
}

namespace {

// Whether the copy for `me` stays the same, byte for byte, when `change` is made to the game.
void check_secret(const save::SaveFile& game, sim::PlayerId me, std::string_view what,
                  const std::function<void(save::SaveFile&)>& change) {
    save::SaveFile other = game;
    change(other);
    INFO(what);
    CHECK(bytes_of(other) != bytes_of(game));  // else nothing was tried
    CHECK(differences(game, bytes_of(copy_of(game, me)), bytes_of(copy_of(other, me))) == "");
}

// Changes the fields of a record for which `secret` holds, all together.
template <class Raw>
void scramble(Raw& raw, std::span<const save::copy_rules::Field> fields,
              const std::function<bool(const save::copy_rules::Field&)>& secret) {
    for (const save::copy_rules::Field& f : fields) {
        for (std::size_t b = 0; secret(f) && b < f.size; ++b) {
            raw[f.at + b] = static_cast<std::uint8_t>(raw[f.at + b] ^ (1U + b % 3));
        }
    }
}
// The same game with the changed bytes also in its named values.
void read_again(save::SaveFile& game, std::size_t offset, std::span<const std::uint8_t> record) {
    save::Bytes image = bytes_of(game);
    std::ranges::copy(record, image.begin() + static_cast<std::ptrdiff_t>(offset));
    auto again = save::parse_save(image, "scrambled", save::SaveLayout::of(game));
    REQUIRE(again.has_value());
    game = std::move(*again);
}

}  // namespace

TEST_CASE("player copy: two games that differ in a secret give the same copy", "[save][copy]") {
    using save::copy_rules::Field;
    using save::copy_rules::Who;
    const save::SaveFile game = games().at("ships and colonies of strangers");
    constexpr sim::PlayerId kMe = 0;
    const save::SaveLayout l = save::SaveLayout::of(game);
    const auto met = [&](std::size_t e) { return sim::empire_u8(game.players[kMe].raw, kMet, e) != 0; };

    SECTION("the luck, the galaxy's seed, what is to come") {
        check_secret(game, kMe, "luck", [](save::SaveFile& g) { g.header.rng_seed ^= 0x1234567; });
        check_secret(game, kMe, "seed of the galaxy", [](save::SaveFile& g) { g.header.raw[0x109] ^= 0x55; });
        check_secret(game, kMe, "name of the save", [](save::SaveFile& g) { g.header.description = "Nobody"; });
        for (const std::size_t at : {std::size_t{0x32842}, std::size_t{0x32844}, std::size_t{0x3284A},
                                     std::size_t{0x3284E}, std::size_t{0x32852}, std::size_t{0x32868}}) {
            check_secret(game, kMe, std::format("tail 0x{:X}", at),
                         [at](save::SaveFile& g) { g.tail[at - save::kTailOffset] ^= 0x11; });
        }
        check_secret(game, kMe, "an event at another empire", [](save::SaveFile& g) {
            constexpr std::array<std::uint8_t, 9> kStrike{1, 2, 5, 3, 0, 9, 0, 9, 0};
            std::ranges::copy(
                kStrike, g.tail.begin() + static_cast<std::ptrdiff_t>(save::kEventOffset + 7 * 9 - save::kTailOffset));
        });
        check_secret(game, kMe, "where a monster roams", [](save::SaveFile& g) {
            constexpr std::array<std::uint8_t, 9> kMonster{0, 2, 0, 4, 0, 50, 0, 60, 0};
            std::ranges::copy(kMonster, g.tail.begin() + static_cast<std::ptrdiff_t>(save::kEventOffset + 20 * 9 -
                                                                                     save::kTailOffset));
        });
    }
    SECTION("empires he has not met, and what no report tells of the others") {
        int strangers = 0;
        const save::SaveFile known = copy_of(game, kMe);
        for (std::size_t e = 1; e < game.player_count; ++e) {
            strangers += met(e) ? 0 : 1;
            const bool human = game.players[e].raw[save::kSeatControlOffset] == save::kHumanControl;
            const auto secret = [&](const Field& f) {
                if (f.who == Who::never || f.who == Who::owner) {
                    return true;
                }
                const bool by_contact = f.who == Who::contact || f.who == Who::statistics || f.who == Who::graph ||
                                        (f.who == Who::identity && !human) || f.at == 0x117;
                // Who has a colony or a ship before his eyes has a name, too, and people who need room.
                const bool seen = !known.players[e].race.empty();
                return by_contact && !met(e) &&
                       (!seen || (f.who != Who::identity && f.who != Who::statistics && f.at != 0x117));
            };
            check_secret(game, kMe, std::format("empire {}", e), [&](save::SaveFile& g) {
                auto raw = g.players[e].raw;
                scramble(raw, save::copy_rules::kPlayer, secret);
                read_again(g, l.at(save::kPlayerOffset) + e * l.player_size(), {raw.data(), raw.size()});
            });
        }
        CHECK(strangers > 0);
        CHECK(game.player_count > 2);
    }
    SECTION("the thoughts of computer players about him") {
        check_secret(game, kMe, "his own record", [&](save::SaveFile& g) {
            auto raw = g.players[kMe].raw;
            scramble(raw, save::copy_rules::kPlayer, [](const Field& f) { return f.who == Who::never; });
            read_again(g, l.at(save::kPlayerOffset), {raw.data(), raw.size()});
        });
    }
    SECTION("colonies, planets and stars he does not know") {
        int colonies = 0, stars = 0;
        for (std::size_t c = 0; c < game.colonies.size(); ++c) {
            const save::Colony& colony = game.colonies[c];
            if (!colony.used() || colony.owner == kMe || colonies >= 12) {
                continue;
            }
            const save::Star& star = game.stars[game.planets[colony.planet].star];
            const bool been = sim::empire_mask_has(star.raw, save::kStarExploredOffset, kMe);
            const bool known = been || met(colony.owner);
            ++colonies;
            check_secret(game, kMe, std::format("colony {}", c), [&](save::SaveFile& g) {
                auto raw = g.colonies[c].raw;
                scramble(raw, save::copy_rules::kColony, [&](const Field& f) {
                    return f.who == Who::owner || ((f.who == Who::explored || f.at == 0x0C) && !been) ||
                           (f.at == 6 && !known);
                });
                read_again(g, save::kColonyOffset + c * l.colony_size(), {raw.data(), raw.size()});
            });
        }
        for (std::size_t s = 0; s < game.star_count; ++s) {
            if (sim::empire_mask_has(game.stars[s].raw, save::kStarExploredOffset, kMe) || game.stars[s].color == 6) {
                continue;
            }
            const bool settled = std::ranges::any_of(game.stars[s].orbit, [&](std::uint16_t p) {
                return p < game.planets.size() && game.planets[p].colony < game.colonies.size();
            });
            if (settled || stars >= 12) {
                continue;
            }
            ++stars;
            check_secret(game, kMe, std::format("star {}", s), [&](save::SaveFile& g) {
                g.stars[s].name = "Secret";
                g.stars[s].raw[0x28] = 5;
                g.stars[s].raw[0x70] ^= 1;
                sim::set_empire_mask(g.stars[s].raw, 0x41, 4);
                sim::set_empire_mask(g.stars[s].raw, save::kStarExploredOffset, 2);
                for (const std::uint16_t p : g.stars[s].orbit) {
                    if (p < g.planet_count) {
                        g.planets[p].type ^= 1;
                        g.planets[p].richness ^= 1;
                        g.planets[p].special = 7;
                    }
                }
            });
        }
        CHECK(colonies > 1);
        CHECK(stars > 3);
    }
    SECTION("ships out of sight, and what a ship in sight carries") {
        const save::SaveFile copy = copy_of(game, kMe);
        int hidden = 0;
        for (std::size_t s = 0; s < game.ship_count; ++s) {
            const save::Ship& ship = game.ships[s];
            if (!ship.used() || ship.owner == kMe || (s < copy.ship_count && copy.ships[s].used())) {
                continue;
            }
            ++hidden;
            check_secret(game, kMe, std::format("ship {}", s), [&](save::SaveFile& g) {
                g.ships[s].name = "Ghost";
                g.ships[s].raw[0x10] ^= 1;
                g.ships[s].raw[0x7F] ^= 1;
            });
        }
        CHECK(hidden > 0);
        // One of another empire over his capital: seen, but not what is in it, nor whom it obeys.
        save::SaveFile near = game;
        const auto theirs = std::ranges::find_if(
            near.ships, [](const save::Ship& s) { return s.used() && s.owner >= 1 && s.owner < 5 && s.mode == 0; });
        REQUIRE(theirs != near.ships.end());
        const std::size_t slot = static_cast<std::size_t>(theirs - near.ships.begin());
        const std::uint16_t capital =
            static_cast<std::uint16_t>(near.players[kMe].raw[0x29] | (near.players[kMe].raw[0x2A] << 8));
        const std::uint16_t home = near.planets[capital].star;
        near.ships[slot].star_or_trip = home;
        near.ships[slot].x = near.stars[home].x;
        near.ships[slot].y = near.stars[home].y;
        near.ships[slot].raw[kShipKind] = 0;
        near.ships[slot].raw[0x1C] = 3;
        near.ships[slot].raw[0x1D] = 0;
        near.ships[slot].raw[0x1E] = 4;
        const save::SaveFile seen = copy_of(near, kMe);
        REQUIRE(seen.ships[slot].used());
        CHECK(seen.ships[slot].raw[0x1C] == 0);
        CHECK(seen.ships[slot].raw[0x1E] == 1);
        check_secret(near, kMe, "its weapons, devices, crew, officer", [&](save::SaveFile& g) {
            auto& raw = g.ships[slot].raw;
            raw[0x13] ^= 1;
            raw[0x16] ^= 1;
            raw[0x17] ^= 2;
            raw[0x1C] ^= 7;
            raw[0x1E] = 9;
            raw[0x71] ^= 1;
            raw[0x74] = 3;
            raw[0x75] = 0;
        });
        check_secret(near, kMe, "that it leaves with the turn", [&](save::SaveFile& g) {
            g.ships[slot].mode = 2;
            g.ships[slot].star_or_trip = static_cast<std::uint16_t>(1000 + (home + 1) % g.star_count);
            g.ships[slot].trip_turns = 4;
            g.ships[slot].trip_turns_left = 4;
        });
    }
    SECTION("leaders of others, messages and spies' reports to others") {
        check_secret(game, kMe, "a leader in the service of another empire", [](save::SaveFile& g) {
            constexpr std::size_t kRecord = 5 * save::copy_rules::kLeaderBytes;
            g.star_gap[kRecord] = 'X';
            g.star_gap[kRecord + 0x39] = 1;
            g.star_gap[kRecord + 0x3A] = 1;
        });
        check_secret(game, kMe, "a message to another human", [](save::SaveFile& g) {
            const std::size_t share = g.tail[save::kMessageFirstOffset + 1 - save::kTailOffset];
            g.tail[save::kMessageQueueOffset + share * 18 - save::kTailOffset] ^= 1;
            g.tail[save::kMessageCountOffset + 1 - save::kTailOffset] ^= 1;
        });
        check_secret(game, kMe, "a report of the spies to another human", [](save::SaveFile& g) {
            const std::size_t at = save::kSpyReportsOffset - save::kTailOffset;
            g.tail[save::kSpyReportCountOffset - save::kTailOffset] = 1;
            constexpr std::array<std::uint8_t, 8> kDeed{1, 1, 0, 0, 0xFF, 2, 9, 0};
            std::ranges::copy(kDeed, g.tail.begin() + static_cast<std::ptrdiff_t>(at));
        });
    }
}

TEST_CASE("player copy: a person knows the name of an officer who died in his service, nobody else does (#2503)",
          "[save][copy]") {
    save::SaveFile game = games().at("ships and colonies of strangers");
    constexpr std::size_t kLeader = 5, kStatus = 0x39, kEmployer = 0x3A;
    constexpr std::size_t kRecord = kLeader * save::copy_rules::kLeaderBytes;
    const std::string name = "Lamp";
    std::ranges::fill_n(game.star_gap.begin() + kRecord, 15, std::uint8_t{0});
    std::ranges::copy(name, game.star_gap.begin() + kRecord);
    game.star_gap[kRecord + kStatus] = 0xFE;
    const auto told = [&](int employer) {
        game.star_gap[kRecord + kEmployer] = static_cast<std::uint8_t>(employer);
        return save::leader_names(copy_of(game, 0)).at(kLeader);
    };
    CHECK(told(0) == name);
    CHECK(told(1).empty());
    game.star_gap[kRecord + kStatus] = 0xFF;  // dismissed
    CHECK(told(0).empty());
}

TEST_CASE("player copy: the spies another person sends in this turn are not told before it ends (#1521)",
          "[save][copy]") {
    save::SaveFile game = games().at("allies, a war, a tribute");
    constexpr std::size_t kSpiesAtFirst = 0xE57;
    game.players[1].raw[kSpiesAtFirst] = 0x40 | 5;  // five, with a task
    const std::string today = std::format("{} ", game.header.stardate_x10);
    const std::vector<std::string> journal{
        "35000 send-spies 1 1 0 4", today + "tax 1 30",
        today + sim::to_text({.player = 1, .order = sim::SendSpies{.from = 1, .to = 0, .count = 2}})};
    const auto told = [&](std::span<const std::string> orders) {
        const auto copy = save::copy_for(game, 0, options(), orders);
        REQUIRE(copy.has_value());
        return static_cast<int>(copy->players[1].raw[kSpiesAtFirst]);
    };
    CHECK(told({}) == 5);
    CHECK(told(journal) == 3);
}

// Ships he scraps or sends to be refitted, a sold building and colonists on their way change the game at once; the
// others are told nothing of it before the turn runs (before_orders.hpp).
TEST_CASE("player copy: what another person's orders change at once is told when the turn has run (#1617)",
          "[save][copy]") {
    save::SaveFile before = games().at("ships and colonies of strangers");
    const auto home_of = [&before](std::size_t e) {
        return std::size_t{before.players[e].raw[0x29]} | (std::size_t{before.players[e].raw[0x2A]} << 8U);
    };
    const std::uint16_t near = before.planets.at(home_of(0)).star;
    const auto ship =
        std::ranges::find_if(before.ships, [](const save::Ship& s) { return s.owner == 2 && s.mode == 0; });
    REQUIRE(ship != before.ships.end());
    const auto slot = static_cast<std::uint16_t>(ship - before.ships.begin());
    {  // it is the other person's and stands at the capital of the one who looks
        sim::TurnState state = state_of(before);
        state.ships.w8(slot, kShipOwner, 1);
        state.ships.w16(slot, 0x65, near);
        state.ships.w16(slot, 0x67, state.stars.u16(near, 0x0F));
        state.ships.w16(slot, 0x69, state.stars.u16(near, 0x11));
        store(before, state);
    }
    const sim::Command scrap{.player = 1, .order = sim::ScrapShips{.ships = {slot}}};
    sim::TurnState state = state_of(before);
    REQUIRE(sim::apply_command(state, rules(), scrap).ok());
    save::SaveFile game = before;
    store(game, state);
    REQUIRE(game.ships[slot].mode == save::kShipFreeMode);
    CHECK(differences(game, bytes_of(copy_of(before, 0)), bytes_of(copy_of(game, 0))) != "");
    save::note_before_orders(game, before, scrap);
    REQUIRE(game.before_orders.ships.size() == 1);
    // One fewer at the capital of the other person, who may see it himself.
    const std::uint16_t home = before.planets.at(home_of(1)).colony;
    REQUIRE(home < game.colonies.size());
    save::Colony& capital = game.colonies[home];
    REQUIRE(capital.population > 1);
    const save::SaveFile ordered = game;
    capital.raw[save::kColonyPopulationOffset] = --capital.population;
    save::note_before_orders(game, ordered, {.player = 1, .order = sim::SendColonists{.from = home}});
    REQUIRE(game.before_orders.colonies.size() == 1);

    const save::SaveFile his = copy_of(game, 0);
    CHECK(differences(game, bytes_of(copy_of(before, 0)), bytes_of(his)) == "");
    CHECK(his.before_orders.ships.empty());
    CHECK(his.before_orders.colonies.empty());
    // Who gave the order knows, and gets no note either.
    const save::SaveFile own = copy_of(game, 1);
    CHECK(own.ships[slot].mode == save::kShipFreeMode);
    CHECK(own.colonies[home].population == capital.population);
    CHECK(own.before_orders.ships.empty());

    save::Sidecar all;
    all.before_orders = save::before_orders_lines(game);
    REQUIRE(all.before_orders.size() == 2);
    CHECK(save::copy_sidecar_for(all, game, 0).before_orders.empty());
}

namespace {

// One value of a message: its place, its bytes, and two values to tell apart.
struct Part {
    std::size_t at = 0, size = 1;
    int value = 0, other = 0;
};
// A kind of message of the turn summary as the reader gets it: what its sentence says, and what the record holds beside
// that. Empire 0 reads; -1 = nobody.
struct Sentence {
    const char* what = "";
    int kind = 0;
    std::vector<Part> says{}, hides{};
};
constexpr std::uint8_t kSpare = 0xEE;  // stands in every byte a row does not name, as rests do in the original's queue

std::vector<Sentence> sentences(int stars) {
    const Part planet{2, 1, 5, 9}, star{2, 1, 3, 4};
    const auto note = [&](const char* what, int number, std::vector<Part> says, std::vector<Part> hides = {}) {
        says.push_back(planet);
        says.push_back({3, 1, number, 200});
        return Sentence{what, 0, std::move(says), std::move(hides)};
    };
    return {
        note("a building sold", 0, {{4, 2, 7, 8}, {6, 2, 30, 31}}),
        note("built, nothing next", 1, {{4, 2, 7, 8}, {6, 2, -1, 9}}, {{8, 1, 0, 1}, {9, 1, 0, 1}}),
        note("built, the next one named", 1, {{4, 2, 7, 8}, {6, 2, 9, 10}, {9, 1, 0, 1}}, {{8, 1, 0, 1}}),
        note("a ship built", 1, {{4, 2, -103, -104}, {6, 2, -1, 9}, {8, 1, 0, 1}}),
        note("people killed", 2, {{4, 1, 1, 2}}),
        note("people became citizens", 3, {{4, 1, 1, 2}}),
        note("short of food and production", 4, {{4, 1, 3, 4}, {5, 1, 5, 6}}),
        note("settlers arrived", 5, {{4, 1, 3, 4}, {5, 1, 2, 3}, {6, 1, 0, 1}, {7, 1, 0, 1}}),
        note("settlers before a blockade", 5, {{4, 1, 3, 4}, {6, 1, 1, 0}}, {{5, 1, 2, 3}, {7, 1, 1, 0}}),
        note("settlers found no colony", 5, {{4, 1, 3, 4}, {6, 1, 0, 1}, {7, 1, 1, 2}}, {{5, 1, 2, 3}}),
        note("a plague", 6, {}, {{4, 1, 1, 2}}),
        note("a boom", 7, {}, {{4, 1, 1, 2}}),
        note("a comet", 8, {}, {{4, 1, 1, 2}}),
        note("own rebels won", 9, {{4, 1, 0, 1}, {5, 1, 6, 7}, {6, 1, 2, 3}}),
        note("own rebels died", 9, {{4, 1, 0, 1}, {5, 1, 6, 7}}, {{6, 1, 8, 9}}),
        note("foreign rebels won", 9, {{4, 1, 1, 2}, {5, 1, 6, 7}, {6, 1, 2, 3}}),
        note("foreign rebels died", 9, {{4, 1, 1, 2}, {5, 1, 6, 7}}, {{6, 1, 8, 9}}),
        note("no room for an android", 10, {}, {{4, 1, 1, 2}}),
        note("an android took a place", 11, {{4, 1, 1, 2}}),
        {"an alliance", 1, {{2, 2, 1, 2}, {4, 2, 3, 4}}},
        {"a war", 2, {{2, 2, 1, 2}, {4, 2, 3, 4}}},
        {"nothing is printed", 3, {}, {{2, 2, 1, 2}}},
        {"little money", 4, {{2, 2, 40, 41}, {4, 2, -5, -6}}},
        {"a ship out of range", 5, {{2, 2, 3, 4}, {4, 2, 2, 3}, {6, 1, -1, 4}}, {{7, 1, 0, 1}}},
        {"a ship out of range, its officer", 5, {{2, 2, 3, 4}, {4, 2, 2, 3}, {6, 1, 4, 5}, {7, 1, 0, 1}}},
        {"a ship scrapped", 6, {{2, 2, 3, 4}, {4, 2, 20, 21}, {6, 2, 2, 3}}},
        {"a ship scrapped in flight", 6, {{2, 2, stars, 3}, {6, 2, 2, 3}}, {{4, 2, 20, 21}}},
        {"a colony lost", 7, {{2, 2, 5, 9}, {4, 2, 1, 2}, {6, 2, -1, 4}, {8, 1, 0, 1}}},
        {"a colony and its leader lost", 7, {{2, 2, 5, 9}, {4, 2, 1, 2}, {6, 2, 4, 5}, {8, 1, 0, 1}}},
        {"the flux", 8, {}, {{2, 2, 1, 2}}},
        {"the beast lurks", 9, {{2, 2, -1, 2}}, {{4, 1, 3, 4}, {5, 1, 4, 5}, {6, 1, 0, 1}, {7, 1, 0, 1}}},
        {"the beast took his ship", 9, {{2, 2, 2, 3}, {4, 1, 3, 4}, {5, 1, 4, 5}, {6, 1, 0, 1}, {7, 1, 1, 0}}},
        // Only the race of its owner; the number of the ship stays, as all numbers do.
        {"the beast took a stranger's ship",
         9,
         {{2, 2, 2, 3}, {7, 1, 0, 1}},
         {{4, 1, 3, 4}, {5, 1, 4, 5}, {6, 1, 0, 1}}},
        {"a spy lost", 10, {{2, 2, 1, 2}}, {{4, 1, 1, 2}}},
        {"spies at home lost", 11, {{2, 2, 1, 2}}, {{4, 1, 1, 2}}},
        {"mines", 12, {star}, {{3, 1, 4, 5}}},
        {"mines, an officer", 13, {star, {3, 1, 4, 5}, {4, 1, 0, 1}}},
        {"losses of a retreat", 14, {star, {3, 1, 0, 1}, {4, 2, 3, 4}, {6, 1, 1, 2}}},
        {"his officer killed a spy", 15, {{2, 1, 1, 2}, {3, 1, 3, 4}, {4, 1, 4, 5}, {5, 1, 0, 1}}},
        {"a spy murdered, nobody knows by whom", 15, {{3, 1, 3, 4}}, {{2, 1, 1, 2}, {4, 1, 4, 5}, {5, 1, 1, 2}}},
        {"an anomaly", 16, {star}, {{3, 1, 4, 5}}},
        {"a treaty", 17, {{2, 1, 1, 2}, {3, 1, 1, 2}, {4, 1, 3, 4}}},
        {"a monster born", 18, {star}, {{3, 1, 4, 5}}},
        {"a monster gone", 19, {star}, {{3, 1, 4, 5}}},
        {"old technologies", 20, {star, {3, 1, 7, 8}, {4, 1, 9, 10}}},
        {"a joke", 21, {}, {{2, 1, 4, 5}}},
        {"a leader dismissed", 22, {{2, 1, 4, 5}}, {{3, 1, 4, 5}}},
        {"the war after a refused election", 23, {{2, 1, 1, 2}}, {{3, 1, 4, 5}}},
    };
}

void put(sim::MessageRecord& record, const Part& part, int value) {
    for (std::size_t b = 0; b < part.size; ++b) {
        record[part.at + b] = static_cast<std::uint8_t>(static_cast<unsigned>(value) >> (8 * b));
    }
}
sim::MessageRecord record_of(const Sentence& s) {
    sim::MessageRecord out;
    out.fill(kSpare);
    out[0] = static_cast<std::uint8_t>(s.kind);
    for (const auto* parts : {&s.says, &s.hides}) {
        for (const Part& p : *parts) {
            put(out, p, p.value);
        }
    }
    return out;
}

// A game in which every star, leader and ship has a name of its own, and the ships belong to different empires.
sim::TurnState with_names() {
    sim::TurnState s = state_of(games().at("ships and colonies of strangers"));
    const auto name = [](sim::RecordTable& table, int record, const std::string& text) {
        for (int k = 0; k < 15; ++k) {
            table.w8(record, k, k < static_cast<int>(text.size()) ? text[static_cast<std::size_t>(k)] : 0);
        }
    };
    for (int i = 0; i < s.num_stars; ++i) {
        name(s.stars, i, std::format("Star {}", i));
    }
    for (int i = 0; i < s.leaders.count(); ++i) {
        name(s.leaders, i, std::format("Leader {}", i));
    }
    for (int i = 0; i < s.num_ships; ++i) {
        name(s.ships, i, std::format("Ship {}", i));
        s.ships.w8(i, kShipOwner, 1 + i % 4);
    }
    return s;
}

}  // namespace

// The table of all kinds: a copy holds what the sentence says, and the sentence is the same.
TEST_CASE("player copy: a message of the turn summary holds no more than its sentence says", "[save][copy]") {
    const sim::TurnState state = with_names();
    std::set<int> kinds, notes;
    const auto sentence = [&](const sim::MessageRecord& r) { return sim::summary_message(state, 0, r); };
    for (const Sentence& row : sentences(state.num_stars)) {
        INFO(row.what);
        kinds.insert(row.kind);
        const sim::MessageRecord record = record_of(row);
        if (row.kind == 0) {
            notes.insert(record[3]);
        }
        const sim::MessageRecord told = sim::summary_records(state, 0, record).told;
        CHECK(sentence(told) == sentence(record));
        CHECK(sim::summary_records(state, 0, told).told == told);
        CHECK(std::ranges::find(told, kSpare) == told.end());
        for (const Part& p : row.says) {
            INFO("says byte " << p.at);
            sim::MessageRecord other = record;
            put(other, p, p.other);
            CHECK_FALSE(sentence(other) == sentence(record));
        }
        for (const Part& p : row.hides) {
            INFO("hides byte " << p.at);
            sim::MessageRecord other = record;
            put(other, p, p.other);
            CHECK(sentence(other) == sentence(record));
            CHECK(sim::summary_records(state, 0, other).told == told);
        }
    }
    CHECK(kinds.size() == 24);  // 0 to 23: a new kind needs its row
    CHECK(*kinds.rbegin() == static_cast<int>(sim::MessageKind::election_war));
    CHECK(notes.size() == 12);
    // A defender murdered at home: nobody is named, not even whose he was.
    sim::MessageRecord defender = record_of({"", 15, {}, {{2, 1, 1, 1}, {3, 1, 1, 1}, {5, 1, 2, 2}}});
    const auto told = sim::summary_records(state, 0, defender).told;
    defender[2] = defender[3] = 3;
    CHECK(sim::summary_records(state, 0, defender).told == told);
    CHECK(sentence(told) == sentence(defender));
}

TEST_CASE("player copy: the ship of a stranger that the beast took has a race and nothing else", "[save][copy]") {
    save::SaveFile game = games().at("ships and colonies of strangers");
    const save::SaveFile before = copy_of(game, 0);
    std::size_t ship = 0;  // one of an empire, which he does not see
    while (ship < game.ship_count &&
           (!game.ships[ship].used() || game.ships[ship].owner == 0 || game.ships[ship].owner > 4 ||
            (ship < before.ship_count && before.ships[ship].used()))) {
        ++ship;
    }
    REQUIRE(ship < game.ship_count);
    game.ships[ship].mode = game.ships[ship].raw[kShipMode] = save::kShipFreeMode;
    const auto with = [&](std::uint8_t star, std::uint8_t officer, std::uint8_t fate) {
        save::SaveFile out = game;
        const std::size_t shares = save::kMessageFirstOffset - save::kTailOffset;
        out.tail[shares] = 0;       // empire 0: the first record,
        out.tail[shares + 8] = 20;  // room for 20
        out.tail[shares + 16] = 1;  // and one message
        const std::array<std::uint8_t, 8> message{
            9,    0, static_cast<std::uint8_t>(ship & 0xFFU), static_cast<std::uint8_t>(ship >> 8U), star, officer,
            fate, 0};
        std::ranges::copy(
            message, out.tail.begin() + static_cast<std::ptrdiff_t>(save::kMessageQueueOffset - save::kTailOffset));
        return out;
    };
    const save::SaveFile lost = with(3, 4, 0);
    const save::SaveFile copy = copy_of(lost, 0);
    const sim::InfoView screen = info_of(copy, 0);
    CHECK(info_of(lost, 0) == screen);
    REQUIRE(screen.messages.size() == 1);
    CHECK_FALSE(screen.messages.front().parts.front().values.front().name.empty());
    CHECK(copy.ships[ship].name.empty());
    CHECK(copy.ships[ship].raw[0x10] == 0);
    CHECK(copy.ships[ship].raw[0x5E] == 0);
    CHECK(differences(game, bytes_of(copy), bytes_of(copy_of(with(7, 9, 1), 0))) == "");
}

TEST_CASE("player copy: a report of the spies to the victim names one empire", "[save][copy]") {
    save::SaveFile game = games().at("ships and colonies of strangers");
    const std::size_t at = save::kSpyReportsOffset - save::kTailOffset;
    game.tail[save::kSpyReportCountOffset - save::kTailOffset] = 1;
    // Told to empire 0: a theft, by empire 3. The last bytes are rests of the turn.
    const std::array<std::uint8_t, 12> report{2, 0, 0, 0, 3, 0, 9, 0, 77, 78, 79, 80};
    std::ranges::copy(report, game.tail.begin() + static_cast<std::ptrdiff_t>(at));
    const save::SaveFile copy = copy_of(game, 0);
    CHECK_FALSE(copy.players[3].race.empty());
    for (std::size_t b = 0; b < report.size(); ++b) {
        INFO("byte " << b);
        CHECK(copy.tail[at + b] == (b < 8 ? report[b] : 0));
    }
}

TEST_CASE("player copy: who has fallen gets nothing of the one who plays on", "[save][copy]") {
    save::SaveFile game = games().at("twelve turns");
    game.players[1].raw[save::kSeatEliminatedOffset] = 1;
    save::Sidecar all;
    all.message_log = {"1 colony none 0 mine"};
    all.map_notes = {"4 attack here"};
    CHECK(save::copy_sidecar_for(all, game, 0).map_notes == all.map_notes);
    CHECK(save::copy_sidecar_for(all, game, 0).message_log == all.message_log);
    for (const sim::PlayerId other : {sim::PlayerId{1}, sim::PlayerId{2}}) {  // the fallen one, a computer player
        CHECK(save::copy_sidecar_for(all, game, other).map_notes.empty());
        CHECK(save::copy_sidecar_for(all, game, other).message_log.empty());
    }
}

// A rule can cover many fields. When somebody finds out what a byte inside such a range means and names it in the field
// tables (fields.hpp), this test turns red: decide whether the rule still holds for it, part the range if not, and only
// then write the new number.
TEST_CASE("player copy: a new field inside the range of a rule needs a decision", "[save][copy]") {
    struct Covered {
        const char* record;
        std::size_t at;
        int fields;
    };
    // The rules that cover more than one named field.
    const std::vector<Covered> known{
        {"header", 0x29, 2},     // stardate
        {"header", 0x101, 7},    // how the game was set up
        {"colony", 0x7, 2},      // morale, pollution
        {"colony", 0xC, 42},     // colonists
        {"colony", 0xB4, 20},    // growth by kind of people
        {"colony", 0xDC, 5},     // age, yields
        {"colony", 0xE3, 19},    // food, industry, research, money
        {"colony", 0x104, 17},   // use of food and industry by empire
        {"colony", 0x115, 8},    // build list, last item
        {"colony", 0x125, 10},   // progress, bought, conquered people, troops
        {"colony", 0x136, 49},   // buildings
        {"planet", 0x2, 2},      // star, orbit
        {"planet", 0x4, 8},      // kind, size, gravity, climate, minerals, food
        {"planet", 0xD, 3},      // size value, made by hand, special
        {"star", 0xF, 3},        // place, size
        {"star", 0x15, 2},       // picture, class
        {"star", 0x42, 8},       // colony leader
        {"star", 0x4A, 5},       // planets
        {"star", 0x54, 8},       // goal of new ships
        {"leader", 0x0, 11},     // name, title, kind, experience, skills, gifts
        {"leader", 0x37, 2},     // turns to go, new level
        {"leader", 0x39, 2},     // status, employer
        {"empire", 0x1, 2},      // ruler, name of the race
        {"empire", 0x25, 2},     // race, colour
        {"empire", 0x30, 38},    // taxes, treasury, freighters, sums of the empire
        {"empire", 0xB0, 9},     // food, money, upkeep
        {"empire", 0xC4, 83},    // research fields
        {"empire", 0x117, 212},  // technologies
        {"empire", 0x1EB, 4},    // research points, deeds
        {"empire", 0x202, 20},   // sums, choices of its own
        {"empire", 0x321, 4},    // research target, range
        {"empire", 0x326, 414},  // ship designs, numbers of ship names
        {"empire", 0x584, 8},    // met
        {"empire", 0x5A4, 8},    // trade brings
        {"empire", 0x5B4, 8},    // trade will bring
        {"empire", 0x5E6, 2},    // fields researched, size of the fleet
        {"empire", 0x5EC, 8},    // strength measured against each
        {"empire", 0x60F, 8},    // wars it declared
        {"empire", 0x617, 8},    // attitude
        {"empire", 0x627, 8},    // treaty
        {"empire", 0x62F, 8},    // trade treaty
        {"empire", 0x637, 8},    // research treaty
        {"empire", 0x68F, 8},    // feelings, first part
        {"empire", 0x69F, 8},    // feelings, second part
        {"empire", 0x6AF, 8},    // feelings, third part
        {"empire", 0x6BF, 8},    // fear
        {"empire", 0x6D7, 8},    // reputation
        {"empire", 0x72F, 8},    // bond of a treaty
        {"empire", 0x897, 5},    // declared for the end of the turn
        {"empire", 0x89F, 31},   // government, traits
        {"empire", 0x8DF, 4},    // history
        {"empire", 0xE57, 8},    // spies
        {"empire", 0xE75, 2},    // sees all by an officer, tribute, rest
        {"ship", 0x0, 3},        // name, hull, kind
        {"ship", 0x12, 2},       // fuel, drive
        {"ship", 0x1C, 56},      // weapons
        {"ship", 0x5C, 2},       // picture, builder
        {"ship", 0x5E, 3},       // price, speed, date
        {"ship", 0x67, 2},       // place
        {"ship", 0x6B, 2},       // navigator, turns of the trip
        {"ship", 0x6E, 5},       // damaged systems, crew
        {"ship", 0x7B, 2},       // damage
        {"tail", 0x0, 5},        // open boxes of the map
        {"tail", 0x98, 19},      // size of the galaxy, nebulae
        {"tail", 0xB8, 6},       // scale of the history
        {"tail", 0x47D, 8},      // something happened
        {"tail", 0x485, 9},      // stars that ask nothing more
        {"tail", 0x48E, 6},      // events
        {"tail", 0x5D2, 2},      // messages
        {"tail", 0xCDA, 24},     // shares of the messages
        {"tail", 0xCF2, 2},      // messages and news were shown
        {"tail", 0xCF6, 3},      // next council, strength of the invaders
        {"tail", 0xCFE, 2},      // last event, delay
        {"tail", 0xD04, 33},     // invaders
        {"tail", 0xD46, 3},      // part of the map in sight
    };
    // The list a table of fields belongs to, and where the table starts in its record; "" = only a count.
    const auto place = [](const save::RegionDef& r) -> std::pair<std::string_view, std::size_t> {
        if (r.start >= save::kTailOffset) {
            return {"tail", r.start - save::kTailOffset};
        }
        if (r.name == "player") {
            return {"empire", 0};
        }
        return {r.name.ends_with("_count") ? std::string_view{} : r.name, 0};
    };
    std::string now;
    std::set<std::string_view> used;
    for (const save::copy_rules::List& list : save::copy_rules::kLists) {
        for (const save::copy_rules::Field& rule : list.fields) {
            int found = 0;
            const std::size_t end = std::size_t{rule.at} + rule.size;
            for (const save::RegionDef& region : save::regions()) {
                const auto [record, start] = place(region);
                if (record != list.record) {
                    continue;
                }
                used.insert(record);
                for (const save::FieldDef& f : region.fields) {
                    const std::size_t at = start + f.offset;
                    if (at + f.size <= rule.at || at >= end) {
                        continue;
                    }
                    ++found;
                    INFO(region.name << "." << f.name << " lies in two rules");
                    CHECK((at >= rule.at && at + f.size <= end));
                }
            }
            const auto it = std::ranges::find_if(
                known, [&](const Covered& c) { return std::string_view{c.record} == list.record && c.at == rule.at; });
            if (found != (it != known.end() ? it->fields : std::min(found, 1))) {
                now += std::format("\n        {{\"{}\", 0x{:X}, {}}},  // {}", list.record, rule.at, found, rule.name);
            }
        }
    }
    CHECK(used.size() == save::copy_rules::kLists.size());
    INFO("other numbers of fields:" << now);
    CHECK(now.empty());
}

TEST_CASE("player copy: the number for the wordings tells nothing about the luck", "[save][copy]") {
    CHECK(save::luck_for_show(35010, 0) != save::luck_for_show(35011, 0));
    CHECK(save::luck_for_show(35010, 0) != save::luck_for_show(35010, 1));
    const save::SaveFile copy = copy_of(games().at("twelve turns"), 1);
    CHECK(copy.header.rng_seed == save::luck_for_show(copy.header.stardate_x10, 1));
}

TEST_CASE("player copy: beside the game stand the rules and only his own things", "[save][copy]") {
    const save::SaveFile game = games().at("twelve turns");
    save::Sidecar all;
    all.mode = save::SidecarMode::modern;
    all.options = {"opt.view.cloaked_ships_stay_hidden"};
    all.rules_hash = std::string(64, 'a');
    all.rule_changes =
        RuleChangeLines{std::vector<std::string>{"economy.x 1"}};  // the numbers of a mod, which everybody plays by
    all.mods = {{.id = "example", .version = "1.0.0", .sha256 = std::string(64, 'c')}};
    all.save_sha256 = std::string(64, 'b');
    all.journal = {"35010 tax 1 30"};
    all.message_log = {"@0", "1 colony none 0 mine", "@1", "1 colony none 0 yours"};
    all.map_notes = {"@1", "4 attack here", "@0", "5 settle there"};
    all.build_waits = {"0 3 7", "1 4 8"};
    all.scouts = {"1 9 77", "0 8 66"};
    all.statistics = {"@0", "since 1", "planets 3 4", "@1", "since 2", "2 1 1 1 1 1 1 1", "planets 5"};
    all.turn = {"secret"};
    all.windows = {"secret"};
    all.replay = {1, 2, 3};
    all.campaign_briefing = {"map first 1 0", "value 3"};
    all.campaign_more = {"map first 1 0", "hired 0 4"};
    all.campaign_came = {"map first 1 0", "ship 3"};
    all.campaign_pick = {"map first 1 0", "leader 2"};
    all.campaign_files = {1};
    all.mod_files = {1};  // a script remembers what it likes about anybody (#2801)
    all.mod_scripts = {"script secret"};
    all.invader_prices = "1";
    all.unknown = {{"later", "secret"}};
    const save::Sidecar his = save::copy_sidecar_for(all, game, 1);
    save::Sidecar want;
    want.mode = all.mode;
    want.options = all.options;
    want.rules_hash = all.rules_hash;
    want.rule_changes = all.rule_changes;
    want.mods = all.mods;
    want.message_log = {"@1", "1 colony none 0 yours"};
    want.map_notes = {"@1", "4 attack here"};
    want.build_waits = {"1 4 8"};
    want.scouts = {"1 9 77"};
    want.statistics = {"@1", "since 2", "2 1 1 1 1 1 1 1"};  // his own, without numbers of planets (#2416)
    CHECK(his == want);
}

TEST_CASE("player copy: an empire that is not in the game has none", "[save][copy]") {
    const save::SaveFile& game = games().at("twelve turns");
    const auto none = save::copy_for(game, 7, options());
    REQUIRE_FALSE(none.has_value());
    CHECK(none.error().message.find("empire 7 is not one of the 5") != std::string::npos);
}

// Time and size in the largest game, by hand: openmoo2_tests "[.copy-perf]".
TEST_CASE("player copy: time and size in the largest game", "[.copy-perf]") {
    for (const std::string name : {"twelve turns", "13 empires", "the most stars"}) {
        save::SaveFile game = games().at(name);
        if (name == "the most stars") {
            game = test::many_empires(game);
            // Every free slot becomes a ship over the capital of the second human, in sight of everybody there.
            for (std::size_t s = 0; s < game.ships.size(); ++s) {
                if (s >= game.ship_count || !game.ships[s].used()) {
                    game.ships[s] = *std::ranges::find_if(game.ships, [](const save::Ship& x) { return x.used(); });
                }
            }
            game.ship_count = static_cast<std::uint16_t>(game.ships.size());
        }
        constexpr int kTimes = 50;
        std::size_t filled = 0, size = 0;
        const auto begin = std::chrono::steady_clock::now();
        for (int n = 0; n < kTimes; ++n) {
            const save::SaveFile copy = copy_of(game, 0);
            if (n == 0) {
                const save::Bytes bytes = bytes_of(copy);
                size = bytes.size();
                filled = static_cast<std::size_t>(
                    std::ranges::count_if(bytes, [](std::uint8_t b) { return b != 0 && b != 0xFF; }));
            }
        }
        const std::chrono::duration<double, std::milli> ms = std::chrono::steady_clock::now() - begin;
        std::cout << std::format(
            "{}: {} stars, {} ships, {} empires: {:.2f} ms a copy, {} bytes, {} of them not empty\n", name,
            game.star_count, game.ship_count, game.player_count, ms.count() / kTimes, size, filled);
        CHECK(size > 0);
    }
}

TEST_CASE("player copy: of an event that runs it has the place, and nothing of what is to come (#2965)",
          "[save][copy]") {
    const save::SaveFile game = games().at("ships and colonies of strangers");
    constexpr sim::PlayerId kMe = 0;
    constexpr std::size_t kBytes = 9;
    using Event = std::array<std::uint8_t, kBytes>;
    const auto put = [](save::SaveFile& g, std::size_t kind, const Event& e) {
        std::ranges::copy(
            e, g.tail.begin() + static_cast<std::ptrdiff_t>(save::kEventOffset + kind * kBytes - save::kTailOffset));
    };
    const auto event_of = [](const save::SaveFile& g, std::size_t kind) {
        Event e{};
        std::copy_n(
            g.tail.begin() + static_cast<std::ptrdiff_t>(save::kEventOffset + kind * kBytes - save::kTailOffset),
            kBytes, e.begin());
        return e;
    };
    std::size_t colony = 0;
    while (colony < game.colonies.size() && game.colonies[colony].owner != kMe) {
        ++colony;
    }
    REQUIRE(colony < 0xFF);
    const std::size_t star = game.planets[game.colonies[colony].planet].star;
    const auto low = [](std::size_t n) { return static_cast<std::uint8_t>(n); };
    constexpr std::uint8_t kNone = 0xFF;
    const Event empty{kNone, 0, 0, kNone, kNone, kNone, kNone, kNone, kNone};

    // Who loses the next ship is drawn a turn before, and nobody hears of it.
    check_secret(game, kMe, "the next one to lose a ship",
                 [&](save::SaveFile& g) { put(g, 26, {low(kMe), 2, 3, kNone, kNone, kNone, kNone, kNone, kNone}); });
    // How long a kind of event that is over rests (opt.events.come_again), and whom it had met.
    for (const std::size_t kind : {std::size_t{9}, std::size_t{16}, std::size_t{17}, std::size_t{25}}) {
        check_secret(game, kMe, std::format("the rest of event {}", kind), [&](save::SaveFile& g) {
            put(g, kind, {low(kMe), 3, 150, low(kind == 25 ? star : colony), 0, 1, 0, 1, 0});
        });
    }
    // At his own colony or star: that it runs and where, as his screens and his sums need it.
    for (const std::size_t kind :
         {std::size_t{2}, std::size_t{14}, std::size_t{16}, std::size_t{17}, std::size_t{24}, std::size_t{25}}) {
        const bool at_star = kind == 14 || kind == 24 || kind == 25;
        for (const std::uint8_t state : {std::uint8_t{2}, std::uint8_t{4}, std::uint8_t{6}}) {
            CAPTURE(kind, state);
            save::SaveFile g = game;
            put(g, kind, {low(kMe), state, 7, low(at_star ? star : colony), 0, 10, 20, 30, 40});
            const Event told = event_of(copy_of(g, kMe), kind);
            Event place = empty;
            place[1] = state;
            place[3] = low(at_star ? star : colony);
            place[4] = 0;
            CHECK(told == place);
        }
    }
    // At his own planet, colony or ship: whose it is counts, not whom the event began with.
    std::size_t foreign = 0, ship = 0, strange = 0;
    while (foreign < game.colonies.size() && (!game.colonies[foreign].used() || game.colonies[foreign].owner == kMe)) {
        ++foreign;
    }
    while (ship < game.ships.size() && !(game.ships[ship].used() && game.ships[ship].owner == kMe)) {
        ++ship;
    }
    while (strange < game.ships.size() && !(game.ships[strange].used() && game.ships[strange].owner != kMe)) {
        ++strange;
    }
    REQUIRE((foreign < game.colonies.size() && ship < game.ships.size() && strange < game.ships.size()));
    for (const unsigned number : {1U, 7U, 8U, 10U, 11U, 12U, 27U}) {
        const std::size_t kind = number;
        const bool at_ship = kind == 8 || kind == 27;
        const std::size_t his = at_ship ? ship : kind == 7 ? colony : game.colonies[colony].planet;
        const std::size_t theirs = at_ship ? strange : kind == 7 ? foreign : game.colonies[foreign].planet;
        for (const std::size_t subject : {std::size_t{kMe}, std::size_t{1}}) {
            CAPTURE(kind, subject);
            save::SaveFile g = game;
            put(g, kind, {low(subject), 2, 7, low(his), low(his >> 8U), 10, 20, 30, 40});
            const save::SaveFile once = copy_of(g, kMe);
            CHECK(event_of(once, kind) == Event{kNone, 2, 0, low(his), low(his >> 8U), kNone, kNone, kNone, kNone});
            CHECK(event_of(copy_of(once, kMe), kind) == event_of(once, kind));
            put(g, kind, {low(subject), 2, 7, low(theirs), low(theirs >> 8U), 10, 20, 30, 40});
            CHECK(event_of(copy_of(g, kMe), kind) == empty);
            put(g, kind, {low(subject), 2, 7, 0xF0, 0xFF, 10, 20, 30, 40});  // there is no such
            CHECK(event_of(copy_of(g, kMe), kind) == empty);
        }
    }
    save::SaveFile g = game;
    put(g, 9, {kNone, 4, 7, kNone, kNone, 1, 0, 1, 0});
    Event flux = empty;
    flux[1] = 4;
    CHECK(event_of(copy_of(g, kMe), 9) == flux);  // everybody's ships feel it
}

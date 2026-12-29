// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Numbers of his own for each person at another computer (#1722, docs/design/one-door.md), without data of the
// original: they depend on nothing but what he sees, every order finds its way there and back, and a number never means
// another ship in the same turn.
#include "openmoo2/save/person_numbers.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <format>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/core/build_lists.hpp"
#include "openmoo2/core/message_log.hpp"
#include "openmoo2/core/scouts.hpp"
#include "openmoo2/save/before_orders.hpp"
#include "openmoo2/save/links.hpp"
#include "openmoo2/save/message_queue.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/player_copy.hpp"
#include "openmoo2/save/seats.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/order_numbers.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/sim/summary_messages.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_reports.hpp"
#include "openmoo2/sim/turn_windows.hpp"
#include "wide_game.hpp"

using namespace openmoo2;

namespace {

constexpr int kShipOwner = 0x63, kShipMode = 0x64, kShipStar = 0x65, kShipBuilt = 0x61, kShipOfficer = 0x74;
constexpr std::uint16_t kNone = 0xFFFF;

const sim::TurnRules& rules() {
    static const sim::TurnRules r = test::turn_rules();
    return r;
}
sim::ViewOptions options() {
    return {.cloaked_ships_stay_hidden = true, .count_seen_ships = true, .orders_of_others_hidden = true};
}
save::Bytes bytes_of(const save::SaveFile& game) {
    auto bytes = save::serialize_save(game);
    REQUIRE(bytes.has_value());
    return std::move(*bytes);
}
sim::TurnState state_of(const save::SaveFile& game) {
    auto state = save::to_turn_state(game, "numbers");
    INFO((state ? std::string{} : state.error().message));
    REQUIRE(state.has_value());
    return std::move(*state);
}
void store(save::SaveFile& game, const sim::TurnState& state) {
    const auto error = save::apply_turn_state(game, state, "numbers");
    INFO((error ? error->message : std::string{}));
    REQUIRE_FALSE(error.has_value());
}
save::SaveFile copy_of(const save::SaveFile& game, sim::PlayerId person, save::PersonNumbers& numbers) {
    auto copy = save::numbered_copy_for(game, person, options(), {}, numbers);
    INFO((copy ? std::string{} : copy.error().message));
    REQUIRE(copy.has_value());
    return std::move(*copy);
}

save::SaveFile new_game(std::uint8_t size = 1) {
    constexpr std::array<sim::HumanSetup, 2> kHumans{{{5, 0}, {2, 3}}};
    sim::NewGameSettings s;
    s.players = 5;
    s.galaxy_size = size;
    s.tech_level = 1;
    auto built = save::build_new_game_save(test::make_input(s, 0x1722'0002, test::plain_picks(), kHumans), "numbers");
    REQUIRE(built.has_value());
    return std::move(*built);
}

// Every human sends his ships about and builds, then the turn runs.
void play_turn(save::SaveFile& game, int turn) {
    for (const save::Seat& seat : save::living_seats(game)) {
        sim::TurnState state = state_of(game);
        sim::take_seat(state, rules(), seat.empire);
        const auto give = [&](auto order) {
            return sim::apply_command(state, rules(), {.player = seat.empire, .order = std::move(order)}).ok();
        };
        for (int c = 0; c < state.num_colonies; ++c) {
            if (state.colonies.i8(c, 0) == static_cast<int>(seat.empire)) {
                sim::SetBuildQueue queue{.colony = static_cast<std::uint16_t>(c)};
                queue.items[0] = static_cast<std::int16_t>(-50 - turn % 3);
                queue.items[1] = -50;
                (void)give(queue);
                (void)give(sim::BuyProduction{.colony = static_cast<std::uint16_t>(c)});
            }
        }
        for (int i = 0; i < state.num_ships; ++i) {
            if (state.ships.u8(i, kShipOwner) == seat.empire && state.ships.u8(i, kShipMode) == 0) {
                for (int k = 0; k < state.num_stars; ++k) {  // the first star that is not too far
                    const int star = (turn * 7 + i * 3 + k) % state.num_stars;
                    if (give(sim::MoveShips{.ships = {static_cast<std::uint16_t>(i)},
                                            .star = static_cast<std::uint8_t>(star)})) {
                        break;
                    }
                }
            }
        }
        (void)give(sim::ReadReport{.kind = sim::ReadReport::Kind::all});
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

const save::SaveFile& played() {
    static const save::SaveFile kGame = [] {
        save::SaveFile game = new_game();
        for (int turn = 0; turn < 25; ++turn) {
            play_turn(game, turn);
        }
        return game;
    }();
    return kGame;
}

void put16(std::span<std::uint8_t> raw, std::size_t at, unsigned value) {
    raw[at] = static_cast<std::uint8_t>(value & 0xFFU);
    raw[at + 1] = static_cast<std::uint8_t>(value >> 8U);
}

// The same game with one body more at a star the person has not explored, one ship and one colony more of a stranger
// there, each in front of the others in its table, so that nearly every number of the game is another one. Only for a
// new game: it holds no orders, messages or officers.
save::SaveFile with_more(const save::SaveFile& game, sim::PlayerId person) {
    save::SaveFile out = game;
    std::size_t star = out.stars.size(), orbit = 0;
    for (std::size_t s = 0; s < out.star_count && star == out.stars.size(); ++s) {
        const auto& o = out.stars[s].orbit;
        const auto empty = std::ranges::find(o, kNone);
        if (!sim::empire_mask_has(out.stars[s].raw, 0x33, person) && empty != o.end() && o.front() != kNone) {
            star = s;
            orbit = static_cast<std::size_t>(empty - o.begin());
        }
    }
    REQUIRE(star < out.stars.size());
    const auto later = [](std::uint16_t n) { return n == kNone ? n : static_cast<std::uint16_t>(n + 1); };
    // Planets: the new one is the first of the table.
    const save::Planet like = out.planets[0];
    out.planets.insert(out.planets.begin(), like);
    out.planets.pop_back();
    ++out.planet_count;
    for (save::Star& s : out.stars) {
        for (std::size_t o = 0; o < s.orbit.size(); ++o) {
            s.orbit[o] = later(s.orbit[o]);
            put16(s.raw, 0x4A + 2 * o, s.orbit[o]);
        }
    }
    // Colonies: the new one is the first, as an outpost on the new planet.
    const std::uint8_t stranger = 3;
    save::Colony outpost = out.colonies[0];
    outpost.owner = outpost.raw[0] = stranger;
    outpost.raw[6] = 1;
    out.colonies.insert(out.colonies.begin(), outpost);
    out.colonies.pop_back();
    ++out.header.colony_slot_high_water;
    for (std::size_t c = 0; c < out.colonies.size(); ++c) {
        save::Colony& colony = out.colonies[c];
        colony.planet = c == 0 ? std::uint16_t{0} : later(colony.planet);
        put16(colony.raw, 2, colony.planet);
    }
    for (std::size_t p = 0; p < out.planets.size(); ++p) {
        save::Planet& planet = out.planets[p];
        planet.colony = p == 0 ? std::uint16_t{0} : later(planet.colony);
        put16(planet.raw, 0, planet.colony);
    }
    out.planets[0].star = out.planets[0].raw[2] = static_cast<std::uint8_t>(star);
    out.planets[0].orbit = out.planets[0].raw[3] = static_cast<std::uint8_t>(orbit);
    out.stars[star].orbit[orbit] = 0;
    put16(out.stars[star].raw, 0x4A + 2 * orbit, 0);
    for (std::size_t e = 0; e < out.player_count; ++e) {
        auto& raw = out.players[e].raw;
        const auto home = static_cast<std::uint16_t>(raw[0x29] | (raw[0x2A] << 8));
        put16(raw, 0x29, later(home));
    }
    // Ships: a stranger's, far from everybody.
    save::Ship ship = out.ships[0];
    ship.owner = ship.raw[kShipOwner] = stranger;
    ship.star_or_trip = static_cast<std::uint16_t>(star);
    ship.x = out.stars[star].x;
    ship.y = out.stars[star].y;
    put16(ship.raw, kShipStar, ship.star_or_trip);
    put16(ship.raw, 0x67, ship.x);
    put16(ship.raw, 0x69, ship.y);
    out.ships.insert(out.ships.begin(), ship);
    out.ships.pop_back();
    ++out.ship_count;
    return out;
}

}  // namespace

TEST_CASE("person numbers: one body, ship and colony more that he does not know change no byte (#1722)",
          "[save][person-numbers]") {
    const save::SaveFile game = new_game();
    for (const sim::PlayerId person : {sim::PlayerId{0}, sim::PlayerId{1}}) {
        const save::SaveFile more = with_more(game, person);
        REQUIRE_FALSE(save::broken_link(more).has_value());
        // The copies with the numbers of the game tell it, those with his own do not.
        const auto plain = save::copy_for(game, person, options()), other = save::copy_for(more, person, options());
        REQUIRE((plain && other));
        CHECK(bytes_of(*plain) != bytes_of(*other));
        save::PersonNumbers a, b;
        CHECK(bytes_of(copy_of(game, person, a)) == bytes_of(copy_of(more, person, b)));
        CHECK(a.planets.size() == b.planets.size());
        CHECK(a.planets != b.planets);
    }
}

TEST_CASE("person numbers: the copies have no gaps and lead nowhere wrong (#1722)", "[save][person-numbers]") {
    save::SaveFile game = new_game();
    save::PersonNumbers numbers;
    std::size_t planets = 0;
    for (int turn = 0; turn < 25; ++turn) {
        INFO("turn " << turn);
        play_turn(game, turn);
        const save::SaveFile copy = copy_of(game, 0, numbers);
        const auto broken = save::broken_link(copy);
        // One number is in no save: the goal of a ship whose order is hidden (docs/design/player-copy.md).
        CHECK((!broken || (broken->kind == save::RecordKind::ship && broken->names == save::RecordKind::star)));
        CHECK(copy.planet_count == numbers.planets.size());
        CHECK(numbers.planets.size() >= planets);  // a planet keeps its number
        planets = numbers.planets.size();
        // Every record he knows is the one of the game, and nothing else stands there.
        for (std::uint16_t s = 0; s < copy.ships.size(); ++s) {
            const auto slot = save::ship_of_game(numbers, s);
            if (copy.ships[s].used()) {
                REQUIRE(slot.has_value());
                CHECK(copy.ships[s].name == game.ships[*slot].name);
                CHECK(copy.ships[s].owner == game.ships[*slot].owner);
                CHECK(save::his_ship(numbers, *slot) == s);
            }
        }
        for (std::uint16_t c = 0; c < copy.colonies.size(); ++c) {
            if (copy.colonies[c].used()) {
                const auto slot = save::colony_of_game(numbers, game, c);
                REQUIRE(slot.has_value());
                CHECK(copy.colonies[c].owner == game.colonies[*slot].owner);
                CHECK(save::his_colony(numbers, game, *slot) == c);
                CHECK(copy.planets[copy.colonies[c].planet].colony == c);
            }
        }
        for (std::uint16_t p = 0; p < copy.planet_count; ++p) {
            const auto of_game = save::planet_of_game(numbers, p);
            REQUIRE(of_game.has_value());
            CHECK(copy.planets[p].star == game.planets[*of_game].star);
            CHECK(save::his_planet(numbers, *of_game) == p);
        }
        // The same moment once more is the same copy, and changes nothing in the list.
        const save::PersonNumbers before = numbers;
        CHECK(bytes_of(copy_of(game, 0, numbers)) == bytes_of(copy));
        CHECK(numbers == before);
    }
    CHECK(planets > 10);
}

// Every order he can give means the same with his numbers at the copy and with the game's at the game.
TEST_CASE("person numbers: an order does the same at the copy and at the game (#1722)", "[save][person-numbers]") {
    const save::SaveFile& game = played();
    save::PersonNumbers numbers;
    const save::SaveFile copy = copy_of(game, 0, numbers);
    const sim::TurnState seen = state_of(copy), all = state_of(game);
    std::vector<sim::Command> orders;
    const auto add = [&](auto order) { orders.push_back({.player = 0, .order = std::move(order)}); };
    for (int c = 0; c < seen.num_colonies; ++c) {
        const auto colony = static_cast<std::uint16_t>(c);
        for (const int item : {-50, 7, -2}) {
            sim::SetBuildQueue queue{.colony = colony};
            for (int k = 0; k < sim::kQueueSlots - 1; ++k) {
                queue.items[static_cast<std::size_t>(k)] =
                    static_cast<std::int16_t>(seen.colonies.i16(c, 0x115 + 2 * k));
            }
            queue.items.back() = static_cast<std::int16_t>(item);
            add(queue);
        }
        add(sim::BuyProduction{.colony = colony});
        add(sim::MoveColonists{.colony = colony, .pop = 0, .job = 2});
        add(sim::SellBuilding{.colony = colony, .building = 7});
        add(sim::SendColonists{.from = colony, .to = 0});
    }
    for (int s = 0; s < seen.num_ships; ++s) {
        const auto ship = static_cast<std::uint16_t>(s);
        for (int star = 0; star < seen.num_stars; star += 3) {
            add(sim::MoveShips{.ships = {ship}, .star = static_cast<std::uint8_t>(star)});
        }
        add(sim::RenameShip{.ship = ship, .name = "Other"});
        add(sim::FoundByShip{.ship = ship, .planet = 0});
        add(sim::PortalAttack{.ships = {ship}});
    }
    int done = 0, refused = 0;
    for (const sim::Command& order : orders) {
        INFO(sim::to_text(order));
        const auto of_game = sim::with_numbers(order, save::to_game_numbers(numbers, game));
        sim::TurnState there = seen;
        const auto at_copy = sim::apply_command(there, rules(), order);
        if (!of_game) {
            CHECK_FALSE(at_copy.ok());  // what he does not know, the copy refuses
            ++refused;
            continue;
        }
        CHECK(sim::with_numbers(*of_game, save::to_his_numbers(numbers, game)) == order);  // there and back
        sim::TurnState here = all;
        const auto at_game = sim::apply_command(here, rules(), *of_game);
        INFO(at_game.message << " | " << at_copy.message);
        CHECK(at_game.refusal == at_copy.refusal);
        CHECK(at_game.bc == at_copy.bc);
        ++(at_game.ok() ? done : refused);
    }
    CHECK(done > 10);
    CHECK(refused > 20);
}

TEST_CASE("person numbers: every kind of order with a number is translated (#1722)", "[sim][person-numbers]") {
    // Odd maps, so that a number that stays as it is shows.
    const sim::NumberMap map{.ship = [](std::uint16_t n) { return std::optional<std::uint16_t>(n + 100); },
                             .colony = [](std::uint16_t n) { return std::optional<std::uint16_t>(n + 200); },
                             .planet = [](std::uint16_t n) { return std::optional<std::uint16_t>(n + 300); },
                             .officer = [](std::uint8_t leader) { return leader < 10; }};
    const auto text = [&map](auto order) {
        const auto out = sim::with_numbers({.player = 1, .order = std::move(order)}, map);
        return out ? *out : sim::Command{};
    };
    sim::SetBuildQueue queue{.colony = 3, .refits = {{.ship = 5}}};
    queue.items = {-105, 7, -10, -50, -2, -1, -1};
    queue.clicks = {{.item = -50, .place = 3},
                    {.kind = sim::ShipClick::Kind::out, .number = 0},
                    {.kind = sim::ShipClick::Kind::refit_out, .number = 5},
                    {.kind = sim::ShipClick::Kind::refit_lost, .number = 6}};
    const auto list = std::get<sim::SetBuildQueue>(text(queue).order);
    CHECK(list.colony == 203);
    CHECK(list.items == std::array<std::int16_t, 7>{-205, 7, -10, -50, -2, -1, -1});
    CHECK(list.refits.front().ship == 105);
    CHECK(list.clicks[1].number == 0);  // counts the clicks of the order
    CHECK(list.clicks[2].number == 105);
    CHECK(list.clicks[3].number == 106);
    const auto move = std::get<sim::MoveShips>(text(sim::MoveShips{.ships = {9, 4}, .star = 6}).order);
    CHECK(move.ships == std::vector<std::uint16_t>{104, 109});  // ascending: his numbers decide nothing
    CHECK(move.star == 6);
    CHECK(move.colonise_planet == -1);
    const auto settle =
        std::get<sim::MoveShips>(text(sim::MoveShips{.ships = {9, 4}, .star = 6, .colonise_planet = 2}).order);
    CHECK(settle.ships == std::vector<std::uint16_t>{109, 104});  // the first one gets the order to settle
    CHECK(settle.colonise_planet == 302);
    CHECK(std::get<sim::SettleStar>(text(sim::SettleStar{.star = 3, .planet = 4}).order).planet == 304);
    CHECK(std::get<sim::SettleStar>(text(sim::SettleStar{.star = 3}).order).planet == -1);
    CHECK(std::get<sim::UnloadTransports>(text(sim::UnloadTransports{.colony = 1, .ships = {2}}).order) ==
          sim::UnloadTransports{.colony = 201, .ships = {102}});
    CHECK(std::get<sim::TreatConquered>(text(sim::TreatConquered{.colony = 1}).order).colony == 201);
    const auto leaders = std::get<sim::LeaderOrders>(
        text(sim::LeaderOrders{.steps = {{.action = sim::LeaderAction::assign, .leader = 3, .target = 7},
                                         {.action = sim::LeaderAction::assign, .leader = 30, .target = 7},
                                         {.action = sim::LeaderAction::pool, .leader = 3, .target = 0}}})
            .order);
    CHECK(leaders.steps[0].target == 107);  // an officer's post is a ship
    CHECK(leaders.steps[1].target == 7);    // the other one's a star
    CHECK(leaders.steps[2].target == 0);
    // One number that is not known, and the order means nothing.
    sim::NumberMap none = map;
    none.ship = [](std::uint16_t n) { return n == 4 ? std::nullopt : std::optional<std::uint16_t>(n); };
    CHECK_FALSE(sim::with_numbers({.player = 1, .order = sim::MoveShips{.ships = {9, 4}, .star = 6}}, none));
    CHECK(sim::with_numbers({.player = 1, .order = sim::MoveShips{.ships = {9}, .star = 6}}, none));
}

TEST_CASE("person numbers: the place of a lost ship is taken by another one (#1722)", "[save][person-numbers]") {
    save::SaveFile game = new_game();
    sim::TurnState state = state_of(game);
    const int home = state.planets.u8(state.players.u16(0, 0x29), 2);
    // Two ships of strangers over his home: he sees them.
    std::vector<int> visitors;
    for (int s = 0; s < state.num_ships && visitors.size() < 2; ++s) {
        if (state.ships.u8(s, kShipOwner) == 2 && state.ships.u8(s, kShipMode) == 0) {
            visitors.push_back(s);
            state.ships.w16(s, kShipStar, home);
            state.ships.w16(s, 0x67, state.stars.u16(home, 0x0F));
            state.ships.w16(s, 0x69, state.stars.u16(home, 0x11));
        }
    }
    REQUIRE(visitors.size() == 2);
    store(game, state);
    save::PersonNumbers numbers;
    (void)copy_of(game, 0, numbers);
    const auto slot = static_cast<std::uint16_t>(visitors[0]);
    const auto first = save::his_ship(numbers, slot);
    REQUIRE(first.has_value());

    // In the same turn another stranger's ship stands at that place of the table, built later.
    state.ships.w8(slot, kShipOwner, 3);
    state.ships.w8(slot, 0x5D, 3);
    state.ships.w8(slot, 0, 'X');
    state.ships.w16(slot, kShipBuilt, 35001);
    store(game, state);
    (void)copy_of(game, 0, numbers);
    const auto second = save::his_ship(numbers, slot);
    REQUIRE(second.has_value());
    CHECK(second != first);
    CHECK_FALSE(save::ship_of_game(numbers, *first).has_value());  // an order for the lost one finds nothing

    // One of the next turn may get the number again, one of this turn not.
    state.ships.w8(slot, 0, 'Y');
    state.ships.w16(slot, kShipBuilt, 35002);
    store(game, state);
    (void)copy_of(game, 0, numbers);
    const auto third = save::his_ship(numbers, slot);
    REQUIRE(third.has_value());
    CHECK((third != first && third != second));
    state.stardate += 1;
    state.ships.w8(slot, 0, 'Z');
    state.ships.w16(slot, kShipBuilt, 35003);
    store(game, state);
    (void)copy_of(game, 0, numbers);
    CHECK(save::his_ship(numbers, slot) == std::min(*first, *second));

    // Out of sight it is forgotten, and a new name or another place does not make another ship of his own.
    const save::PersonNumbers before = numbers;
    int own = -1;
    for (int s = 0; s < state.num_ships && own < 0; ++s) {
        own = state.ships.u8(s, kShipOwner) == 0 && state.ships.u8(s, kShipMode) == 0 ? s : -1;
    }
    REQUIRE(own >= 0);
    const auto name = sim::apply_command(
        state, rules(),
        {.player = 0, .order = sim::RenameShip{.ship = static_cast<std::uint16_t>(own), .name = "New"}});
    REQUIRE(name.ok());
    state.ships.w8(visitors[1], kShipMode, 5);
    store(game, state);
    (void)copy_of(game, 0, numbers);
    CHECK(save::his_ship(numbers, static_cast<std::uint16_t>(own)) ==
          save::his_ship(before, static_cast<std::uint16_t>(own)));
    CHECK_FALSE(save::his_ship(numbers, static_cast<std::uint16_t>(visitors[1])).has_value());
}

// A ship another person scraps stays on his map until the turn runs (#1617), and so does its number, also when a new
// ship of that person has taken its place in the game.
TEST_CASE("person numbers: a ship scrapped in this turn keeps its number until the turn runs (#1722, #1617)",
          "[save][person-numbers]") {
    save::SaveFile game = new_game();
    save::set_game_mode(game, save::GameMode::hotseat);
    sim::TurnState state = state_of(game);
    const int home = state.planets.u8(state.players.u16(0, 0x29), 2);
    int ship = -1;
    for (int s = 0; s < state.num_ships && ship < 0; ++s) {
        ship = state.ships.u8(s, kShipOwner) == 1 && state.ships.u8(s, kShipMode) == 0 ? s : -1;
    }
    REQUIRE(ship >= 0);
    state.ships.w16(ship, kShipStar, home);
    state.ships.w16(ship, 0x67, state.stars.u16(home, 0x0F));
    state.ships.w16(ship, 0x69, state.stars.u16(home, 0x11));
    store(game, state);
    save::PersonNumbers numbers;
    const save::Bytes before = bytes_of(copy_of(game, 0, numbers));
    const auto slot = static_cast<std::uint16_t>(ship);
    const auto number = save::his_ship(numbers, slot);
    REQUIRE(number.has_value());

    const sim::Command order{.player = 1, .order = sim::ScrapShips{.ships = {slot}}};
    REQUIRE(sim::apply_command(state, rules(), order).ok());
    save::SaveFile after = game;
    store(after, state);
    save::note_before_orders(after, game, order);
    CHECK_FALSE(after.ships[slot].used());
    CHECK(bytes_of(copy_of(after, 0, numbers)) == before);
    CHECK(save::his_ship(numbers, slot) == number);
    // Something else stands in its place, built today under another name.
    save::Ship& other = after.ships[slot];
    other.mode = other.raw[kShipMode] = 6;
    other.owner = other.raw[kShipOwner] = 1;
    put16(other.raw, kShipBuilt, 35009);
    CHECK(bytes_of(copy_of(after, 0, numbers)) == before);
    CHECK(save::his_ship(numbers, slot) == number);
}

// The free places that the turn keeps for him are in the copy, but no more than one order needs.
TEST_CASE("person numbers: the free places do not tell how many ships there are (#1722)", "[save][person-numbers]") {
    const save::SaveFile& game = played();
    const auto kept = [](const save::SaveFile& g) {
        return std::ranges::count_if(g.ships, [](const save::Ship& s) { return !s.used() && s.owner == 0; });
    };
    save::PersonNumbers numbers;
    const save::SaveFile copy = copy_of(game, 0, numbers);
    REQUIRE(kept(game) > 7);
    CHECK(kept(copy) == 7);
}

TEST_CASE("person numbers: messages, reports, events and orders of a game keep their meaning (#1722)",
          "[save][person-numbers]") {
    save::SaveFile game = played();
    sim::TurnState state = state_of(game);
    int colony = -1, ship = -1;
    for (int c = 0; c < state.num_colonies; ++c) {
        colony = state.colonies.i8(c, 0) == 0 ? c : colony;
    }
    for (int s = 0; s < state.num_ships; ++s) {
        ship = state.ships.u8(s, kShipOwner) == 0 && state.ships.u8(s, kShipMode) == 0 ? s : ship;
    }
    REQUIRE((colony >= 0 && ship >= 0));
    const int planet = state.colonies.i16(colony, 2);
    // Events at his colony, his planet and his ship; an officer aboard; people on their way to the colony.
    const auto event = [&state](int kind, int target) {
        state.events.w8(kind, 0, 0);
        state.events.w8(kind, 1, 2);
        state.events.w16(kind, 3, target);
    };
    event(16, colony);
    event(11, planet);
    event(27, ship);
    state.leaders.w8(5, 0x23, 0);
    state.leaders.w16(5, 0x35, ship);
    state.leaders.w8(5, 0x39, 0);
    state.leaders.w8(5, 0x3A, 0);
    state.ships.w16(ship, kShipOfficer, 5);
    state.players.w16(0, 0x40, 1);
    state.players.w16(0, 0x42, static_cast<int>((planet & 0xFF) << 8));
    state.players.w16(0, 0x44, 0);
    store(game, state);
    std::vector<std::pair<int, sim::Message>> messages{
        {0, sim::colony_message(sim::ColonyNote::produced, planet).w(4, -100 - ship).w(6, 7)},
        {0, sim::beast_message(ship, 3, 0xFF, 0, true)}};
    save::share_message_queue(game, game);
    save::write_queued_messages(game, messages);

    save::PersonNumbers numbers;
    const save::SaveFile copy = copy_of(game, 0, numbers);
    const auto his_colony = save::his_colony(numbers, game, static_cast<std::uint16_t>(colony));
    const auto his_planet = save::his_planet(numbers, static_cast<std::uint16_t>(planet));
    const auto his_ship = save::his_ship(numbers, static_cast<std::uint16_t>(ship));
    REQUIRE((his_colony && his_planet && his_ship));
    const sim::TurnState seen = state_of(copy);
    CHECK(seen.events.u16(16, 3) == *his_colony);
    CHECK(seen.events.u16(11, 3) == *his_planet);
    CHECK(seen.events.u16(27, 3) == *his_ship);
    CHECK(seen.leaders.u16(5, 0x35) == *his_ship);
    CHECK(seen.ships.u16(*his_ship, kShipOfficer) == 5);
    CHECK((seen.players.u16(0, 0x42) >> 8) == (*his_planet & 0xFF));
    // The sentences of the summary are the same, and a click on the colony opens his.
    const auto told = save::queued_messages(copy, 0), of_game = save::queued_messages(game, 0);
    REQUIRE(told.size() == 2);
    for (std::size_t m = 0; m < told.size(); ++m) {
        const auto a = sim::summary_message(state_of(game), 0, of_game[m]), b = sim::summary_message(seen, 0, told[m]);
        CHECK(a.parts == b.parts);
        CHECK(b.colony == (a.colony < 0 ? -1 : int{*his_colony}));
    }
}

TEST_CASE("person numbers: what stands beside the game goes there and back (#1722)", "[save][person-numbers]") {
    const save::SaveFile& game = played();
    save::PersonNumbers numbers;
    (void)copy_of(game, 0, numbers);
    const auto colony = save::colony_of_game(numbers, game, 0);
    std::uint16_t ship = kNone;
    for (std::uint16_t s = 0; s < game.ships.size(); ++s) {
        ship = game.ships[s].used() && game.ships[s].owner == 0 ? s : ship;
    }
    REQUIRE((colony && ship != kNone));
    save::Sidecar beside;
    beside.build_waits = {format_build_wait({.empire = 0, .colony = *colony, .items = {7, 8}}),
                          format_build_wait({.empire = 0, .colony = 249, .items = {7}})};
    beside.scouts = {format_scout({.empire = 0, .ship = ship, .name = 77})};
    MessageLog log;
    log.add({.turn = 3,
             .place = EventPlace::colony,
             .number = *colony,
             .text = "colony",
             .anchor = game.colonies[*colony].planet});
    log.add({.turn = 3, .place = EventPlace::star, .number = 4, .text = "star"});
    log.add({.turn = 4, .place = EventPlace::colony, .number = 249, .text = "unknown"});
    beside.message_log = log.to_lines();
    beside.message_log.insert(beside.message_log.begin(), "@0");
    const save::Sidecar his = save::with_other_numbers(beside, numbers, game, false);
    REQUIRE(his.build_waits.size() == 1);  // a colony he does not know
    CHECK(parse_build_wait(his.build_waits[0])->colony == 0);
    CHECK(parse_scout(his.scouts.at(0))->ship == save::his_ship(numbers, ship));
    const auto lines = std::span{his.message_log}.subspan(1);
    const MessageLog told = MessageLog::from_lines(lines, kLogLimitMax);
    REQUIRE(told.size() == 3);
    CHECK(told.events()[0].number == 0);
    CHECK(told.events()[1].number == 4);
    CHECK(told.events()[2].place == EventPlace::none);
    CHECK(told.events()[2].text == "unknown");
    const save::Sidecar back = save::with_other_numbers(his, numbers, game, true);
    CHECK(back.build_waits.at(0) == beside.build_waits[0]);
    CHECK(back.scouts == beside.scouts);
    CHECK(std::ranges::equal(std::span{back.message_log}.first(3), std::span{beside.message_log}.first(3)));

    // #2224: a colony or fleet that is gone on the other side: the line leads to its star, as at one computer.
    const std::uint16_t planet = game.colonies[*colony].planet;
    const auto his_planet = save::his_planet(numbers, planet);
    REQUIRE(his_planet);
    for (const bool to_game : {false, true}) {
        INFO("back " << to_game);
        MessageLog gone;
        gone.add({.turn = 5,
                  .place = EventPlace::colony,
                  .number = 249,
                  .text = "lost colony",
                  .anchor = to_game ? *his_planet : planet});
        gone.add({.turn = 6, .place = EventPlace::fleet, .number = 499, .text = "lost fleet", .anchor = 4, .owner = 1});
        gone.add({.turn = 7, .place = EventPlace::fleet, .number = 499, .text = "nowhere", .anchor = 5000, .owner = 1});
        save::Sidecar lost;
        lost.message_log = gone.to_lines();
        const save::Sidecar there = save::with_other_numbers(lost, numbers, game, to_game);
        const MessageLog read = MessageLog::from_lines(there.message_log, kLogLimitMax);
        REQUIRE(read.size() == 3);
        CHECK(read.events()[0].place == EventPlace::star);
        CHECK(read.events()[0].number == int{game.planets[planet].star});
        CHECK(read.events()[1].place == EventPlace::star);
        CHECK(read.events()[1].number == 4);
        CHECK(read.events()[2].place == EventPlace::none);
    }
}

TEST_CASE("person numbers: the lines of a save, and lines that are none (#1722)", "[save][person-numbers]") {
    const save::SaveFile& game = played();
    save::PersonNumbers numbers;
    (void)copy_of(game, 1, numbers);
    std::vector<std::string> lines = save::number_lines(1, numbers);
    CHECK(save::parse_number_lines(lines, 1, game) == numbers);
    CHECK(save::parse_number_lines(lines, 0, game).empty());
    CHECK(save::number_lines(1, {}).empty());
    // Nonsense is left out and leads out of no table.
    for (const char* odd : {"", "1", "1 planets", "1 planets 0 65535", "1 planets 9999 1", "1 colony 0 9999 1 0",
                            "1 ship 0 9999 0 0 0 0 0", "1 ship 499 1 0 0 0 0 0", "1 ship 0 1 0 0 0 0 xyz",
                            "1 nothing 0 1", "x planets 0 1", "1 colony 0 1 2 0", "1 ship 0 1 0 0 0 0 0 0"}) {
        INFO(odd);
        const auto read = save::parse_number_lines(std::vector<std::string>{odd}, 1, game);
        CHECK(read.empty());
    }
    std::ranges::reverse(lines);
    const save::PersonNumbers mixed = save::parse_number_lines(lines, 1, game);
    for (const auto& s : mixed.ships) {
        CHECK((s.slot == kNone || s.slot < game.ships.size()));
    }
}

TEST_CASE("person numbers: a game for 13 empires and the largest galaxy (#1722)", "[save][person-numbers]") {
    save::SaveFile game = test::many_empires(new_game(3));
    REQUIRE(game.players.size() == save::kWidePlayerSlots);
    save::PersonNumbers numbers;
    const save::SaveFile copy = copy_of(game, 0, numbers);
    CHECK(copy.players.size() == game.players.size());
    CHECK(copy.planet_count == numbers.planets.size());
    CHECK(copy.planet_count < game.planet_count);
    CHECK(bytes_of(copy_of(game, 0, numbers)) == bytes_of(copy));
}

// A galaxy whose stars all have five planets has more than a byte can name (#1789), and his numbers go beyond it for
// planets that have a low one in the game.
TEST_CASE("person numbers: whoever knows more than 256 planets reads the right ones (#1722)",
          "[save][person-numbers]") {
    save::SaveFile game = new_game(3);
    REQUIRE(game.stars.size() == save::kStarSlots);
    constexpr std::size_t kExplored = 0x33, kOrbitList = 0x4A;
    for (std::size_t s = 0; s < game.star_count; ++s) {
        save::Star& star = game.stars[s];
        for (std::size_t o = 0; o < star.orbit.size() && game.planet_count < game.planets.size(); ++o) {
            if (star.orbit[o] != kNone) {
                continue;
            }
            const std::uint16_t p = game.planet_count++;
            save::Planet& planet = game.planets[p];
            planet = game.planets[0];
            planet.colony = kNone;
            put16(planet.raw, 0, kNone);
            planet.star = planet.raw[2] = static_cast<std::uint8_t>(s);
            planet.orbit = planet.raw[3] = static_cast<std::uint8_t>(o);
            star.orbit[o] = p;
            put16(star.raw, kOrbitList + 2 * o, p);
        }
    }
    REQUIRE(game.planet_count > 300);
    const sim::TurnState start = state_of(game);
    int colony = -1;
    for (int c = 0; c < start.num_colonies; ++c) {
        colony = start.colonies.i8(c, 0) == 0 ? c : colony;
    }
    REQUIRE(colony >= 0);
    const auto planet = static_cast<std::uint16_t>(start.colonies.i16(colony, 2));

    // Nobody who has seen little can tell from his copy how large the galaxy is.
    save::PersonNumbers few;
    const save::SaveFile small = copy_of(game, 1, few);
    REQUIRE(few.planets.size() < 256);
    CHECK(small.planets.size() == game.planets.size());

    for (std::size_t s = 0; s < game.star_count; ++s) {
        game.stars[s].raw[kExplored] |= 1U;
    }
    // He sees all of them, and his own came last but a few: in an order that the game cannot have, but he can.
    save::PersonNumbers numbers;
    (void)copy_of(game, 0, numbers);
    REQUIRE(numbers.planets.size() > 300);
    std::iter_swap(std::ranges::find(numbers.planets, planet), numbers.planets.end() - 3);
    const std::uint16_t his = save::his_planet(numbers, planet).value();
    REQUIRE(his > 255);
    REQUIRE(planet < 256);

    sim::TurnState state = state_of(game);
    state.players.w16(0, 0x40, 1);  // somebody on his way to the colony
    state.players.w16(0, 0x42, planet << 8);
    state.players.w16(0, 0x44, 0);
    std::array<std::uint8_t, sim::kSpyReportBytes> sabotage{};
    sabotage[3] = 1;
    sabotage[4] = 2;
    sabotage[6] = static_cast<std::uint8_t>(planet);
    sabotage[7] = 5;
    state.spy_reports = {sabotage};
    store(game, state);
    std::vector<std::pair<int, sim::Message>> messages{{0, sim::colony_message(sim::ColonyNote::produced, planet)}};
    save::share_message_queue(game, game);
    save::write_queued_messages(game, messages);

    const save::SaveFile copy = copy_of(game, 0, numbers);
    CHECK(save::his_planet(numbers, planet) == his);
    const sim::TurnState seen = state_of(copy);
    const std::uint32_t word = seen.players.u32(0, 0x42);
    CHECK((((word >> 8U) & 0xFFU) | (((word >> 26U) & 7U) << 8U)) == his);
    const auto deed = sim::next_spy_deed(seen, 0);
    REQUIRE(deed.has_value());
    CHECK(deed->planet == his);
    const auto told = save::queued_messages(copy, 0), of_game = save::queued_messages(game, 0);
    REQUIRE(told.size() == 1);
    const auto a = sim::summary_message(state_of(game), 0, of_game[0]), b = sim::summary_message(seen, 0, told[0]);
    CHECK(a.parts == b.parts);
    CHECK(b.colony == int{*save::his_colony(numbers, game, static_cast<std::uint16_t>(colony))});
    // Every planet is there, with what it is.
    REQUIRE(copy.planet_count == numbers.planets.size());
    for (std::uint16_t p = 0; p < copy.planet_count; ++p) {
        CHECK(copy.planets[p].star == game.planets[numbers.planets[p]].star);
        CHECK(copy.stars[copy.planets[p].star].orbit[copy.planets[p].orbit] == p);
    }
    // And his orders go to the right one.
    const auto order =
        sim::with_numbers({.player = 0, .order = sim::SettleStar{.star = 0, .planet = static_cast<std::int16_t>(his)}},
                          save::to_game_numbers(numbers, game));
    REQUIRE(order.has_value());
    CHECK(std::get<sim::SettleStar>(order->order).planet == planet);
}

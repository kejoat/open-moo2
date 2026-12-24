// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// A game of several humans at one computer without game data (#291, docs/re/hotseat.md): the start, many turns by
// command list with every human taking his seat, saving and loading in between, and what a human can see of another
// one's orders.
#include "openmoo2/save/seats.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <format>
#include <set>
#include <string>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/player_view.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;

namespace {

// Seats and seed of the games with several humans.
constexpr std::array<sim::HumanSetup, 4> kHumans{{{5, 0}, {2, 3}, {7, 1}, {11, 6}}};
constexpr std::uint32_t kSeed = 0x13572468;

// A new game's save with that many human players.
save::SaveFile new_game(std::size_t humans, std::uint8_t players) {
    sim::NewGameSettings s;
    s.players = players;
    s.galaxy_size = 1;
    s.tech_level = 1;
    auto built = save::build_new_game_save(
        test::make_input(s, kSeed, test::plain_picks(), std::span{kHumans}.first(humans)), "test");
    REQUIRE(built.has_value());
    return std::move(*built);
}

// Turn state of a save, and writing it back.
sim::TurnState state_of(const save::SaveFile& save) {
    auto state = save::to_turn_state(save, "test");
    REQUIRE(state.has_value());
    return std::move(*state);
}

void store(save::SaveFile& save, const sim::TurnState& state) {
    const auto err = save::apply_turn_state(save, state, "test");
    INFO((err ? err->message : std::string{}));
    REQUIRE_FALSE(err.has_value());
}

// The save as bytes.
std::vector<std::uint8_t> bytes_of(const save::SaveFile& save) {
    auto bytes = save::serialize_save(save);
    REQUIRE(bytes.has_value());
    return std::move(*bytes);
}

// The save as it is after writing and reading the file.
save::SaveFile written_and_read(const save::SaveFile& save) {
    auto again = save::parse_save(bytes_of(save), "again");
    REQUIRE(again.has_value());
    return std::move(*again);
}

// What one human orders in one turn: a tax rate, a research field when he has none, something to build, every ship
// somewhere. Orders the rules refuse change nothing.
void give_orders(sim::TurnState& state, const sim::TurnRules& rules, std::uint16_t empire, std::uint32_t roll) {
    const auto give = [&](const auto& order) {
        return sim::apply_command(state, rules, sim::Command{.player = empire, .order = order}).ok();
    };
    (void)give(sim::SetTaxRate{.percent = static_cast<std::uint8_t>(10 * (roll % 4))});
    if (state.players.u8(empire, 0x321) == 0) {
        bool chosen = false;
        for (int field = 1; field < 83 && !chosen; ++field) {
            for (int app = 1; app < 212 && !chosen; ++app) {
                chosen = give(sim::ChooseResearch{
                    .field = static_cast<std::uint8_t>((static_cast<std::uint32_t>(field) + roll) % 82 + 1),
                    .app = static_cast<std::uint16_t>(app)});
            }
        }
        CHECK(chosen);
    }
    for (int c = 0; c < state.num_colonies; ++c) {
        if (state.colonies.i8(c, 0) != static_cast<int>(empire)) {
            continue;
        }
        for (int building = 1; building < 48; ++building) {
            sim::SetBuildQueue queue{.colony = static_cast<std::uint16_t>(c)};
            queue.items.fill(-1);
            queue.items[0] = static_cast<std::int16_t>((building + static_cast<int>(roll)) % 48 + 1);
            if (give(queue)) {
                break;
            }
        }
    }
    for (int s = 0; s < state.num_ships; ++s) {
        if (state.ships.i8(s, 0x63) == static_cast<int>(empire) && state.ships.u8(s, 0x64) == 0) {
            (void)give(sim::MoveShips{.ships = {static_cast<std::uint16_t>(s)},
                                      .star = static_cast<std::uint8_t>((roll * 7 + static_cast<std::uint32_t>(s)) %
                                                                        static_cast<std::uint32_t>(state.num_stars))});
        }
    }
}

// One turn of everybody. Who sits down first changes from turn to turn.
void play_turn(save::SaveFile& save, const sim::TurnRules& rules, int turn, bool reload) {
    const auto seats = save::living_seats(save);
    for (std::size_t k = 0; k < seats.size(); ++k) {
        const std::uint16_t empire = seats[(k + static_cast<std::size_t>(turn)) % seats.size()].empire;
        const auto now = save::living_seats(save);
        CHECK_FALSE(std::ranges::find(now, empire, &save::Seat::empire)->done);
        sim::TurnState state = state_of(save);
        sim::take_seat(state, rules, empire);
        give_orders(state, rules, empire, static_cast<std::uint32_t>(turn * 5 + empire * 3));
        store(save, state);
        save::set_turn_done(save, empire, true);
        if (reload) {
            save = written_and_read(save);
        }
    }
    REQUIRE(std::ranges::all_of(save::living_seats(save), &save::Seat::done));
    sim::TurnState state = state_of(save);
    const sim::TurnReport report = sim::run_turn(state, rules);
    INFO("turn " << turn << ": " << report.error);
    REQUIRE(report.ok);
    store(save, state);
    save::clear_turn_done(save);
    save::clear_news_shown(save);
    if (reload) {
        save = written_and_read(save);
    }
}

}  // namespace

TEST_CASE("seats: a new game takes several humans, the computer gets the races and colours left", "[hotseat][save]") {
    for (const std::size_t humans : {std::size_t{2}, std::size_t{4}}) {
        const save::SaveFile save = new_game(humans, 6);
        CHECK(save::game_mode(save) == save::GameMode::hotseat);
        const auto seats = save::living_seats(save);
        REQUIRE(seats.size() == humans);
        std::set<int> races, banners;
        for (std::size_t p = 0; p < 6; ++p) {
            const auto& raw = save.players[p].raw;
            races.insert(raw[0x25]);
            banners.insert(raw[0x26]);
            CHECK((raw[save::kSeatControlOffset] == save::kHumanControl) == (p < humans));
            if (p < humans) {
                CHECK(raw[0x25] == kHumans[p].race);
                CHECK(raw[0x26] == kHumans[p].banner);
                CHECK(save.players[p].leader == (p == 0 ? "Ruler" : "Human" + std::to_string(p + 1)));
            }
        }
        CHECK(races.size() == 6);
        CHECK(banners.size() == 6);
    }
    CHECK(save::game_mode(new_game(1, 5)) == save::GameMode::single);
}

TEST_CASE("seats: a network game goes on with all its people at one computer (#605)", "[hotseat][save]") {
    save::SaveFile save = new_game(3, 6);
    save::set_game_mode(save, save::GameMode::network);
    for (std::size_t p = 0; p < 6; ++p) {  // the numbers of the computers in the network
        save.players[p].raw[save::kSeatLineOffset] = static_cast<std::uint8_t>(p < 3 ? p : 0);
    }
    save.players[1].raw[save::kSeatControlOffset] = 0;  // has left: the computer plays his empire since then
    const auto before = save.players;
    save::to_one_computer(save);
    CHECK(save::game_mode(save) == save::GameMode::hotseat);
    const auto seats = save::living_seats(save);
    REQUIRE(seats.size() == 2);
    CHECK(seats[0].empire == 0);
    CHECK(seats[1].empire == 2);
    for (std::size_t p = 0; p < 6; ++p) {
        CAPTURE(p);
        auto raw = save.players[p].raw;
        CHECK(raw[save::kSeatLineOffset] == 0xFF);
        CHECK(raw[save::kSeatLineOffset + 1] == 0xFF);
        raw[save::kSeatLineOffset] = before[p].raw[save::kSeatLineOffset];
        raw[save::kSeatLineOffset + 1] = before[p].raw[save::kSeatLineOffset + 1];
        CHECK(raw == before[p].raw);  // nothing else of an empire changes
    }
}

TEST_CASE("seats: games of two and of four humans go on the same after saving and loading", "[hotseat][save]") {
    const sim::TurnRules rules = test::turn_rules();
    for (const std::size_t humans : {std::size_t{2}, std::size_t{4}}) {
        save::SaveFile straight = new_game(humans, 5);
        save::SaveFile saved = straight;
        for (int turn = 0; turn < 40; ++turn) {
            INFO(humans << " humans, turn " << turn);
            play_turn(straight, rules, turn, false);
            play_turn(saved, rules, turn, true);
            REQUIRE(bytes_of(straight) == bytes_of(saved));
        }
        CHECK(straight.header.stardate_x10 == 35040);
        CHECK(save::game_mode(straight) == save::GameMode::hotseat);
        for (const save::Seat& seat : save::living_seats(straight)) {
            CHECK(straight.players[seat.empire].raw[0x31] <= 30);  // the tax rate of his last order
        }
    }
}

TEST_CASE("seats: the reports of a turn wait for the human they belong to", "[hotseat][save]") {
    const sim::TurnRules rules = test::turn_rules();
    save::SaveFile save = new_game(2, 5);
    play_turn(save, rules, 0, false);
    CHECK_FALSE(save::reports_done(save, 0));
    CHECK_FALSE(save::reports_done(save, 1));
    sim::TurnState state = state_of(save);
    sim::take_seat(state, rules, 1);
    (void)sim::apply_command(state, rules, {.player = 1, .order = sim::ReadReport{.kind = sim::ReadReport::Kind::all}});
    store(save, state);
    CHECK_FALSE(save::reports_done(save, 0));
    CHECK(save::to_game_state(save, "test")->current_player == 1);
}

TEST_CASE("seats: a human's map shows nothing of another human's orders", "[hotseat][save]") {
    const sim::TurnRules rules = test::turn_rules();
    save::SaveFile save = new_game(2, 5);
    for (int turn = 0; turn < 12; ++turn) {
        play_turn(save, rules, turn, false);
    }
    const auto seen_by_first = [](const save::SaveFile& game) {
        auto state = save::to_game_state(game, "test");
        REQUIRE(state.has_value());
        const sim::GalaxyView view = sim::galaxy_view(*state, 0, {});
        std::string out;
        for (const sim::StarSight& star : view.stars) {
            out += star.name + "/" + std::to_string(static_cast<int>(star.name_tone)) + " ";
        }
        for (const sim::FleetSight& fleet : view.fleets) {
            out += std::to_string(fleet.owner) + ":" + std::to_string(fleet.members.size()) + " ";
        }
        return out;
    };
    const std::string before = seen_by_first(save);
    sim::TurnState state = state_of(save);
    sim::take_seat(state, rules, 1);
    give_orders(state, rules, 1, 3);
    sim::take_seat(state, rules, 0);
    store(save, state);
    CHECK(seen_by_first(save) == before);
}

TEST_CASE("seats: an order of a talk needs the answer of the other human", "[hotseat][save][commands]") {
    const sim::TurnRules rules = test::turn_rules();
    save::SaveFile save = new_game(2, 4);
    play_turn(save, rules, 0, false);
    sim::TurnState state = state_of(save);
    sim::take_seat(state, rules, 0);
    constexpr int kMet = 0x584, kTradeTreaty = 0x62F, kTreaty = 0x627;
    state.players.w8(0, kMet + 1, 1);
    state.players.w8(1, kMet, 1);
    const auto give = [&](const std::string& text) {
        const auto command = sim::parse_command(text);
        INFO(text);
        REQUIRE(command.has_value());
        CHECK(sim::to_text(*command) == text);
        return sim::apply_command(state, rules, *command);
    };
    CHECK(give("propose 0 1 7 0").refusal == sim::CommandRefusal::unsupported);
    const sim::CommandResult no = give("declined propose 0 1 7 0");
    CHECK(no.ok());
    CHECK(no.answer == 0);
    CHECK(state.players.u8(0, kTradeTreaty + 1) == 0);
    const sim::CommandResult yes = give("agreed propose 0 1 7 0");
    CHECK(yes.ok());
    CHECK(yes.answer == 1);
    CHECK(state.players.u8(0, kTradeTreaty + 1) == 1);
    CHECK(state.players.u8(1, kTradeTreaty) == 1);
    CHECK(give("agreed propose 0 1 1 0").ok());
    CHECK(state.players.u8(1, kTreaty) == 1);
    CHECK(give("agreed war 0 1 1").ok());
    CHECK(state.players.u8(1, kTreaty) >= 4);
    state.game_mode = 0;  // not at one computer
    CHECK(give("agreed propose 0 1 3 0").refusal == sim::CommandRefusal::unsupported);
}

TEST_CASE("seats: a human's better offer is paid only when the other human takes it", "[hotseat][save][commands]") {
    const sim::TurnRules rules = test::turn_rules();
    save::SaveFile save = new_game(2, 4);
    play_turn(save, rules, 0, false);
    sim::TurnState state = state_of(save);
    sim::take_seat(state, rules, 0);
    constexpr int kMet = 0x584, kTradeTreaty = 0x62F, kTreasury = 0x32, kPatience = 0x691;
    state.players.w8(0, kMet + 1, 1);
    state.players.w8(1, kMet, 1);
    state.players.w16(0, kTreasury, 1000);
    const auto give = [&](const std::string& text) {
        const auto command = sim::parse_command(text);
        INFO(text);
        REQUIRE(command.has_value());
        CHECK(sim::to_text(*command) == text);
        return sim::apply_command(state, rules, *command);
    };
    const sim::AudienceOffers offers = sim::audience_offers(state, rules.diplomacy, rules.research, 0, 1);
    REQUIRE_FALSE(offers.gift_money.empty());
    const int sum = offers.gift_money.front();
    const int theirs = state.players.u16(1, kTreasury);
    const int patience = state.players.i16(0, kPatience);
    CHECK(give("agreed propose 0 1 7 0 1 7").refusal == sim::CommandRefusal::not_possible);  // no such amount
    CHECK(give(std::format("declined propose 0 1 7 0 1 {}", sum)).answer == 0);
    CHECK(state.players.u16(0, kTreasury) == 1000);
    CHECK(state.players.i16(0, kPatience) < patience);
    CHECK(give(std::format("agreed propose 0 1 7 0 1 {}", sum)).answer == 1);
    CHECK(state.players.u16(0, kTreasury) == 1000 - sum);
    CHECK(state.players.u16(1, kTreasury) == theirs + sum);
    CHECK(state.players.u8(1, kTradeTreaty) == 1);
}

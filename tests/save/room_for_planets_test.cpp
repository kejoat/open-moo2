// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Galaxies in the original's shape with more than 256 planets (#1789): a game of the Remake gets a star record more, so
// that everything that names a planet holds its whole number; a loaded one, too. And the section WIDE of the Remake's
// save (#1791). No game data.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/save/links.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/save/wide_save.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/events.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_small.hpp"

using namespace openmoo2;

namespace {

constexpr int kOwner = 0, kPlanet = 2, kPops = 0x0A, kPeople = 0x0C;  // colony
constexpr int kFreighters = 0x36, kUnderWay = 0x40, kList = 0x42;     // empire
constexpr std::uint32_t kWorker = 0x280;

// A galaxy of the original's shape and stars that the settings give, with more than 256 planets.
std::optional<save::NewGameStateInput> crowded_galaxy() {
    for (std::uint32_t seed = 1; seed <= 200; ++seed) {
        auto in = test::make_input(13, 3, 1, seed);
        auto settings = sim::new_game_galaxy_settings(in.settings, in.start, test::rules().leaders, seed);
        settings.options = sim::galaxy_options_from(
            std::vector<std::string>{"opt.galaxy.abundant_planets", "opt.galaxy.five_planet_homes"});
        auto made = sim::generate_galaxy(test::rules().galaxy, test::synthetic_inputs(), settings);
        REQUIRE(made.has_value());
        if (made->planets.size() > save::kPlanetsInAByte) {
            in.galaxy = std::move(*made);
            return in;
        }
    }
    return std::nullopt;
}

const save::NewGameStateInput& crowded() {
    static const std::optional<save::NewGameStateInput> found = crowded_galaxy();
    REQUIRE(found.has_value());
    return *found;
}

save::SaveFile game_of(save::NewGameStateInput in, bool room) {
    in.room_for_planets = room;
    auto built = save::build_new_game_save(in, "planets");
    INFO((built ? std::string{} : built.error().message));
    REQUIRE(built.has_value());
    return std::move(*built);
}

save::RemakeSave remake_of(const save::SaveFile& s) {
    auto r = save::from_original_save(s, std::nullopt, save::kOriginNewGame, "", "planets");
    INFO((r ? std::string{} : r.error().message));
    REQUIRE(r.has_value());
    return std::move(*r);
}

// Written as a Remake save and read again.
save::SaveFile saved_and_loaded(const save::SaveFile& s) {
    const auto file = save::serialize_remake_save(remake_of(s), "planets");
    REQUIRE(file.has_value());
    const auto read = save::parse_remake_save(*file, "planets");
    REQUIRE(read.has_value());
    auto back = save::to_game_save(*read, "planets");
    INFO((back ? std::string{} : back.error().message));
    REQUIRE(back.has_value());
    return std::move(*back);
}

sim::TurnState state_of(const save::SaveFile& s) {
    auto t = save::to_turn_state(s, "planets");
    REQUIRE(t.has_value());
    return std::move(*t);
}

// A colony of `people` people of empire 0 on planet `planet`, in the record `c`.
void settle(sim::TurnState& t, int c, int planet, int people) {
    for (int o = 0; o < t.colonies.record_size(); ++o) {
        t.colonies.w8(c, o, 0);
    }
    t.colonies.w16(c, kPlanet, planet);
    t.colonies.w8(c, kPops, people);
    for (int k = 0; k < people; ++k) {
        t.colonies.w32(c, kPeople + 4 * k, kWorker);
    }
    t.planets.w16(planet, 0, c);
    t.num_colonies = std::max(t.num_colonies, c + 1);
}

int home_of(const sim::TurnState& t) {
    int c = 0;
    while (t.colonies.i8(c, kOwner) != 0) {
        ++c;
    }
    return c;
}

// What became of a colonist of empire 0 who flew to `planet`.
struct Journey {
    int there = 0;  // people on the planet at the end, one lived there before
    int lost = 0;
    int told = -1;  // the planet the report names
};
Journey send_to(save::SaveFile game, int planet, bool save_between) {
    const sim::TurnRules rules = test::turn_rules();
    sim::TurnState t = state_of(game);
    const int home = home_of(t);
    const int target = t.num_colonies + 1;
    settle(t, target, planet, 1);
    t.players.w16(0, kFreighters, 100);
    REQUIRE(t.players.i16(0, kUnderWay) == 0);
    const int before = t.colonies.u8(home, kPops);
    REQUIRE(before > 1);
    const auto order = sim::apply_command(
        t, rules,
        {.player = 0,
         .order = sim::SendColonists{
             .from = static_cast<std::uint16_t>(home), .pop = 0, .to = static_cast<std::uint16_t>(target)}});
    INFO(order.message);
    REQUIRE(order.ok());
    REQUIRE(t.players.i16(0, kUnderWay) == 1);
    if (save_between) {
        REQUIRE_FALSE(save::apply_turn_state(game, t, "planets").has_value());
        t = state_of(saved_and_loaded(game));
    }
    Journey out;
    for (int turn = 0; turn < 16 && t.players.i16(0, kUnderWay) > 0; ++turn) {
        sim::pop_transports_step(
            t, [](int, int) { return 20; }, [&out](int, int to, int, int, bool, sim::SettlersLost) { out.told = to; });
    }
    out.there = t.colonies.u8(target, kPops);
    out.lost = before + 1 - t.players.i16(0, kUnderWay) - t.colonies.u8(home, kPops) - out.there;
    return out;
}

// Colonist `k` of empire `e` on their way, as the save holds the word.
std::uint32_t under_way(const save::SaveFile& s, std::size_t e, std::size_t k) {
    std::uint32_t w = 0;
    for (std::size_t b = 4; b-- > 0;) {
        w = (w << 8) | s.players[e].raw[static_cast<std::size_t>(kList) + 4 * k + b];
    }
    return w;
}

save::Bytes bytes_of(const save::SaveFile& s) {
    auto b = save::serialize_save(s, "planets");
    REQUIRE(b.has_value());
    return std::move(*b);
}

}  // namespace

TEST_CASE("room for planets: colonists reach every planet of a crowded galaxy (#1789)", "[limits][save][transport]") {
    const save::NewGameStateInput& in = crowded();
    const int planets = static_cast<int>(in.galaxy.planets.size());
    INFO(planets << " planets");
    const save::SaveFile with_room = game_of(in, true);
    CHECK(with_room.stars.size() == save::kStarSlots + 1);
    CHECK(with_room.planets.size() == save::kPlanetSlots + 5);
    const save::SaveFile as_original = game_of(in, false);
    CHECK(as_original.planets.size() == save::kPlanetSlots);
    // The first planet from a number on without a colony and at another star than home.
    const sim::TurnState t = state_of(with_room);
    const int home_star = t.planets.u8(t.colonies.i16(home_of(t), kPlanet), 2);
    const auto free_from = [&t, planets, home_star](int from) {
        int p = from;
        while (p < planets && (t.planets.i16(p, 0) != -1 || t.planets.u8(p, 2) == home_star)) {
            ++p;
        }
        return p < planets ? p : -1;
    };
    int above = 0;
    for (const int from : {200, 255, 256, 257, planets - 1}) {
        const int planet = free_from(from);
        if (planet < 0) {
            continue;
        }
        above += planet > 255 ? 1 : 0;
        for (const bool save_between : {false, true}) {
            INFO("planet " << planet << ", saved on the way " << save_between);
            const Journey now = send_to(with_room, planet, save_between);
            CHECK(now.there == 2);
            CHECK(now.lost == 0);
            CHECK(now.told == planet);
            // Classic, and every game before: a planet above 255 is another one.
            const Journey before = send_to(as_original, planet, save_between);
            CHECK(before.there == (planet > 255 ? 1 : 2));
            CHECK(before.told == planet % 256);
        }
    }
    CHECK(above > 0);
}

TEST_CASE("room for planets: only a galaxy with more than 256 planets changes (#1789)", "[limits][save]") {
    const auto small = test::make_input(8, 3, 1, 77);
    REQUIRE(small.galaxy.planets.size() <= save::kPlanetsInAByte);
    save::SaveFile game = game_of(small, true);
    CHECK((bytes_of(game) == bytes_of(game_of(small, false))));
    const auto before = bytes_of(game);
    CHECK_FALSE(save::give_planets_room(game));
    CHECK((bytes_of(game) == before));
    CHECK(save::to_original_save(remake_of(game), "planets").has_value());

    save::SaveLayout layout;
    CHECK(save::with_room_for_planets(layout, 256).original_galaxy());
    CHECK(save::with_room_for_planets(layout, 257).planet_slots == 365);
    CHECK(save::with_room_for_planets(layout, 257).star_slots == 73);
    layout.star_slots = 109;
    layout.planet_slots = 545;
    CHECK(save::with_room_for_planets(layout, 500).planet_slots == 545);  // it has them
}

TEST_CASE("room for planets: a loaded game gets the records, and old words name what they named (#1789)",
          "[limits][save][transport]") {
    save::SaveFile game = game_of(crowded(), false);
    // On the way to planet 300 as every program until now wrote it (its byte: 44), with rests in the bits that count
    // from now on.
    constexpr std::uint32_t kWord = (44U << 8) | (3U << 20) | (1U << 24);
    save::SaveFile old = game;
    old.players[0].raw[static_cast<std::size_t>(kUnderWay)] = 1;
    for (std::size_t b = 0; b < 4; ++b) {
        old.players[0].raw[static_cast<std::size_t>(kList) + b] =
            static_cast<std::uint8_t>((kWord | (5U << 26)) >> (8 * b));
    }
    REQUIRE(save::give_planets_room(old));
    CHECK(old.stars.size() == save::kStarSlots + 1);
    CHECK(old.planets.size() == save::kPlanetSlots + 5);
    CHECK(old.star_count == game.star_count);
    CHECK(old.planet_count == game.planet_count);
    CHECK(under_way(old, 0, 0) == kWord);
    CHECK_FALSE(save::broken_link(old).has_value());
    CHECK_FALSE(save::give_planets_room(old));  // once
    CHECK(saved_and_loaded(old).planets.size() == save::kPlanetSlots + 5);
    // The original cannot hold it any more, and that is said.
    CHECK_FALSE(save::to_original_save(remake_of(old), "planets").has_value());

    // Without colonists on their way the game goes on as it would have.
    save::SaveFile loaded = game;
    REQUIRE(save::give_planets_room(loaded));
    const sim::TurnRules rules = test::turn_rules();
    sim::TurnState old_way = state_of(game), new_way = state_of(loaded);
    for (int turn = 0; turn < 25; ++turn) {
        INFO("turn " << turn);
        REQUIRE(sim::run_turn(old_way, rules).ok);
        REQUIRE(sim::run_turn(new_way, rules).ok);
        REQUIRE(old_way.rng.seed() == new_way.rng.seed());
        REQUIRE((old_way.colonies.bytes() == new_way.colonies.bytes()));
        REQUIRE((old_way.ships.bytes() == new_way.ships.bytes()));
        const auto& a = old_way.planets.bytes();
        const auto& b = new_way.planets.bytes();
        REQUIRE(std::equal(a.begin(), a.end(), b.begin()));
    }
    CHECK(new_way.planets.faults() == 0);
    CHECK(new_way.stars.faults() == 0);
}

TEST_CASE("large numbers: a supernova that needs more than 32,767 is saved, and an older program refuses it (#1791)",
          "[limits][save][remake]") {
    constexpr std::size_t kSlot = 0x31FDA + 9 * static_cast<std::size_t>(sim::kSupernova) - save::kTailOffset;
    // A game in which star 1 needs what the slot's two values say.
    const auto game_with = [](int first, int second) {
        save::SaveFile game = game_of(test::make_input(3, 1, 1, 4711), true);
        sim::TurnState t = state_of(game);
        t.events.w8(sim::kSupernova, 0, 0);
        t.events.w8(sim::kSupernova, 1, sim::ev_running);
        t.events.w8(sim::kSupernova, 2, 13);
        t.events.w16(sim::kSupernova, 3, 1);
        t.events.w16(sim::kSupernova, 5, first);
        t.events.w16(sim::kSupernova, 7, second);
        REQUIRE_FALSE(save::apply_turn_state(game, t, "planets").has_value());
        return game;
    };
    CHECK_FALSE(remake_of(game_with(1200, 1300)).wide_numbers.has_value());

    const save::SaveFile game = game_with(38935, 0x8000);
    const save::RemakeSave made = remake_of(game);
    REQUIRE(made.wide_numbers.has_value());
    CHECK(made.wide_numbers->supernova == 38935);
    const auto file = save::serialize_remake_save(made, "planets");
    REQUIRE(file.has_value());
    const std::string text{"supernova 38935\n"};
    const auto at = std::search(file->begin(), file->end(), text.begin(), text.end());
    REQUIRE(at != file->end());
    // A capital letter in front: a program that does not know the section refuses the game.
    CHECK(std::string(at - 8, at - 4) == "WIDE");
    CHECK((state_of(saved_and_loaded(game)).events.bytes() == state_of(game).events.bytes()));

    SECTION("the section and the slot have to agree") {
        save::RemakeSave other = made;
        other.wide_numbers->supernova = 38934;
        CHECK_FALSE(save::to_game_save(other, "planets").has_value());
        other = remake_of(game_with(1200, 1300));
        other.wide_numbers = made.wide_numbers;
        CHECK_FALSE(save::to_game_save(other, "planets").has_value());
    }
    SECTION("a save of before has no such mark: its second value means nothing") {
        save::RemakeSave old = made;
        old.wide_numbers.reset();
        const auto read = save::to_game_save(old, "planets");
        REQUIRE(read.has_value());
        const sim::TurnState t = state_of(*read);
        CHECK(sim::work_left(t.events.i16(sim::kSupernova, 5), t.events.i16(sim::kSupernova, 7)) == 38935 - 65536);
    }
    SECTION("a save of the original that looks as if it had the mark") {
        // 2,521 research in 13 turns: the original writes 32,773 into both values.
        save::SaveFile original = game_with(2521 * 13, 2521 * 13);
        save::drop_false_wide_marks(original);
        CHECK_FALSE(remake_of(original).wide_numbers.has_value());
        const sim::TurnState t = state_of(original);
        CHECK(t.events.i16(sim::kSupernova, 5) == 2521 * 13 - 65536);
        // Nothing else is touched.
        save::SaveFile other = game_with(1200, 1300);
        const auto before = bytes_of(other);
        save::drop_false_wide_marks(other);
        CHECK((bytes_of(other) == before));
    }
    SECTION("the original counts on from the most its field holds") {
        const auto original = save::to_original_save(made, "planets");
        REQUIRE(original.has_value());
        CHECK(int{original->tail[kSlot + 5]} == 0xFF);
        CHECK(int{original->tail[kSlot + 6]} == 0x7F);
    }
    SECTION("a damaged section") {
        for (const std::string& line :
             {std::string{"supernova 3893x\n"}, std::string{"supernovx 38935\n"}, std::string(text.size(), '\n')}) {
            INFO(line);
            save::Bytes bytes = *file;
            std::ranges::copy(line, bytes.begin() + (at - file->begin()));
            const auto read = save::parse_remake_save(bytes, "x", save::RemakeReadOptions{.check_integrity = false});
            CHECK_FALSE(read.has_value());
        }
    }
}

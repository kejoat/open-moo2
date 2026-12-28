// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The rule opt.newgame.room_for_ships (#1382, docs/design/large-galaxies.md): which new games get the longer tables of
// colonies and ships, that such a game plays the same when it is saved and loaded, who refuses it, and the section ROOM
// of the Remake's save. No game data.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/save/game_state.hpp"
#include "openmoo2/save/links.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/remake_save.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/rule_options.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;

namespace {

save::Bytes bytes_of(const save::SaveFile& s) {
    auto b = save::serialize_save(s, "room");
    INFO((b ? std::string{} : b.error().message));
    REQUIRE(b.has_value());
    return std::move(*b);
}

save::RemakeSave remake_of(const save::SaveFile& s) {
    auto r = save::from_original_save(s, std::nullopt, save::kOriginNewGame, "", "room");
    INFO((r ? std::string{} : r.error().message));
    REQUIRE(r.has_value());
    return std::move(*r);
}

// The words of a refusal; empty = the game can be played.
std::string refused(const save::RemakeSave& r) {
    const auto game = save::to_game_save(r, "room");
    return game ? std::string{} : game.error().message;
}

// Everything for a new game with these options of the galaxy.
save::NewGameStateInput input_of(std::uint8_t empires, std::uint8_t size, const std::vector<std::string>& galaxy) {
    constexpr std::uint32_t kSeed = 0x13572468;
    auto in = test::make_input(empires, size, 1, kSeed);
    if (!galaxy.empty()) {
        auto settings = sim::new_game_galaxy_settings(in.settings, in.start, test::rules().leaders, kSeed);
        settings.options = sim::galaxy_options_from(galaxy);
        auto made = sim::generate_galaxy(test::rules().galaxy, test::synthetic_inputs(), settings);
        REQUIRE(made.has_value());
        in.galaxy = std::move(*made);
    }
    return in;
}

// A new game for nine empires in a medium galaxy: 72 stars' room, so 360 planets.
save::SaveFile nine_empires() {
    auto in = input_of(9, 1, {});
    in.room_for_ships = true;
    auto game = save::build_new_game_save(in, "room");
    REQUIRE(game.has_value());
    return std::move(*game);
}

}  // namespace

TEST_CASE("room for ships: the rule is one of the Remake and on at first (#1382)", "[limits][rules]") {
    const auto* rule = sim::find_rule_option(sim::rule_option_registry(), "opt.newgame.room_for_ships");
    REQUIRE(rule != nullptr);
    CHECK(rule->implemented);
    const auto in = [](sim::RuleMode mode) {
        const auto on = sim::preset_options(sim::rule_option_registry(), mode, sim::default_preset(mode));
        return std::ranges::find(on, "opt.newgame.room_for_ships") != on.end();
    };
    CHECK(in(sim::RuleMode::remake));
    CHECK_FALSE(in(sim::RuleMode::classic));
    const std::vector<std::string> asked{"opt.newgame.room_for_ships"};
    CHECK_FALSE(sim::validate_rule_options(sim::rule_option_registry(), sim::RuleMode::classic, asked).has_value());
}

TEST_CASE("room for ships: only games that no save of the original can hold get the longer tables (#1382)",
          "[limits][save]") {
    struct Game {
        std::uint8_t empires, size;
        std::vector<std::string> galaxy;
        bool more;
    };
    const std::vector<Game> games{{8, 3, {}, false},
                                  {5, 0, {"opt.galaxy.half_more_stars"}, true},
                                  {8, 1, {"opt.galaxy.wide"}, true},
                                  {9, 1, {}, true},
                                  {13, 3, {"opt.galaxy.triple_stars"}, true},
                                  {13, 3, {"opt.galaxy.shape_32_9", "opt.galaxy.triple_stars"}, true}};  // 254 stars
    const sim::TurnRules rules = test::turn_rules();
    for (const Game& g : games) {
        INFO("empires " << int{g.empires} << ", size " << int{g.size} << ", options " << g.galaxy.size());
        auto in = input_of(g.empires, g.size, g.galaxy);
        const auto off = save::build_new_game_save(in, "off");
        in.room_for_ships = true;
        auto on = save::build_new_game_save(in, "on");
        REQUIRE(off.has_value());
        REQUIRE(on.has_value());
        CHECK(off->colonies.size() == save::kColonySlots);
        CHECK(off->ships.size() == save::kShipSlots);
        CHECK((bytes_of(*off) == bytes_of(*on)) == !g.more);
        CHECK(remake_of(*off).room.has_value() == false);
        if (!g.more) {
            continue;
        }
        CHECK(on->colonies.size() == on->planets.size());
        CHECK(on->ships.size() == static_cast<std::size_t>(sim::kMostShipSlots));
        const auto direct = save::check_original_layout(*on, "on");
        REQUIRE(direct.has_value());
        CHECK(direct->code == save::SaveErrorCode::not_original_layout);
        CHECK_FALSE(save::to_original_save(remake_of(*on), "on").has_value());
        // Turns, straight through and with the Remake's save in between.
        auto through = save::to_turn_state(*on, "on");
        REQUIRE(through.has_value());
        CHECK(through->ships.count() == sim::kMostShipSlots);
        for (int turn = 0; turn < 12; ++turn) {
            INFO("turn " << turn);
            REQUIRE(sim::run_turn(*through, rules).ok);
            auto left = save::to_turn_state(*on, "on");
            REQUIRE(left.has_value());
            REQUIRE(sim::run_turn(*left, rules).ok);
            REQUIRE_FALSE(save::apply_turn_state(*on, *left, "on").has_value());
            const save::RemakeSave remake = remake_of(*on);
            const auto file = save::serialize_remake_save(remake, "on");
            REQUIRE(file.has_value());
            const auto read = save::parse_remake_save(*file, "on");
            REQUIRE(read.has_value());
            CHECK(*read == remake);
            auto back = save::to_game_save(*read, "on");
            INFO((back ? std::string{} : back.error().message));
            REQUIRE(back.has_value());
            REQUIRE((bytes_of(*back) == bytes_of(*on)));
            *on = std::move(*back);
        }
        const auto end = save::to_turn_state(*on, "on");
        REQUIRE(end.has_value());
        CHECK((end->ships.bytes() == through->ships.bytes()));
        CHECK((end->colonies.bytes() == through->colonies.bytes()));
        CHECK((end->players.bytes() == through->players.bytes()));
    }
}

TEST_CASE("room for ships: the section ROOM and both tables have to belong together (#1382)",
          "[limits][save][remake]") {
    const save::RemakeSave made = remake_of(nine_empires());
    REQUIRE(made.room.has_value());
    CHECK(made.room->ships == 2000);
    CHECK(made.room->colonies == 360);
    CHECK(refused(made).empty());
    save::RemakeSave r = made;
    SECTION("without the section") {
        r.room.reset();
        CHECK(refused(r).find("table colony has 360 slots, the game holds 250") != std::string::npos);
    }
    SECTION("another number than the table") {
        r.room->ships = 1999;
        CHECK(refused(r).find("table ship has 2000 slots, the game holds 1999") != std::string::npos);
    }
    SECTION("more or fewer than there can be, or the original's numbers") {
        for (const auto& [colonies, ships] : std::vector<std::pair<std::uint32_t, std::uint32_t>>{
                 {360, 2001}, {1276, 2000}, {249, 2000}, {360, 499}, {250, 500}, {0xFFFFFFFF, 0xFFFFFFFF}}) {
            INFO(colonies << " and " << ships);
            r.room = {.colonies = colonies, .ships = ships};
            CHECK(refused(r).find("room for") != std::string::npos);
        }
    }
    SECTION("a line that is no number, comes twice, is missing or unknown") {
        const auto good = save::serialize_remake_save(r, "room");
        REQUIRE(good.has_value());
        const std::string text = "colonies 360\nships 2000\n";
        for (const std::string line : {"ships 200x\n", "colonies 1\n", "places 200\n", ""}) {
            INFO("second line " << line);
            std::string other = "colonies 360\n" + line;
            other.resize(text.size(), '\n');  // empty lines count for nothing
            save::Bytes bytes = *good;
            const auto at = std::search(bytes.begin(), bytes.end(), text.begin(), text.end());
            REQUIRE(at != bytes.end());
            std::ranges::copy(other, at);
            const auto read = save::parse_remake_save(bytes, "x", save::RemakeReadOptions{.check_integrity = false});
            CHECK_FALSE(read.has_value());
        }
    }
}

TEST_CASE("room for ships: a damaged save is refused or read, and what a load would take plays a turn (#1382)",
          "[limits][save][remake]") {
    const auto file = save::serialize_remake_save(remake_of(nine_empires()), "room");
    REQUIRE(file.has_value());
    const save::Bytes& good = *file;
    const sim::TurnRules rules = test::turn_rules();
    std::uint32_t x = 1382;
    const auto random = [&x](std::size_t n) {
        x = x * 1664525U + 1013904223U;
        return static_cast<std::size_t>(x >> 8U) % n;
    };
    int refused_files = 0, played = 0;
    const auto try_all = [&](const save::Bytes& b) {
        const auto r = save::parse_remake_save(b, "x", save::RemakeReadOptions{.check_integrity = false});
        if (!r) {
            ++refused_files;
            return;
        }
        (void)save::to_original_save(*r, "x");
        const auto s = save::to_game_save(*r, "x");
        if (!s || save::broken_link(*s)) {
            ++refused_files;
            return;
        }
        (void)save::to_game_state(*s, "x");
        if (auto turn = save::to_turn_state(*s, "x"); turn && played < 40) {
            (void)sim::run_turn(*turn, rules);
            ++played;
        }
    };
    // Where the sections begin, then their first bytes and bytes anywhere, one to three at once.
    std::vector<std::size_t> heads;
    for (std::size_t pos = 20; pos + 8 <= good.size();) {
        heads.push_back(pos);
        pos += 8 + static_cast<std::size_t>(good[pos + 4] | good[pos + 5] << 8 | good[pos + 6] << 16);
    }
    for (int n = 0; n < 600; ++n) {
        save::Bytes b = good;
        for (int k = 0; k <= n % 3; ++k) {
            const std::size_t at = n % 2 == 0 ? heads[random(heads.size())] + random(40) : random(b.size());
            if (at < b.size()) {
                b[at] = static_cast<std::uint8_t>(random(256));
            }
        }
        try_all(b);
    }
    for (int n = 0; n < 60; ++n) {
        try_all(save::Bytes(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(random(good.size()))));
    }
    CHECK(refused_files > 100);
    CHECK(played > 10);
}

// Every size and star step in the original's shape: more stars than the original's get the longer tables with the
// rule (#1823), and only the original's four maps can be given back to the original (#1822).
TEST_CASE("room for ships: every size and star step, its tables and whether the original can hold it (#1822, #1823)",
          "[limits][save]") {
    struct Step {
        const char* id;
        bool more;
    };
    constexpr std::array<Step, 8> kSteps{{{"opt.galaxy.half_stars", false},
                                          {"opt.galaxy.three_quarter_stars", false},
                                          {"", false},
                                          {"opt.galaxy.quarter_more_stars", true},
                                          {"opt.galaxy.half_more_stars", true},
                                          {"opt.galaxy.three_quarters_more_stars", true},
                                          {"opt.galaxy.double_stars", true},
                                          {"opt.galaxy.triple_stars", true}}};
    for (std::uint8_t size = 0; size < 4; ++size) {
        for (const Step& step : kSteps) {
            INFO("size " << int{size} << " " << step.id);
            auto in = input_of(2, size, *step.id == 0 ? std::vector<std::string>{} : std::vector<std::string>{step.id});
            in.room_for_ships = true;
            const auto game = save::build_new_game_save(in, "steps");
            REQUIRE(game.has_value());
            CHECK((game->ships.size() > save::kShipSlots) == step.more);
            CHECK(save::to_original_save(remake_of(*game), "steps").has_value() == !step.more);
        }
    }
}

// A small or medium galaxy with more stars of before #1823 kept the original's tables: its map is refused.
TEST_CASE("room for ships: a map the original does not have is not exported (#1822)", "[limits][save]") {
    const auto game = save::build_new_game_save(input_of(2, 0, {}), "map");
    REQUIRE(game.has_value());
    save::Bytes bytes = bytes_of(*game);
    const auto put16 = [&bytes](std::size_t at, int v) {
        bytes[at] = static_cast<std::uint8_t>(v & 0xFF);
        bytes[at + 1] = static_cast<std::uint8_t>(v >> 8);
    };
    put16(save::kWholeGalaxyScaleOffset, 12);
    put16(save::kGalaxyWidthOffset, 607);
    put16(save::kGalaxyHeightOffset, 480);
    const auto patched = save::parse_save(bytes, "map");
    REQUIRE(patched.has_value());
    const auto exported = save::to_original_save(remake_of(*patched), "map");
    REQUIRE_FALSE(exported.has_value());
    CHECK(exported.error().code == save::RemakeErrorCode::does_not_fit);
    CHECK(exported.error().message.find("607 x 480 at scale 12") != std::string::npos);
}

// Not part of a normal run: prints a number for the map of every size, star step and some seeds, so that a change of
// the tables is shown to leave the galaxy of a seed as it was (#1823).
TEST_CASE("room for ships: a number for every map, to compare two programs", "[.galaxy-prints]") {
    const std::vector<std::string> steps{
        "opt.galaxy.half_stars",         "opt.galaxy.three_quarter_stars", "",
        "opt.galaxy.quarter_more_stars", "opt.galaxy.half_more_stars",     "opt.galaxy.three_quarters_more_stars",
        "opt.galaxy.double_stars",       "opt.galaxy.triple_stars"};
    for (std::uint8_t size = 0; size < 4; ++size) {
        for (const std::string& step : steps) {
            for (const int wished : {2, 5, 8}) {
                // No more empires than the galaxy of this step holds.
                const auto options = step.empty() ? std::vector<std::string>{} : std::vector<std::string>{step};
                const auto empires = static_cast<std::uint8_t>(
                    std::min(wished, sim::most_empires(size, sim::galaxy_options_from(options))));
                for (const std::uint32_t seed : {1U, 77U, 0x13572468U, 0xBADF00DU}) {
                    for (const std::uint8_t tech : {std::uint8_t{0}, std::uint8_t{3}}) {
                        auto s = sim::new_game_galaxy_settings(test::make_input(empires, size, tech, seed).settings,
                                                               test::make_input(empires, size, tech, seed).start,
                                                               test::rules().leaders, seed);
                        s.options = sim::galaxy_options_from(options);
                        const auto g = sim::generate_galaxy(test::rules().galaxy, test::synthetic_inputs(), s);
                        std::uint64_t h = 1469598103934665603ULL;
                        const auto add = [&h](std::uint64_t v) { h = (h ^ v) * 1099511628211ULL; };
                        if (g) {
                            auto in = test::make_input(empires, size, tech, seed);
                            in.galaxy = *g;
                            const auto built = save::build_new_game_save(in, "p");
                            REQUIRE(built.has_value());
                            const auto st = save::to_turn_state(*built, "p");
                            REQUIRE(st.has_value());
                            add(g->draws);
                            add(g->rng_after);
                            add(st->rng.seed());
                            // The records in use; the tables' own length is what differs between the two programs.
                            const auto records = [&](const sim::RecordTable& t, int n) {
                                const auto& all = t.bytes();
                                const std::size_t used =
                                    all.size() / static_cast<std::size_t>(t.count()) * static_cast<std::size_t>(n);
                                for (std::size_t k = 0; k < used; ++k) {
                                    add(static_cast<std::uint8_t>(all[k]));
                                }
                            };
                            records(st->stars, st->num_stars);
                            records(st->planets, st->num_planets);
                            records(st->colonies, st->num_colonies);
                            records(st->ships, st->num_ships);
                        }
                        std::printf("PRINT %d %s %d %u %d %d %016llx\n", int{size}, step.c_str(), int{empires}, seed,
                                    int{tech}, g ? 1 : 0, static_cast<unsigned long long>(h));
                        (void)std::fflush(stdout);  // a program that ends early still says how far it came
                    }
                }
            }
        }
    }
}

// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What happens in a game, told to the scripts of mods (#2802): colonies, technologies, battles; the share of work they
// have; the dice of a script; the three orders for research, people and what a planet has. Made-up names, real rules.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <chrono>
#include <format>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../src/mods/src/script_moments.hpp"
#include "openmoo2/mods/script.hpp"
#include "openmoo2/sim/map_counts.hpp"
#include "openmoo2/sim/mission.hpp"
#include "openmoo2/sim/turn.hpp"
#include "script_play.hpp"

using Catch::Matchers::ContainsSubstring;
using namespace openmoo2;
using namespace script_play;
using sim::CampaignOrder;
using Order = sim::CampaignOrderKind;

namespace {

constexpr int kColonyOwner = 0, kColonyPlanet = 2, kColonyOutpost = 6, kPeople = 0x0A, kTechnology = 0x117;
constexpr int kResearchStore = 0x1EB, kResearchField = 0x321, kPlanetSpecial = 0x0F, kPlanetKind = 4;
constexpr int kStarSpecial = 0x28, kStarFindTold = 0x70;

constexpr std::array<std::string_view, 12> kNames{"who",      "star",   "planet", "outpost", "technology", "attacker",
                                                  "defender", "winner", "left",   "log",     "last",       "n"};

// A mod that remembers numbers under these names; `set` puts one into its place.
std::shared_ptr<const mods::Mod> noting(const std::string& script, const std::string& id = "test.script") {
    std::string variables;
    for (const std::string_view name : kNames) {
        variables += std::format(R"({}{{"id": "{}", "type": "counter", "min": -1000000000, "max": 1000000000}})",
                                 variables.empty() ? "" : ", ", name);
    }
    return mod_of("local function set(name, value) act.add(name, value - game.counter(name)) end\n" + script, id,
                  "\"variables\": [" + variables + "]");
}

// Writes down everything a moment says, and the kinds of one turn in their order: 1 to 4, and 5 for the end of the
// turn.
constexpr const char* kNoteAll = R"(
on('colony_founded', function(e)
  act.add('n', 1) set('log', game.counter('log') * 10 + 1)
  set('who', e.who) set('star', e.star) set('planet', e.planet) set('outpost', e.outpost and 1 or 0)
end)
on('colony_lost', function(e)
  act.add('n', 1) set('log', game.counter('log') * 10 + 2)
  set('who', e.who) set('star', e.star) set('planet', e.planet) set('outpost', e.outpost and 1 or 0)
end)
on('technology_known', function(e)
  act.add('n', 1) set('log', game.counter('log') * 10 + 3) set('who', e.who) set('technology', e.technology)
end)
on('battle_fought', function(e)
  act.add('n', 1) set('log', game.counter('log') * 10 + 4)
  set('star', e.star) set('attacker', e.attacker) set('defender', e.defender) set('winner', e.winner)
end)
on('turn_end', function(e) set('last', game.counter('log') * 10 + 5) set('left', e.left_out) end)
on('turn_start', function(e) set('log', 0) if e.left_out ~= nil then error('left_out') end end))";

void order(sim::TurnState& game, const CampaignOrder& o, const sim::Mission& map = {}) {
    sim::MissionState state = sim::start_mission(map, {});
    REQUIRE(sim::apply_campaign_order(game, map, state, o, nullptr, &rules()) == "");
}

int planet_number(const sim::TurnState& game, int star, int orbit) {
    return mods::planet_at(game, star, orbit);
}

// A free planet of the home star's neighbours: star and place. `than` counts from 0.
std::pair<int, int> free_planet(const sim::TurnState& game, int than = 0) {
    for (int star = 0; star < game.num_stars; ++star) {
        for (int orbit = 0; orbit < 5; ++orbit) {
            const int planet = planet_number(game, star, orbit);
            const bool free = planet >= 0 && game.planets.u8(planet, kPlanetKind) == 3 &&
                              game.planets.i16(planet, 0) < 0 && game.planets.u8(planet, kPlanetSpecial) == 0 &&
                              game.stars.u8(star, kStarSpecial) == 0;
            if (free && than-- == 0) {
                return {star, orbit};
            }
        }
    }
    FAIL("no free planet");
}

// The home of an empire: colony, star, place.
struct Home {
    int colony = -1, star = -1, orbit = -1, planet = -1;
};
Home home_of(const sim::TurnState& game, int empire) {
    Home out;
    for (int c = 0; c < game.num_colonies && out.colony < 0; ++c) {
        out.colony = game.colonies.i8(c, kColonyOwner) == empire ? c : -1;
    }
    REQUIRE(out.colony >= 0);
    for (int star = 0; star < game.num_stars; ++star) {
        for (int orbit = 0; orbit < 5; ++orbit) {
            if (const int planet = planet_number(game, star, orbit);
                planet >= 0 && planet == game.colonies.i16(out.colony, kColonyPlanet)) {
                out.star = star;
                out.orbit = orbit;
                out.planet = planet;
            }
        }
    }
    REQUIRE(out.planet >= 0);
    return out;
}

int technology_not_known(const sim::TurnState& game, int empire, int than = 0) {
    for (int n = 1; n < 200; ++n) {
        if (game.players.u8(empire, kTechnology + n) != 3 && than-- == 0) {
            return n;
        }
    }
    FAIL("knows everything");
}

// What a turn reports about a battle: who attacks whom, then the end. `winner` -1 = nobody has won.
void report_battle(sim::TurnState& game, int attacker, int defender, int star, int winner) {
    const int result = winner < 0 ? 0 : winner == attacker ? 1 : -1;
    game.effects.push_back({25, "battles", {1, attacker, defender, star, -1, result}});
    const auto kind = winner < 0 ? sim::MapCountKind::battle_drawn : sim::MapCountKind::battle_won;
    const int first = winner < 0 ? attacker : winner;
    game.effects.push_back(
        {25,
         sim::kMapCountEffect,
         {static_cast<std::int64_t>(kind), first, first == attacker ? defender : attacker, star, -1, 1}});
}

}  // namespace

// ---- what the scripts saw last ----

TEST_CASE("mod moments: what was seen last comes back out of a save, or not at all",
          "[mods][script][saves][security]") {
    mods::SeenGame seen = mods::see(new_game());
    REQUIRE(seen.technologies.size() == 3);
    REQUIRE(seen.planets.size() == static_cast<std::size_t>(new_game().num_planets));
    seen.planets[0] = {.owner = 2, .outpost = true};
    seen.planets[1] = {.owner = 0};
    seen.technologies[1].set(211);
    const std::vector<std::string> good = mods::seen_lines(seen);
    REQUIRE(good.size() == 4);
    CHECK(good[0].starts_with("seen planets Ca"));
    const auto read = mods::read_seen(good);
    REQUIRE(read);
    CHECK(*read == seen);
    // More planets than one line of a save holds.
    mods::SeenGame wide = seen;
    wide.planets.resize(2500, {.owner = 1});
    const auto lines = mods::seen_lines(wide);
    CHECK(lines.size() == 6);
    CHECK(std::ranges::all_of(lines, [](const std::string& l) { return l.size() < 1100; }));
    REQUIRE(mods::read_seen(lines));
    CHECK(*mods::read_seen(lines) == wide);

    CHECK_FALSE(mods::read_seen({}));
    const auto wrong = [&good](std::size_t line, const std::string& instead) {
        std::vector<std::string> bad = good;
        bad[line] = instead;
        return mods::read_seen(bad) == nullptr;
    };
    const std::string digits(53, '0');
    CHECK(wrong(0, "seen planets"));
    CHECK(wrong(0, "seen planets "));
    CHECK(wrong(0, "seen planets a-b"));
    CHECK(wrong(0, "seen planets n"));  // there is no 14th empire
    CHECK(wrong(0, "seen planets d"));  // and no 4th one in this game
    CHECK(wrong(0, "seen moons ab"));
    CHECK_FALSE(wrong(1, "seen technologies " + digits));
    CHECK(wrong(1, "seen technologies " + digits + "0"));  // above the last technology
    CHECK(wrong(1, "seen technologies " + digits.substr(1)));
    CHECK(wrong(1, "seen technologies 1" + digits.substr(1)));  // technology 0
    CHECK(wrong(1, "seen technologies x" + digits.substr(1)));
    CHECK(wrong(1, good[0]));  // planets behind technologies
    std::vector<std::string> many = good;
    many.insert(many.end(), 11, "seen technologies " + digits);
    CHECK_FALSE(mods::read_seen(many));
    CHECK_FALSE(mods::read_seen(std::vector<std::string>(30, good[0])));
    std::vector<std::string> endless(25, "seen planets " + std::string(1000, '.'));
    endless.push_back(good[1]);
    CHECK_FALSE(mods::read_seen(endless));
}

TEST_CASE("mod moments: only a game whose scripts listen keeps what was seen", "[mods][script][saves]") {
    const auto seen_of = [](const mods::GameScripts& scripts) {
        const auto lines = mods::script_lines(scripts);
        return std::ranges::count_if(lines, [](const std::string& l) { return l.starts_with("seen "); });
    };
    Played quiet(on_end("act.add('count', 1)"));
    (void)quiet.begin();
    (void)quiet.turn();
    CHECK_FALSE(quiet.scripts[0].seen);
    CHECK(seen_of(quiet.scripts) == 0);
    Played battles("on('battle_fought', function() end)");  // found without comparing
    (void)battles.begin();
    CHECK(seen_of(battles.scripts) == 0);

    Played p({mod_of("on('turn_end', function() end)", "test.a"), noting(kNoteAll, "test.b"),
              mod_of("on('colony_lost', function() error('x') end)", "test.c")});
    CHECK(seen_of(p.scripts) == 0);
    (void)p.begin();
    CHECK_FALSE(p.scripts[0].seen);
    REQUIRE(p.scripts[1].seen);
    CHECK(p.scripts[1].seen == p.scripts[2].seen);
    CHECK(seen_of(p.scripts) == 4);  // once for all
    // Back from a save: the same, for every script that runs on.
    const mods::ReadScripts read = again(p.scripts);
    REQUIRE(read.scripts.size() == 3);
    REQUIRE(read.scripts[1].seen);
    CHECK(*read.scripts[1].seen == *p.scripts[1].seen);
    CHECK(mods::script_lines(read.scripts) == mods::script_lines(p.scripts));
    // With the last one that listens it goes away.
    Played last("on('technology_known', function() error('x') end)");
    (void)last.begin();
    last.game.players.w8(0, kTechnology + technology_not_known(last.game, 0), 3);
    (void)last.turn();
    CHECK(last.stopped());
    CHECK_FALSE(last.scripts[0].seen);
}

// A save of a game with damaged lines, or with those of another galaxy: nothing is made up, and it goes on from here.
TEST_CASE("mod moments: without a fitting last look nothing is told, and the next turn is right",
          "[mods][script][saves][security]") {
    for (const char* lines : {"missing", "damaged", "other galaxy", "fewer empires"}) {
        INFO(lines);
        Played p(std::vector{noting(kNoteAll)});
        (void)p.begin();
        std::vector<std::string> saved = mods::script_lines(p.scripts);
        const std::string kind = lines;
        if (kind == "missing") {
            saved.erase(saved.begin(), saved.begin() + 4);
        } else if (kind == "damaged") {
            saved[0][20] = '#';
        } else if (kind == "other galaxy") {
            saved[0] = "seen planets abcabcabc";
        } else {
            saved[0] = "seen planets " + std::string(static_cast<std::size_t>(p.game.num_planets), '.');
            saved.erase(saved.begin() + 1);
        }
        auto read = mods::read_scripts(mods::script_files(p.scripts), saved, *test::shipped_rules().numbers,
                                       test::shipped_limits());
        REQUIRE(read.scripts.size() == 1);
        REQUIRE(read.scripts[0].runs());
        p.scripts = std::move(read.scripts);
        (void)p.turn();
        CHECK(p.value("n") == 0);
        REQUIRE(p.scripts[0].seen);
        const auto [star, orbit] = free_planet(p.game);
        order(p.game, {.kind = Order::create_colony, .who = 1, .star = star, .orbit = orbit, .amount = 2});
        (void)p.turn();
        CHECK(p.value("n") == 1);
        CHECK_FALSE(p.stopped());
    }
}

// ---- the moments ----

TEST_CASE("mod moments: a colony is founded, taken and lost, an outpost too", "[mods][script]") {
    Played p(std::vector{noting(kNoteAll)});
    (void)p.begin();
    (void)p.turn();
    CHECK(p.value("n") == 0);  // the first colonies are no news
    CHECK(p.value("last") == 5);
    const auto [star, orbit] = free_planet(p.game);
    const int planet = planet_number(p.game, star, orbit);
    order(p.game, {.kind = Order::create_colony, .who = 1, .star = star, .orbit = orbit, .amount = 2});
    (void)p.turn();
    CHECK(p.value("last") == 15);  // founded, then the end of the turn
    CHECK(p.value("who") == 2);
    CHECK(p.value("star") == star + 1);
    CHECK(p.value("planet") == orbit + 1);
    CHECK(p.value("outpost") == 0);
    CHECK(p.value("left") == 0);
    (void)p.turn();
    CHECK(p.value("n") == 1);  // told once

    // It changes hands: founded for the one, lost for the other.
    const int colony = p.game.planets.i16(planet, 0);
    REQUIRE(colony >= 0);
    p.game.colonies.w8(colony, kColonyOwner, 2);
    (void)p.turn();
    CHECK(p.value("last") == 125);
    CHECK(p.value("who") == 2);  // the last one told: who has lost it

    // An outpost: with its sign, and founded once more when people settle there.
    p.game.colonies.w8(colony, kColonyOwner, 0xFF);
    p.game.planets.w16(planet, 0, 0xFFFF);
    (void)p.turn();
    CHECK(p.value("last") == 25);
    CHECK(p.value("who") == 3);
    const auto [far, place] = free_planet(p.game, 1);
    order(p.game, {.kind = Order::create_colony, .who = 0, .star = far, .orbit = place, .amount = 1});
    const int outpost = p.game.planets.i16(planet_number(p.game, far, place), 0);
    p.game.colonies.w8(outpost, kColonyOutpost, 1);
    (void)p.turn();
    CHECK(p.value("last") == 15);
    CHECK(p.value("outpost") == 1);
    CHECK(p.value("who") == 1);
    p.game.colonies.w8(outpost, kColonyOutpost, 0);
    (void)p.turn();
    CHECK(p.value("last") == 15);
    CHECK(p.value("outpost") == 0);
    CHECK_FALSE(p.stopped());
}

TEST_CASE("mod moments: a technology is known, whoever it came from, but not from a script", "[mods][script]") {
    Played p({noting(kNoteAll, "test.a"),
              noting("on('turn_end', function(e) if e.turn == 2 then act.give_technology(3, 60) end end)\n"
                     "on('technology_known', function(e) act.add('n', 1) end)",
                     "test.b")});
    (void)p.begin();
    const int first = technology_not_known(p.game, 1), second = technology_not_known(p.game, 1, 1);
    REQUIRE(p.game.players.u8(2, kTechnology + 60) != 3);
    p.game.players.w8(1, kTechnology + second, 3);
    p.game.players.w8(0, kTechnology + technology_not_known(p.game, 0), 3);
    p.game.players.w8(1, kTechnology + first, 3);
    (void)p.turn();
    CHECK(p.value("last", 0) == 3335);
    CHECK(p.value("who", 0) == 2);  // the last one: the higher empire, the higher number
    CHECK(p.value("technology", 0) == second);
    CHECK(p.value("n", 1) == 3);
    (void)p.turn();  // here the script gives one
    REQUIRE(p.game.players.u8(2, kTechnology + 60) == 3);
    (void)p.turn();
    CHECK(p.value("n", 0) == 3);
    CHECK(p.value("n", 1) == 3);
}

TEST_CASE("mod moments: a battle names its star, both sides and who has won", "[mods][script]") {
    struct Case {
        int attacker, defender, star, winner;  // as the turn has them
        std::int64_t told_attacker, told_defender, told_star, told_winner;
    };
    const sim::EmpireLayout& layout = sim::layout_of(new_game().players);
    const int monster = layout.code(sim::SpecialOwner::monster_2), invaders = layout.code(sim::SpecialOwner::invaders);
    const int away = new_game().num_stars;
    for (const Case& c : {Case{1, 2, 4, 1, 2, 3, 5, 2}, Case{1, 2, 0, 2, 2, 3, 1, 3}, Case{2, 1, 4, -1, 3, 2, 5, 0},
                          Case{monster, 0, 3, monster, 0, 1, 4, 0}, Case{monster, 0, 3, 0, 0, 1, 4, 1},
                          Case{0, invaders, away, 0, 1, 0, 0, 1}}) {
        INFO(c.attacker << " against " << c.defender << ", won by " << c.winner);
        Played p(std::vector{noting(kNoteAll)});
        (void)p.begin();
        report_battle(p.game, c.attacker, c.defender, c.star, c.winner);
        (void)p.turn();
        CHECK(p.value("last") == 45);
        CHECK(p.value("attacker") == c.told_attacker);
        CHECK(p.value("defender") == c.told_defender);
        CHECK(p.value("star") == c.told_star);
        CHECK(p.value("winner") == c.told_winner);
    }
    // Nobody fights for a place without defences; and the reports of others are no battles.
    Played p(std::vector{noting(kNoteAll)});
    (void)p.begin();
    p.game.effects.push_back({25, "battles", {1, 1, 2, 4, -1, 1}});
    p.game.effects.push_back(
        {25, sim::kMapCountEffect, {static_cast<std::int64_t>(sim::MapCountKind::ship_lost), 1, 2, 4}});
    p.game.effects.push_back({25, sim::kMapCountEffect, {static_cast<std::int64_t>(sim::MapCountKind::battle_won), 1}});
    (void)p.turn();
    CHECK(p.value("last") == 5);
}

TEST_CASE("mod moments: a real battle between two computer players is told", "[mods][script]") {
    Played p(std::vector{noting(kNoteAll)});
    p.game.hull_names = {"H0", "H1", "H2", "H3", "H4", "H5"};
    p.game.colony_ship_name = "Settler";
    p.game.transport_name = "Troops";
    p.game.counts_for_campaign = true;  // as the program sets it for every game of the Remake
    (void)p.begin();
    sim::Mission map;
    map.designs.resize(2);
    map.designs[0].hull = 5;
    map.designs[0].drive = 6;
    map.designs[0].armour = 6;
    map.designs[0].shield = 5;
    map.designs[0].computer = 5;
    map.designs[0].weapons[0] = {.weapon = 11, .count = 50, .arc = 16};
    map.designs[1].hull = 0;
    map.designs[1].weapons[0] = {.weapon = 3, .count = 1, .arc = 1};
    const int star = free_planet(p.game).first;
    order(p.game, {.kind = Order::declare_war, .who = 1, .whom = 2}, map);
    order(p.game, {.kind = Order::create_ships, .who = 2, .star = star, .number = 0, .amount = 2}, map);
    order(p.game, {.kind = Order::create_ships, .who = 1, .star = star, .number = 1, .amount = 2}, map);
    sim::TurnHooks hooks;
    hooks.replace[sim::kStepAiFleetPass] = [](sim::TurnState&) {};  // they stay where they are
    hooks.replace[sim::kStepAiColonisePass] = [](sim::TurnState&) {};
    const sim::TurnReport report = sim::run_turn(p.game, rules(), hooks);
    INFO(report.error);
    REQUIRE(report.ok);
    const std::uint32_t seed = p.game.rng.seed();
    (void)mods::run_scripts(p.scripts, p.game, rules(), GameMode::remake);
    CHECK_FALSE(p.stopped());
    CHECK(p.value("last") % 100 == 45);
    CHECK(p.value("star") == star + 1);
    CHECK(p.value("winner") == 3);
    CHECK(std::set{p.value("attacker"), p.value("defender")} == std::set<std::int64_t>{2, 3});
    CHECK(p.game.rng.seed() == seed);
}

TEST_CASE("mod moments: kinds and numbers in a fixed order, one script after the other for each", "[mods][script]") {
    const auto pays = [](const std::string& id) {
        return noting(
            "on('colony_founded', function() set('n', game.treasury(1)) act.give_money(1, 10) end)\n"
            "on('battle_fought', function() set('log', game.treasury(1)) act.give_money(1, 100) end)",
            id);
    };
    Played p({noting(kNoteAll, "test.a"), pays("test.b"), pays("test.c")});
    (void)p.begin();
    p.set_money(0, 0);
    report_battle(p.game, 2, 1, 3, 2);
    report_battle(p.game, 1, 2, 2, 1);
    p.game.players.w8(0, kTechnology + technology_not_known(p.game, 0), 3);
    const auto [star, orbit] = free_planet(p.game);
    order(p.game, {.kind = Order::create_colony, .who = 2, .star = star, .orbit = orbit, .amount = 1});
    (void)p.turn();
    CHECK(p.value("last", 0) == 13445);
    CHECK(p.value("star", 0) == 4);  // the battle at the higher star comes last
    CHECK(p.value("n", 1) == 0);
    CHECK(p.value("n", 2) == 10);  // it sees what the one before it has done
    CHECK(p.value("log", 1) == 20 + 200);
    CHECK(p.value("log", 2) == 20 + 300);
    CHECK(p.money(0) == 420);
}

// ---- the share of work ----

TEST_CASE("mod moments: a turn full of battles ends no honest script", "[mods][script][security]") {
    const auto busy = [](Played& p, int battles) {
        (void)p.begin();
        for (int n = 0; n < battles; ++n) {
            report_battle(p.game, n % 2, 2, n % 30, 2);
        }
        (void)p.turn();
        CHECK_FALSE(p.stopped());
    };
    // The end of the turn needs nearly all that one moment may have, and orders something 64 times.
    const std::string long_end =
        "on('turn_end', function(e) set('left', e.left_out) for i = 1, 460000 do end "
        "for i = 1, 62 do act.add('log', 1) end end)";
    Played light(std::vector{noting("on('battle_fought', function(e) act.add('n', 1) end)\n" + long_end)});
    busy(light, 200);
    CHECK(light.value("n") == scripting::kMostHappenings);
    CHECK(light.value("left") == 200 - std::int64_t{scripting::kMostHappenings});
    CHECK(light.value("log") == 62);
    // Each needs so much that the fifth is cut off in the middle: nothing of it counts, not even its throw.
    const auto heavy_mod = noting(
        "on('battle_fought', function(e) act.add('n', 1) set('who', game.random(1, 1000000)) "
        "for i = 1, 90000 do end end)\n" +
        long_end);
    Played heavy(std::vector{heavy_mod});
    std::uint64_t dice = heavy.scripts[0].dice;
    busy(heavy, 200);
    CHECK(heavy.value("n") == 4);
    CHECK(heavy.value("left") == 196);
    CHECK(heavy.value("log") == 62);
    std::int64_t thrown = 0;
    for (int n = 0; n < 4; ++n) {
        thrown = mods::throw_dice(dice, 1, 1'000'000);
    }
    CHECK(heavy.value("who") == thrown);
    CHECK(heavy.scripts[0].dice == dice);
    // One that never ends is stopped at the first battle, and the others hear all of theirs.
    Played greedy({noting("on('battle_fought', function() while true do end end)", "test.greedy"),
                   noting("on('battle_fought', function() act.add('n', 1) end)", "test.other")});
    (void)greedy.begin();
    for (int n = 0; n < 5; ++n) {
        report_battle(greedy.game, 0, 1, n, 0);
    }
    const mods::ScriptsStep step = greedy.turn();
    CHECK(greedy.stopped(0));
    REQUIRE(greedy.scripts[0].state.stop);
    CHECK(greedy.scripts[0].state.stop->event == scripting::Event::battle_fought);
    CHECK(greedy.value("n", 1) == 5);
    CHECK(step.news.size() == 1);
    // Messages are the two of the turn, whenever they come.
    Played talks(std::vector{mod_of("on('battle_fought', function() act.tell(1, 'hello') end)")});
    (void)talks.begin();
    for (int n = 0; n < 9; ++n) {
        report_battle(talks.game, 0, 1, n, 0);
    }
    CHECK(talks.turn().news.size() == 2);
}

// ---- dice ----

TEST_CASE("mod moments: the dice of a script are its own, and the same everywhere", "[mods][script]") {
    std::uint64_t row = 0;
    CHECK(mods::throw_dice(row, 0, 999'999'999) == 658'607'535);
    CHECK(mods::throw_dice(row, 0, 999'999'999) == 194'355'700);
    CHECK(mods::throw_dice(row, 1, 6) == 2);
    CHECK(mods::throw_dice(row, 1, 6) == 5);
    CHECK(row == 0x78DD'E6E5'FD29'F054U);
    CHECK(mods::first_dice("mark", 1207) == 0xA35F'4868'9954'3A58U);
    CHECK(mods::first_dice("mark", 1208) != mods::first_dice("mark", 1207));
    CHECK(mods::first_dice("other", 1207) != mods::first_dice("mark", 1207));
    std::array<int, 6> faces{};
    for (int n = 0; n < 6000; ++n) {
        ++faces.at(static_cast<std::size_t>(mods::throw_dice(row, -2, 3) + 2));
    }
    CHECK(std::ranges::all_of(faces, [](int f) { return f > 850 && f < 1150; }));
    const std::uint64_t before = row;
    CHECK(mods::throw_dice(row, 7, 7) == 7);
    CHECK(row != before);
    const std::int64_t wide = mods::throw_dice(row, -1'000'000'000, 1'000'000'000);
    CHECK(wide >= -1'000'000'000);
    CHECK(wide <= 1'000'000'000);

    // A game: the same throws after loading, whatever another mod throws, and the game's own numbers stay.
    const std::string throws = "on('turn_end', function() set('n', game.random(1, 1000000)) end)";
    const auto a = noting(throws, "test.a"), b = noting(throws, "test.b");
    Played alone(std::vector{a});
    Played both({b, a});
    const std::uint32_t seed = both.game.rng.seed();
    CHECK(alone.scripts[0].dice != both.scripts[0].dice);
    std::set<std::int64_t> seen;
    for (int n = 0; n < 5; ++n) {
        alone.scripts = again(alone.scripts).scripts;
        (void)alone.turn();
        (void)both.turn();
        CHECK(alone.value("n") == both.value("n", 1));
        CHECK(both.value("n", 0) != both.value("n", 1));
        seen.insert(alone.value("n"));
    }
    CHECK(seen.size() == 5);
    CHECK(both.game.rng.seed() == seed);
    // Another galaxy, other dice.
    CHECK(mods::scripts_of(std::vector{a}, 1)[0].dice != mods::scripts_of(std::vector{a}, 2)[0].dice);

    for (const char* wrong : {"game.random(2, 1)", "game.random(1)", "game.random(1, 2.5)",
                              "game.random(0, 1000000001)", "game.random('1', 2)", "game.random()"}) {
        INFO(wrong);
        Played p(on_end("local x = " + std::string{wrong}));
        (void)p.turn();
        CHECK(p.stopped());
    }
}

// ---- orders ----

namespace {

// A game in which the script gives these orders at the end of a turn and counts those that are taken.
struct Ordered {
    explicit Ordered(const std::string& orders)
        : p("local function take(ok) if ok then act.add('count', 1) end end\n" + on_end(orders)) {}
    mods::ScriptsStep turn() {
        const std::uint32_t seed = p.game.rng.seed();
        const std::size_t effects = p.game.effects.size(), notes = p.game.notes.size();
        mods::ScriptsStep step = p.turn();
        CHECK_FALSE(p.stopped());
        CHECK(p.game.rng.seed() == seed);
        CHECK(p.game.effects.size() == effects);
        CHECK(p.game.notes.size() == notes);
        return step;
    }
    [[nodiscard]] std::int64_t taken() const { return p.value("count") - 3; }
    Played p;
};

}  // namespace

TEST_CASE("mod moments: research points go to the field an empire works on", "[mods][script]") {
    Ordered o("take(act.give_research(1, 50)) take(act.give_research(2, 1000000)) take(act.give_research(3, 7))");
    o.p.game.players.w8(0, kResearchField, 0);  // nothing chosen yet
    o.p.game.players.w8(1, kResearchField, 5);
    o.p.game.players.w32(1, kResearchStore, 999'500'000);
    o.p.game.players.w8(2, kResearchField, 5);
    o.p.game.players.w32(2, kResearchStore, 100);
    const std::uint32_t before = o.p.game.players.u32(0, kResearchStore);
    const mods::ScriptsStep step = o.turn();
    CHECK(o.taken() == 2);
    CHECK(step.journal.size() == 2);
    CHECK(o.p.game.players.u32(0, kResearchStore) == before);
    CHECK(o.p.game.players.u32(1, kResearchStore) == 1'000'000'000);  // the turns behind it still add to it
    CHECK(o.p.game.players.u32(2, kResearchStore) == 107);
    for (const char* wrong : {"act.give_research(1, 0)", "act.give_research(1, -5)", "act.give_research(1, 1000001)"}) {
        Played p(on_end(wrong));
        (void)p.turn();
        CHECK(p.stopped());
    }
}

TEST_CASE("mod moments: people settle while there is room, and the last one stays", "[mods][script]") {
    const Home home = home_of(new_game(), 0), other = home_of(new_game(), 1);
    const auto at = [](const Home& h) { return std::format("{}, {}", h.star + 1, h.orbit + 1); };
    const auto people = [&home](const Played& p) { return p.game.colonies.u8(home.colony, kPeople); };
    const int before = new_game().colonies.u8(home.colony, kPeople);
    const int room = sim::room_for_people(new_game(), rules()).at(static_cast<std::size_t>(home.planet));
    REQUIRE(room >= 2);
    CHECK(before + room <= 42);

    Ordered one(std::format("take(act.add_people(1, {}, 1))", at(home)));
    const mods::ScriptsStep step = one.turn();
    CHECK(people(one.p) == before + 1);
    CHECK(step.journal.size() == 1);
    CHECK(step.game_changed);
    // The sums of the empire are worked out again.
    constexpr int kPopulation = 0xA6;
    CHECK(one.p.game.players.u16(0, kPopulation) == new_game().players.u16(0, kPopulation) + 1);

    Ordered many(std::format("take(act.add_people(1, {}, 42))", at(home)));
    (void)many.turn();
    CHECK(people(many.p) == before + room);
    CHECK(many.taken() == 1);
    constexpr int kGrowth = 0xC8;  // of the owner's race, which is the first empire: there is no room to grow any more
    CHECK(new_game().colonies.i16(home.colony, kGrowth) > 0);
    CHECK(many.p.game.colonies.i16(home.colony, kGrowth) == 0);
    const mods::ScriptsStep full = many.turn();
    CHECK(many.taken() == 1);  // the script hears no
    CHECK(full.journal.empty());
    CHECK_FALSE(full.game_changed);

    // Each chooses its work by what those before it eat and make: never all of them the same.
    const auto farmers = [&home](const sim::TurnState& game) {
        int out = 0;
        for (int k = 0; k < game.colonies.u8(home.colony, kPeople); ++k) {
            out += (game.colonies.u32(home.colony, 0x0C + 4 * k) & 0x180U) == 0 ? 1 : 0;
        }
        return out;
    };
    REQUIRE(room >= 4);
    const int new_farmers = farmers(many.p.game) - farmers(new_game());
    INFO(new_farmers << " farmers of " << room);
    CHECK(new_farmers > 0);
    CHECK(new_farmers < room);

    Ordered fewer(std::format("take(act.add_people(1, {}, -2))", at(home)));
    (void)fewer.turn();
    CHECK(people(fewer.p) == before - 2);
    Ordered none(std::format("take(act.add_people(1, {}, -42))", at(home)));
    (void)none.turn();
    CHECK(people(none.p) == 1);
    (void)none.turn();
    CHECK(none.taken() == 1);

    const auto [star, orbit] = free_planet(new_game());
    Ordered refused(std::format(
        "take(act.add_people(1, {}, 1)) take(act.add_people(2, {}, 1)) take(act.add_people(1, {}, {}, 1)) "
        "take(act.add_people(1, 999, 1, 1)) take(act.add_people(1, 0, 1, 1)) take(act.add_people(1, {}, 0)) "
        "take(act.add_people(9, {}, 1))",
        at(other), at(home), star + 1, orbit + 1, at(home), at(home)));
    const auto untouched = refused.p.game;
    (void)refused.turn();
    CHECK(refused.taken() == 0);
    refused.p.game.stardate = untouched.stardate;
    CHECK(same_game(refused.p.game, untouched));
    Ordered outpost(std::format("take(act.add_people(1, {}, 1))", at(home)));
    outpost.p.game.colonies.w8(home.colony, kColonyOutpost, 1);
    (void)outpost.turn();
    CHECK(outpost.taken() == 0);
}

TEST_CASE("mod moments: what a planet has can change, but nothing that belongs to the game", "[mods][script]") {
    const Home home = home_of(new_game(), 0);
    const auto order_of = [&home](const std::string& what) {
        return std::format("take(act.set_special({}, {}, '{}'))", home.star + 1, home.orbit + 1, what);
    };
    constexpr int kIncome = 0xB2;
    const auto planet = [&home](const Ordered& o) { return o.p.game.planets.u8(home.planet, kPlanetSpecial); };
    const auto star = [&home](const Ordered& o) { return o.p.game.stars.u8(home.star, kStarSpecial); };
    REQUIRE(new_game().planets.u8(home.planet, kPlanetSpecial) == 0);

    Ordered gold(order_of("gold"));
    const mods::ScriptsStep step = gold.turn();
    CHECK(gold.taken() == 1);
    CHECK(planet(gold) == 4);
    CHECK(star(gold) == 4);  // the lists of the game show what both say
    CHECK(step.journal.size() == 1);
    CHECK(gold.p.game.players.i16(0, kIncome) > new_game().players.i16(0, kIncome));
    CHECK(gold.turn().journal.empty());  // it has it already

    Ordered gems(order_of("gems"));
    (void)gems.turn();
    CHECK(planet(gems) == 5);
    CHECK(gems.p.game.players.i16(0, kIncome) > gold.p.game.players.i16(0, kIncome));
    Ordered artifacts(order_of("artifacts"));
    (void)artifacts.turn();
    CHECK(planet(artifacts) == 10);
    CHECK(artifacts.p.game.stars.u8(home.star, kStarFindTold) == 1);  // nobody finds technologies there

    Ordered none(order_of("none"));
    none.p.game = gold.p.game;
    (void)none.turn();
    CHECK(planet(none) == 0);
    CHECK(star(none) == 0);
    CHECK(none.p.game.players.i16(0, kIncome) == new_game().players.i16(0, kIncome));

    struct Refused {
        int planet_has, star_has, told;
    };
    for (const Refused& r : {Refused{6, 6, 0}, Refused{7, 7, 0}, Refused{11, 11, 0}, Refused{0, 9, 0}, Refused{0, 2, 0},
                             Refused{0, 8, 0}, Refused{0, 50, 0}, Refused{10, 10, 0}}) {
        INFO(r.planet_has << " and " << r.star_has);
        Ordered o(order_of("gold"));
        o.p.game.planets.w8(home.planet, kPlanetSpecial, r.planet_has);
        o.p.game.stars.w8(home.star, kStarSpecial, r.star_has);
        o.p.game.stars.w8(home.star, kStarFindTold, r.told);
        (void)o.turn();
        CHECK(o.taken() == 0);
        CHECK(planet(o) == r.planet_has);
    }
    Ordered told(order_of("gold"));
    told.p.game.planets.w8(home.planet, kPlanetSpecial, 10);
    told.p.game.stars.w8(home.star, kStarSpecial, 10);
    told.p.game.stars.w8(home.star, kStarFindTold, 1);
    (void)told.turn();
    CHECK(planet(told) == 4);
    // A planet without a colony: only the planet and its star change, and the journal has it all the same.
    const auto [far, place] = free_planet(new_game());
    Ordered wild(std::format("take(act.set_special({}, {}, 'gems'))", far + 1, place + 1));
    const mods::ScriptsStep found = wild.turn();
    CHECK(wild.taken() == 1);
    CHECK(found.journal.size() == 1);
    CHECK(wild.p.game.planets.u8(planet_number(new_game(), far, place), kPlanetSpecial) == 5);
    // A gas giant, no planet, a star with a monster.
    Ordered giant(order_of("gold"));
    giant.p.game.planets.w8(home.planet, kPlanetKind, 2);
    (void)giant.turn();
    CHECK(giant.taken() == 0);
    Ordered nowhere("take(act.set_special(0, 1, 'gold')) take(act.set_special(999, 1, 'gold'))");
    (void)nowhere.turn();
    CHECK(nowhere.taken() == 0);
    Ordered guarded(order_of("gold"));
    REQUIRE(guarded.p.game.num_ships > 0);
    guarded.p.game.ships.w8(0, 0x63, sim::layout_of(new_game().players).code(sim::SpecialOwner::guardian));
    guarded.p.game.ships.w8(0, 0x64, 0);
    guarded.p.game.ships.w16(0, 0x65, home.star);
    (void)guarded.turn();
    CHECK(guarded.taken() == 0);
    // Two planets of one star: it goes on naming the other one.
    int second = -1;
    for (int k = 0; k < 5; ++k) {
        const int p = planet_number(new_game(), home.star, k);
        second = p >= 0 && p != home.planet ? p : second;
    }
    REQUIRE(second >= 0);
    {
        Ordered leaves(order_of("none"));
        leaves.p.game.planets.w8(home.planet, kPlanetSpecial, 4);
        leaves.p.game.planets.w8(second, kPlanetSpecial, 5);
        leaves.p.game.stars.w8(home.star, kStarSpecial, 4);
        (void)leaves.turn();
        CHECK(star(leaves) == 5);
        // A colony that has joined already left its mark on the planet: the star must not get it back, or it joins
        // again.
        Ordered used(order_of("none"));
        used.p.game.planets.w8(second, kPlanetSpecial, 7);
        (void)used.turn();
        CHECK(used.taken() == 1);
        CHECK(star(used) == 0);
    }
}

// ---- older games, the trial ----

TEST_CASE("mod moments: a game begun with an older program goes on without them", "[mods][script][saves]") {
    const auto mod =
        noting("local ok, why = pcall(on, 'colony_founded', function() end)\n" +
               on_end("if ok or game.random or act.add_people or event.left_out ~= nil then error('x') end "
                      "act.add('n', 1)"));
    Played p(std::vector{mod});
    const std::vector<std::string> lines{std::format("script {} 2 runs 0 0 0 0", mods::script_mark(*mod))};
    auto read = mods::read_scripts(mods::script_files(p.scripts), lines, *test::shipped_rules().numbers,
                                   test::shipped_limits());
    REQUIRE(read.scripts.size() == 1);
    REQUIRE(read.scripts[0].runs());
    p.scripts = std::move(read.scripts);
    (void)p.turn();
    CHECK_FALSE(p.stopped());
    CHECK(p.value("n") == 1);
    const auto saved = mods::script_lines(p.scripts);
    REQUIRE(saved.size() == 2);  // the older program can read it
    CHECK(saved[0].starts_with(std::format("script {} 2 runs ", mods::script_mark(*mod))));
}

TEST_CASE("mod moments: the trial of the tool tells all of them and throws dice", "[mods][script]") {
    const auto tried = [](const std::string& script) { return mods::try_script(*noting(script)); };
    const mods::ScriptReport good = tried(kNoteAll);
    INFO((good.problems.empty() ? std::string{} : good.problems.front().sentence(Language::english)));
    CHECK(good.problems.empty());
    CHECK(good.events == std::vector<std::string>{"turn_start", "turn_end", "colony_founded", "colony_lost",
                                                  "technology_known", "battle_fought"});
    CHECK_FALSE(good.cut_short);
    const auto problem = [&](const std::string& script) {
        const mods::ScriptReport report = tried(script);
        REQUIRE_FALSE(report.problems.empty());
        return report.problems.front();
    };
    CHECK_FALSE(problem("on('colony_lost', function(e) act.give_money(e.empire, 5) end)").warning);  // a misspelt field
    CHECK(problem("on('battle_fought', function(e) act.give_money(e.winner, 5) end)").warning);      // 0 is nobody
    CHECK(tried("on('battle_fought', function(e) if e.winner > 0 then act.give_money(e.winner, 5) end end)")
              .problems.empty());
    CHECK_THAT(problem("on('technology_known', function(e) local x = game.random(e.technology, 1) end)").text.en,
               ContainsSubstring("there is no number from"));
    CHECK(tried(on_end("local x = game.random(1, 6) if x < 1 or x > 6 then error('x') end")).problems.empty());
    CHECK(problem(on_end("if game.random(1, 6) == 6 then error('x') end")).warning);
    // One of them may have less work than the end of a turn.
    CHECK(tried(on_end("for i = 1, 450000 do end")).problems.empty());
    CHECK_FALSE(tried("on('colony_lost', function(e) for i = 1, 450000 do end end)").problems.empty());
}

// A measure, not a test: openmoo2_tests "[.moments-perf]". Thirteen empires, a turn full of battles, colonies and
// technologies, and eight scripts that do as much as they may.
TEST_CASE("mod moments: how long a full turn takes", "[.moments-perf]") {
    sim::NewGameSettings settings;
    settings.players = 13;
    settings.galaxy_size = 3;
    settings.tech_level = 1;
    const auto save = save::build_new_game_save(test::make_input(settings, 1207, test::plain_picks()), "large");
    REQUIRE(save.has_value());
    const auto state = save::to_turn_state(*save, "large");
    REQUIRE(state.has_value());
    const std::string listens =
        "on('colony_founded', work) on('colony_lost', work) on('technology_known', work) on('battle_fought', work)\n"
        "on('turn_end', work) on('turn_start', work)";
    const Home home = home_of(*state, 0);
    const std::vector<std::pair<std::string, std::string>> kinds{
        {"nothing", "local function work() end\n"},
        {"honest",
         "local function work(e) act.add('n', 1) if game.random(1, 6) == 6 then act.give_money(1, 5) end end\n"},
        {"questions", "local function work() for i = 1, 1700 do local x = game.population(i % 13 + 1) end end\n"},
        {"money", "local function work() for i = 1, 60 do act.give_money(1, 1) end end\n"},
        {"people",
         std::format("local function work() for i = 1, 60 do act.add_people(1, {}, {}, i % 2 * 2 - 1) end end\n",
                     home.star + 1, home.orbit + 1)},
        {"fill",
         std::format("local function work() for i = 1, 60 do act.add_people(1, {}, {}, i % 2 * 84 - 42) end end\n",
                     home.star + 1, home.orbit + 1)},
        {"specials",
         std::format("local function work() for i = 1, 60 do act.set_special({}, {}, i % 2 == 0 and 'gold' or "
                     "'gems') end end\n",
                     home.star + 1, home.orbit + 1)},
        {"fractions", "local function work() for i = 1, 2000 do local x = string.format('%.99f', i / 7) end end\n"}};
    for (const auto& [name, work] : kinds) {
        std::vector<std::shared_ptr<const mods::Mod>> eight;
        for (int n = 0; n < 8; ++n) {
            eight.push_back(noting(work + listens, std::format("test.m{}", n)));
        }
        double fastest = 1e9;  // the best of three: the PC has other work
        std::int64_t moments = 0;
        bool stopped = false;
        int most = 0;
        for (int round = 0; round < 3; ++round) {
            Played p(eight);
            p.game = *state;
            p.game.planets.w8(home.planet, 5, 4);  // as large and as friendly as they come: most people to fill it
            p.game.planets.w8(home.planet, 8, 9);
            (void)p.begin();
            for (int n = 0; n < 200; ++n) {
                report_battle(p.game, n % 13, (n + 1) % 13, n % p.game.num_stars, n % 13);
            }
            for (int who = 0; who < 13; ++who) {
                p.game.players.w8(who, kTechnology + technology_not_known(p.game, who), 3);
            }
            const auto from = std::chrono::steady_clock::now();
            (void)p.turn();
            fastest = std::min(
                fastest, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count());
            moments = static_cast<std::int64_t>(mods::happenings(p.game, nullptr, 1).size()) + 13;
            stopped = stopped || p.stopped();
            most = std::max(most, static_cast<int>(p.game.colonies.u8(home.colony, kPeople)));
        }
        WARN(name << ": " << moments << " moments, eight scripts, the best of three " << fastest << " ms, stopped "
                  << stopped << ", people " << most);
    }
}

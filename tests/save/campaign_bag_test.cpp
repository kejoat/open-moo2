// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// What comes along into the next map of a campaign (#2488), with the rules of the game on a new game from made-up
// names: money, technologies and leaders at every limit, nobody twice, and what stays in the bag.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/campaign/bag.hpp"
#include "openmoo2/campaign/run.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/battle_film.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/design_editor.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/invaders.hpp"
#include "openmoo2/sim/leader_orders.hpp"
#include "openmoo2/sim/leaders.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
using campaign::Bag;
using campaign::Bring;
using campaign::Level;
using campaign::same_number;

namespace {

constexpr int kTreasury = 0x32, kField = 0xC4, kTech = 0x117, kLevels = 0x1D1, kPendingOffer = 0x5A1;
constexpr int kKind = 0x23, kExperience = 0x24, kAssigned = 0x35, kStatus = 0x39, kEmployer = 0x3A;
constexpr int kOffered = 4, kWaitsAtStar = 5, kFree = 0xFF, kDead = 0xFE, kStarSpecial = 0x28;

const sim::TurnRules& all_rules() {
    static const sim::TurnRules r = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        auto rules = sim::TurnRules::from_rule_file(*file);
        REQUIRE(rules.has_value());
        return *rules;
    }();
    return r;
}

// The start of a map: a new game of three empires, the human is empire 0. Nobody has a leader, all of them are free.
struct NewMap {
    std::unique_ptr<sim::TurnState> game;
    sim::Mission mission{};
    sim::MissionState state{};
    sim::MissionStep step{};

    explicit NewMap(bool tactical = true, bool random = false, std::uint8_t level = 1) {
        sim::NewGameSettings s;
        s.players = 3;
        s.tech_level = level;
        s.tactical_combat = tactical;
        auto picks = test::plain_picks();
        constexpr int kRandomResearch = 0x8B4 - 0x89F;
        picks[5][kRandomResearch] = random ? 1 : 0;
        auto built = save::build_new_game_save(test::make_input(s, 1207, picks), "bag");
        REQUIRE(built.has_value());
        auto read = save::to_turn_state(*built, "bag");
        REQUIRE(read.has_value());
        game = std::make_unique<sim::TurnState>(std::move(*read));
        game->hull_names = {"H0", "H1", "H2", "H3", "H4", "H5"};
        for (int l = 0; l < game->leaders.count(); ++l) {
            put(l, kFree, -1);
        }
        for (int p = 0; p < game->num_players; ++p) {
            game->players.w8(p, kPendingOffer, 0xFF);
        }
    }
    void put(int leader, int status, int employer) {
        game->leaders.w8(leader, kStatus, status);
        game->leaders.w8(leader, kEmployer, employer);
    }
    [[nodiscard]] std::int64_t money() const { return static_cast<std::int32_t>(game->players.u32(0, kTreasury)); }
    [[nodiscard]] bool knows(int technology) const { return game->players.u8(0, kTech + technology) == 3; }
    // 0 or 1 closed, 2 open, 3 finished.
    [[nodiscard]] int field(int number) const { return game->players.u8(0, kField + number); }
    [[nodiscard]] std::vector<int> all_fields() const {
        std::vector<int> out;
        for (int f = 0; f < sim::kResearchFields; ++f) {
            out.push_back(field(f));
        }
        return out;
    }
    // Those who serve the empire.
    [[nodiscard]] std::vector<int> serving(int empire = 0) const {
        std::vector<int> out;
        for (int l = 0; l < game->leaders.count(); ++l) {
            if (game->leaders.i8(l, kEmployer) == empire && game->leaders.u8(l, kStatus) <= 3) {
                out.push_back(l);
            }
        }
        return out;
    }
    Bag bring(const Bag& bag, const Bring& what, Level level = Level::normal) {
        auto along = campaign::bring_along(*game, all_rules(), mission, state, bag, what, level, step);
        campaign::bring_plans(along, bag, what, *game, all_rules(), mission.human, step);
        return along;
    }
};

Bring money(int percent, std::int64_t max = campaign::kMaxNumber, std::int64_t at_least = 0) {
    Bring out;
    out.money = {.percent = percent, .max = same_number(max), .at_least = same_number(at_least)};
    return out;
}
Bring technologies(std::optional<std::int64_t> max_cost) {
    Bring out;
    out.technologies.emplace();
    if (max_cost) {
        out.technologies->max_cost = same_number(*max_cost);
    }
    return out;
}
Bring leaders(std::optional<std::int64_t> choose) {
    Bring out;
    out.leaders.emplace();
    if (choose) {
        out.leaders->choose = same_number(*choose);
    }
    return out;
}
std::vector<int> numbers(const Bag& bag) {
    std::vector<int> out;
    std::ranges::transform(bag.leaders, std::back_inserter(out), &campaign::BagLeader::number);
    return out;
}

// Technologies the new game does not give, one for each price, the cheapest first.
struct Priced {
    int technology = 0;
    std::int64_t cost = 0;
};
std::vector<Priced> priced(const NewMap& map) {
    std::vector<Priced> out;
    for (int t = 1; t < sim::kResearchApps; ++t) {
        const auto cost = campaign::technology_cost(all_rules().research, t);
        const bool level = all_rules().research.app_field[static_cast<std::size_t>(t)] >= sim::kFirstRepeatField;
        if (cost && !level && !map.knows(t) && std::ranges::find(out, *cost, &Priced::cost) == out.end()) {
            out.push_back({t, *cost});
        }
    }
    std::ranges::sort(out, {}, &Priced::cost);
    REQUIRE(out.size() > 5);
    return out;
}

}  // namespace

TEST_CASE("campaign bag: money comes along in its limits and is never below 0 (#2488)", "[save][campaign][bag]") {
    struct Case {
        std::int64_t in_bag;
        Bring what;
        std::int64_t comes;
    };
    const std::vector<Case> cases{
        {1000, money(100), 1000},
        {1000, money(50), 500},
        {1000, money(0), 0},
        {1001, money(50), 500},
        {1000, money(100, 999), 999},
        {1000, money(100, 1000), 1000},
        {1000, money(100, 1001), 1000},
        {1000, money(100, 0), 0},
        {1000, money(50, 5000, 499), 500},
        {1000, money(50, 5000, 500), 500},
        {1000, money(50, 5000, 501), 501},
        {0, money(100), 0},
        {0, money(100, 5000, 100), 100},
        {1000, Bring{}, 0},
        {sim::kMissionMoneyMax, money(100), sim::kMissionMoneyMax},
    };
    for (const Case& c : cases) {
        NewMap map;
        const std::int64_t before = map.money();
        const Bag along = map.bring({.money = c.in_bag}, c.what);
        CAPTURE(c.in_bag, c.comes);
        const auto received = std::min(c.comes, sim::kMissionMoneyMax - before);
        CHECK(along.money == received);
        // In addition to what every new game gives.
        CHECK(map.money() == std::min(before + c.comes, sim::kMissionMoneyMax));
        CHECK(map.step.game_changed == (c.comes > 0));
        // What stays behind waits for a later map, and what is in the treasury at the end comes to it.
        map.game->players.w32(0, kTreasury, 70);
        const Bag after = campaign::bag_after({.money = c.in_bag}, along, *map.game, 0);
        CHECK(after.money == std::min(std::max<std::int64_t>(c.in_bag - received, 0) + 70, sim::kMissionMoneyMax));
    }
    // Debts are no money, neither at the end of a map nor in the bag.
    NewMap map;
    map.game->players.w32(0, kTreasury, -500);
    CHECK(campaign::bag_after({}, {}, *map.game, 0).money == 0);
    CHECK(campaign::bag_after({.money = 40}, {}, *map.game, 0).money == 40);
    // Each level has its own limits.
    Bring by_level = money(100);
    by_level.money->max = {{300, 200, 100}};
    CHECK(NewMap{}.bring({.money = 900}, by_level, Level::easy).money == 300);
    CHECK(NewMap{}.bring({.money = 900}, by_level, Level::hard).money == 100);
}

TEST_CASE("campaign bag: money above the treasury limit waits for the next map", "[save][campaign][bag]") {
    for (const bool advanced : {false, true}) {
        NewMap second(true, false, advanced ? 2 : 1);
        const auto start = second.money();
        REQUIRE((start == 50) == !advanced);
        const auto room = sim::kMissionMoneyMax - start;
        for (const std::int64_t amount : {room - 1, room, room + 1, sim::kMissionMoneyMax}) {
            CAPTURE(start, amount);
            second.game->players.w32(0, kTreasury, start);
            const Bag bag{.money = amount};
            const auto received = std::min(room, amount);
            const auto lines = campaign::bag_lines(campaign::kAlongWord, second.bring(bag, money(100)));
            CHECK(lines == std::vector<std::string>{"along money " + std::to_string(received)});
            const auto along = campaign::parse_along(lines);
            REQUIRE(along.has_value());
            CHECK(second.money() == start + received);
            second.game->players.w32(0, kTreasury, 100);
            const auto after = campaign::bag_after(bag, *along, *second.game, 0);
            NewMap third;
            const auto base = third.money();
            CHECK(third.bring(after, money(100)).money == 100 + amount - received);
            CHECK(third.money() == base + 100 + amount - received);
        }
    }
}

TEST_CASE("campaign bag: technologies come along up to their cost (#2488)", "[save][campaign][bag]") {
    const std::vector<Priced> wanted = priced(NewMap{});
    Bag bag;
    for (const Priced& p : wanted) {
        bag.technologies.push_back(p.technology);
    }
    std::ranges::sort(bag.technologies);
    const auto up_to = [&](std::int64_t limit) {
        std::vector<int> out;
        for (const Priced& p : wanted) {
            if (p.cost <= limit) {
                out.push_back(p.technology);
            }
        }
        std::ranges::sort(out);
        return out;
    };
    const std::int64_t third = wanted[2].cost;
    for (const std::int64_t limit : {std::int64_t{0}, third - 1, third, third + 1, wanted.back().cost}) {
        CAPTURE(limit);
        NewMap map;
        const std::uint32_t draws = map.game->rng.seed();
        const Bag along = map.bring(bag, technologies(limit));
        CHECK(along.technologies == up_to(limit));
        CHECK(std::ranges::all_of(along.technologies, [&](int t) { return map.knows(t); }));
        CHECK(std::ranges::none_of(wanted, [&](const Priced& p) { return p.cost > limit && map.knows(p.technology); }));
        CHECK(map.step.journal.size() == along.technologies.size());
        CHECK(map.game->rng.seed() == draws);  // the game's own random stream does not notice
        CHECK(sim::run_turn(*map.game, all_rules()).ok);
        // Nothing of the bag is lost, and what the map has taught is in it, too.
        const std::vector<int> after = campaign::bag_after(bag, along, *map.game, 0).technologies;
        CHECK(std::ranges::includes(after, bag.technologies));
        CHECK(after.size() > bag.technologies.size());
        CHECK(std::ranges::is_sorted(after));
        CHECK(std::ranges::adjacent_find(after) == after.end());
    }
    CHECK(NewMap{}.bring(bag, technologies(std::nullopt)).technologies == bag.technologies);
    CHECK(NewMap{}.bring(bag, money(100)).technologies.empty());
}

TEST_CASE("campaign bag: research goes on where it stood, up to its cost, or begins anew (#2488)",
          "[save][campaign][bag]") {
    const sim::ResearchRules& research = all_rules().research;
    // The first five fields of every branch are finished, with one technology of each.
    Bag bag;
    for (const int start : research.column_chain_start) {
        int f = start;
        for (int n = 0; n < 5; ++n, f = research.field_next[static_cast<std::size_t>(f)]) {
            bag.fields.push_back(f);
            bag.technologies.push_back(research.field_apps[static_cast<std::size_t>(f)][0]);
        }
    }
    std::ranges::sort(bag.fields);
    std::ranges::sort(bag.technologies);
    const std::vector<int> new_game = NewMap{}.all_fields();
    for (const std::optional<std::int64_t> limit :
         {std::optional<std::int64_t>{}, std::optional<std::int64_t>{0}, std::optional<std::int64_t>{399},
          std::optional<std::int64_t>{400}, std::optional<std::int64_t>{401}}) {
        CAPTURE(limit.value_or(-1));
        NewMap map;
        const std::uint32_t draws = map.game->rng.seed();
        const Bag along = map.bring(bag, technologies(limit));
        CHECK(map.game->rng.seed() == draws);
        std::vector<int> came;
        for (const int start : research.column_chain_start) {
            // In every branch: finished ones, then one that is open, then closed ones.
            int f = start;
            const auto comes = [&](int field) {
                const bool cheap = !limit || research.cost_of(field) <= *limit;
                return new_game[static_cast<std::size_t>(field)] == 3 ||
                       (cheap && std::ranges::binary_search(bag.fields, field));
            };
            for (; comes(f); f = research.field_next[static_cast<std::size_t>(f)]) {
                CHECK(map.field(f) == 3);
                if (new_game[static_cast<std::size_t>(f)] != 3) {
                    came.push_back(f);
                }
            }
            CHECK(map.field(f) == 2);
            while (f < sim::kFirstRepeatField) {
                f = research.field_next[static_cast<std::size_t>(f)];
                CHECK(map.field(f) < 2);
            }
        }
        std::ranges::sort(came);
        CHECK(along.fields == came);
        CHECK((!limit || *limit > 0 || came.empty()));
        CHECK(sim::run_turn(*map.game, all_rules()).ok);
        const std::vector<int> after = campaign::bag_after(bag, along, *map.game, 0).fields;
        CHECK(std::ranges::includes(after, bag.fields));  // the dear ones wait for a later map
        CHECK(std::ranges::adjacent_find(after) == after.end());
    }
    // The author begins the research anew: the technologies come, the fields are those of a new game.
    Bring anew = technologies(std::nullopt);
    anew.technologies->progress = false;
    NewMap map;
    const Bag along = map.bring({.fields = bag.fields}, anew);
    CHECK(along.fields.empty());
    CHECK(map.all_fields() == new_game);
    NewMap with_all;
    CHECK(with_all.bring(bag, anew).fields.empty());
    CHECK(std::ranges::all_of(bag.technologies, [&](int t) { return with_all.knows(t); }));
    CHECK(sim::run_turn(*with_all.game, all_rules()).ok);
}

TEST_CASE("campaign bag: the endless levels come along, each with its price (#2488)", "[save][campaign][bag]") {
    const sim::ResearchRules& research = all_rules().research;
    constexpr int kFirst = sim::kFirstRepeatField, kLast = sim::kResearchFields - 1;
    Bag bag;
    for (int f = 1; f < sim::kUnreachableField; ++f) {
        bag.fields.push_back(f);
    }
    bag.levels = {{kFirst, 3}, {kLast, 255}};
    const auto level = [](const NewMap& map, int f) { return map.game->players.u8(0, kLevels + f); };
    NewMap all;
    const Bag along = all.bring(bag, technologies(std::nullopt));
    CHECK(level(all, kFirst) == 3);
    CHECK(level(all, kLast) == 255);
    CHECK(level(all, kFirst + 1) == 0);
    CHECK(all.field(kFirst) == 2);  // it never ends
    CHECK(along.levels == bag.levels);
    CHECK(sim::run_turn(*all.game, all_rules()).ok);
    for (const int more : {-1, 0, 1}) {  // the second level costs exactly so much
        CAPTURE(more);
        NewMap map;
        (void)map.bring(bag, technologies(research.cost_of(kFirst, 1) + more));
        CHECK(level(map, kFirst) == (more < 0 ? 1 : 2));
    }
    // A branch that is not finished here has no levels.
    NewMap early;
    CHECK(early.bring({.levels = bag.levels}, technologies(std::nullopt)).levels.empty());
    CHECK(level(early, kFirst) == 0);
    // At the end the higher number counts: levels are never lost.
    all.game->players.w8(0, kLevels + kFirst, 5);
    all.game->players.w8(0, kLevels + kFirst + 1, 1);
    CHECK(campaign::bag_after(bag, along, *all.game, 0).levels ==
          std::vector<campaign::BagLevels>{{kFirst, 5}, {kFirst + 1, 1}, {kLast, 255}});
    CHECK(campaign::bag_after(bag, {}, *NewMap{}.game, 0).levels == bag.levels);
}

TEST_CASE("campaign bag: what nobody can research has no cost and comes only without a limit (#2488)",
          "[save][campaign][bag]") {
    const sim::ResearchRules& research = all_rules().research;
    int foreign = 0;
    for (int t = 1; t < sim::kResearchApps; ++t) {
        if (research.app_field[static_cast<std::size_t>(t)] == sim::kUnreachableField) {
            foreign = t;
        }
    }
    REQUIRE(foreign > 0);
    CHECK_FALSE(campaign::technology_cost(research, foreign));
    CHECK_FALSE(campaign::technology_cost(research, -1));
    CHECK_FALSE(campaign::technology_cost(research, sim::kResearchApps));
    const Bag bag{.technologies = {foreign}};
    CHECK(NewMap{}.bring(bag, technologies(campaign::kMaxNumber)).technologies.empty());
    CHECK(NewMap{}.bring(bag, technologies(std::nullopt)).technologies == bag.technologies);
    // The endless levels behind the last field of a branch are no technologies: only a made-up file has one.
    Bag levels;
    for (int t = 1; t < sim::kResearchApps; ++t) {
        if (research.app_field[static_cast<std::size_t>(t)] >= sim::kFirstRepeatField) {
            levels.technologies.push_back(t);
        }
    }
    CHECK(NewMap{}.bring(levels, technologies(std::nullopt)).technologies.empty());
}

TEST_CASE("campaign fleet: generated ships and all weapon options cross maps (#2525)", "[save][campaign]") {
    NewMap first;
    auto& game = *first.game;
    game.num_ships = 0;
    const auto& rules = all_rules().design;
    sim::DesignState ds;
    ds.players = game.players;
    ds.num_players = game.num_players;
    ds.rng.set_seed(1207);
    ds.tactical_off = 0;
    for (int p : {0, 1}) {
        for (int app = 1; app <= 212; ++app) {
            ds.players.w8(p, kTech + app, 3);
        }
    }
    sim::ShipDesign sd(rules, ds);
    const auto put = [&](const sim::RecordTable& design, bool captured) {
        const int i = game.num_ships++;
        REQUIRE(i < game.ships.count());
        for (int b = 0; b < sim::kShipRecord; ++b) {
            game.ships.w8(i, b, b < sim::kDesignRecord ? design.u8(0, b) : 0);
        }
        game.ships.w8(i, 0x5D, captured ? 1 : 0);
        game.ships.w16(i, 0x72, i);
        game.ships.w16(i, 0x74, -1);
        const auto ship = sim::fleet_record(game.ships, i);
        CAPTURE(i, ship.design.name);
        CHECK(ship.captured == captured);
        REQUIRE(sim::ship_pass(game, all_rules(), 0, ship) == sim::ShipPass::ready);
    };
    const auto special = [&](const sim::DesignRecordBytes& bytes, bool captured) {
        sim::RecordTable d(sim::kDesignRecord, 1);
        for (std::size_t k = 0; k < bytes.size(); ++k) {
            d.w8(0, static_cast<int>(k), bytes[k]);
        }
        put(d, captured);
    };
    special(sim::prize_ship_design("Prize", &rules), false);
    first.put(65, 1, 0);
    game.leaders.w8(65, kKind, 0);
    game.leaders.w16(65, kAssigned, 0);
    game.ships.w16(0, 0x74, 65);
    ds.ships = game.ships;
    ds.num_ships = 1;
    ds.tactical_off = 1;
    sd.update_strategic_ship(0);
    put(ds.ships, false);
    ds.tactical_off = 0;
    for (int hull = 0; hull < sim::kInvaderDesigns; ++hull) {
        for (int difficulty = 0; difficulty <= 4; ++difficulty) {
            for (const bool round : {false, true}) {
                special(sim::invader_design(sim::kLayout8, hull, difficulty, "Prize", &rules, round), true);
            }
        }
    }
    for (int hull = 0; hull < 6; ++hull) {
        CAPTURE(hull);
        sim::RecordTable d(sim::kDesignRecord, 1);
        sd.strategic_design(d, 0, hull, game.hull_names);
        put(d, false);
        for (int kind = 0; kind <= 7; ++kind) {
            CAPTURE(kind);
            ds.asked_kind = kind;
            sim::RecordTable ai(sim::kDesignRecord, 1);
            sd.ai_design_ship(1, ai, hull, 0, 2, game.hull_names);
            put(ai, true);
        }
    }
    sim::RecordTable carrier(sim::kDesignRecord, 1);
    carrier.w8(0, 0, 'C');
    carrier.w8(0, 0x10, 4);
    carrier.w8(0, 0x5C, 32);
    int stacks = 0;
    (void)sd.add_fighters(1, carrier, stacks, 100);
    REQUIRE(stacks > 0);
    const int fighters = stacks;
    (void)sd.add_bombs(1, carrier, stacks, 100);
    REQUIRE(stacks > fighters);
    put(carrier, true);
    for (const int kind : {1, 2, 4}) {
        sim::FleetShip support{.design = {.name = "Support"}, .kind = kind};
        REQUIRE(sim::land_ship(game, all_rules(), first.mission, first.state, &support) >= 0);
    }
    for (int id = 1; id <= 39; ++id) {
        const bool missile = rules.weapon[static_cast<std::size_t>(id)][1] == 1;
        const int mask = rules.weapon_flags[static_cast<std::size_t>(id)][2];
        for (int bit = 0; bit < sim::kDesignWeaponMods; ++bit) {
            if (bit && (!sd.mod_bit_allowed(id, bit) || (bit == 13 ? !missile : !(mask & (1 << bit))))) {
                continue;
            }
            CAPTURE(id, bit);
            sim::DesignSpec spec{.name = "Test", .hull = 5, .picture = 43};
            spec.weapons[0] = {.weapon = static_cast<std::uint8_t>(id),
                               .count = 1,
                               .arc = 16,
                               .mods = static_cast<std::uint16_t>(bit ? 1 << bit : 0),
                               .ammo = static_cast<std::uint8_t>(missile ? 5 : 0)};
            sim::store_design(rules, ds, 0, 0, spec);
            put(sd.slot_copy(0, 0), false);
        }
    }
    std::size_t there = 0;  // the table has free slots in between; the experience says the place in the bag
    for (int i = 0; i < game.num_ships; ++i) {
        if (game.ships.u8(i, 0x64) == 0) {
            game.ships.w16(i, 0x72, static_cast<std::int64_t>(there++));
        }
    }
    const Bag bag = campaign::bag_after({}, {}, game, 0, true, false);
    REQUIRE(bag.ships.size() == there);
    REQUIRE(there > 200);
    auto forged = bag.ships.front();
    forged.design.weapons[0].count = 128;
    CHECK_FALSE(sim::fleet_numbers(forged));
    forged = bag.ships.front();
    forged.design.weapons[0].arc = 3;  // two sides: neither BUILD nor the original design has that
    CHECK_FALSE(sim::fleet_numbers(forged));
    forged = bag.ships.front();
    forged.design.specials[0] = 200;
    CHECK_FALSE(sim::fleet_numbers(forged));
    auto take = leaders(1);
    take.ships.emplace();
    for (const bool tactical : {false, true}) {
        NewMap next(tactical);
        next.game->num_ships = 0;
        next.game->leaders.w8(65, kKind, 0);
        const auto along = next.bring(bag, take);
        REQUIRE(along.ships.size() == bag.ships.size());
        const auto saved = campaign::parse_along(campaign::bag_lines(campaign::kAlongWord, along));
        REQUIRE(saved);
        CHECK(*saved == along);
        const auto& g = *next.game;
        const int prize = g.leaders.i16(65, kAssigned);
        REQUIRE(prize >= 0);
        CHECK(g.ships.i16(prize, 0x74) == 65);
        CHECK(g.ships.u8(prize, 0x5C) == 44);
        CHECK(g.ships.u8(prize, 0x20 + 3 * 8) == 15);
        for (int i = 0; i < g.num_ships; ++i) {
            if (g.ships.u8(i, 0x64) == 0) {
                const auto& original = bag.ships.at(static_cast<std::size_t>(g.ships.u16(i, 0x72)));
                CHECK((g.ships.u8(i, 0x5D) != g.ships.u8(i, 0x63)) == original.captured);
            }
        }
        const auto again = campaign::bag_after(bag, along, g, 0, true, false);
        REQUIRE(again.ships.size() == bag.ships.size());
        for (const auto& ship : again.ships) {
            CAPTURE(ship.experience);
            CHECK(ship == bag.ships.at(static_cast<std::size_t>(ship.experience)));
        }
    }
}

TEST_CASE("campaign fleet: whatever an author may build crosses maps with its officer (#2525)", "[save][campaign]") {
    // Designs by lot from all that the reader of a campaign allows (reader.cpp, warship()), and the largest stack a
    // rule table can give the computer's designs.
    std::uint32_t luck = 77;
    const auto pick = [&luck](std::uint32_t low, std::uint32_t high) {
        luck = luck * 1664525U + 1013904223U;
        return low + (luck >> 12) % (high - low + 1);
    };
    const auto byte = [&pick](std::uint32_t low, std::uint32_t high) {
        return static_cast<std::uint8_t>(pick(low, high));
    };
    NewMap first;
    auto& game = *first.game;
    constexpr int kShips = 120, kOfficer = 3;
    first.mission.designs.push_back({.name = "Odd", .hull = 1});
    first.mission.designs.back().weapons[0] = {.weapon = 14, .count = 1, .arc = 1, .mods = 0, .ammo = 3};
    while (first.mission.designs.size() < kShips) {
        sim::CampaignDesign d{.name = "D" + std::to_string(first.mission.designs.size()),
                              .hull = static_cast<int>(pick(0, 5)),
                              .picture = static_cast<int>(pick(0, 7)),
                              .drive = static_cast<int>(pick(0, 6)),
                              .armour = static_cast<int>(pick(1, 6)),
                              .shield = static_cast<int>(pick(0, 5)),
                              .computer = static_cast<int>(pick(0, 5))};
        for (std::size_t i = 0, n = pick(0, 8); i < n; ++i) {
            d.weapons[i] = {.weapon = byte(1, 39),
                            .count = byte(1, 99),
                            .arc = static_cast<std::uint8_t>(1U << pick(0, 4)),
                            .mods = static_cast<std::uint16_t>(pick(0, 0x7FFF)),
                            .ammo = byte(0, 20)};
        }
        for (std::size_t i = 0, n = pick(0, 8); i < n; ++i) {
            d.specials[i] = byte(1, 38);
        }
        first.mission.designs.push_back(std::move(d));
    }
    game.num_ships = 0;
    for (int i = 0; i < kShips; ++i) {
        const auto why = sim::carry_out_order(
            game, first.mission, first.state,
            {.kind = sim::CampaignOrderKind::create_ships, .who = 0, .star = 3, .number = i, .amount = 1}, first.step,
            &all_rules());
        INFO(why);
        REQUIRE(why.empty());
    }
    int odd = -1;
    for (int i = 0; i < game.num_ships; ++i) {
        if (game.ships.u8(i, 0x64) == 0 && game.ships.u8(i, 0) == 'O') {
            odd = i;
        }
    }
    REQUIRE(odd >= 0);
    first.put(kOfficer, 1, 0);
    game.leaders.w8(kOfficer, kKind, 0);
    game.leaders.w16(kOfficer, kAssigned, odd);
    game.ships.w16(odd, 0x74, kOfficer);
    // A stack above what BUILD allows, as with a rule table of more beams.
    game.ships.w8(odd, 0x1C + 8, 1);
    game.ships.w8(odd, 0x1C + 10, 127);
    game.ships.w8(odd, 0x1C + 11, 127);
    game.ships.w8(odd, 0x1C + 12, 16);

    const Bag bag = campaign::bag_after({}, {}, game, 0, true, false);
    REQUIRE(bag.ships.size() == kShips);
    CHECK(std::ranges::none_of(bag.ships, [](const auto& s) { return s.kind != 0; }));
    CHECK(std::ranges::count(bag.ships, kOfficer, &sim::FleetShip::officer) == 1);
    const auto lines = campaign::bag_lines(campaign::kBagWord, bag);
    Bag read;
    CHECK(std::ranges::all_of(lines, [&read](const auto& line) { return campaign::read_bag_line(line, read); }));
    CHECK(read == bag);
    for (const bool tactical : {true, false}) {
        CAPTURE(tactical);
        NewMap next(tactical);
        next.game->num_ships = 0;
        next.game->leaders.w8(kOfficer, kKind, 0);
        auto take = leaders(std::nullopt);
        take.ships.emplace();
        const Bag along = next.bring(bag, take);
        CHECK(along.ships.size() == bag.ships.size());
        CHECK(next.serving() == std::vector<int>{kOfficer});
        // Every part of every ship is there again, and in the bag behind this map, too.
        const auto& there = next.game->ships;
        int aboard = 0;
        for (int i = 0; i < next.game->num_ships; ++i) {
            if (there.u8(i, 0x64) != 0) {
                continue;
            }
            auto now = sim::fleet_record(there, i);
            CAPTURE(now.design.name);
            const auto packed =
                std::ranges::find_if(bag.ships, [&](const auto& s) { return s.design.name == now.design.name; });
            REQUIRE(packed != bag.ships.end());
            // The officer as the map has it, and on the other side the ship that he says he is on.
            now.officer = there.i16(i, 0x74);
            CHECK(now == *packed);
            if (now.officer >= 0) {
                ++aboard;
                CHECK(next.game->leaders.i16(now.officer, kAssigned) == i);
            }
        }
        CHECK(aboard == 1);
        const Bag again = campaign::bag_after(bag, along, *next.game, 0, true, false);
        CHECK(again.ships.size() == bag.ships.size());
        for (const auto& ship : bag.ships) {
            CAPTURE(ship.design.name);
            CHECK(std::ranges::find(again.ships, ship) != again.ships.end());
        }
    }
    // Only a record nobody understands stays behind, and then without its officer.
    game.ships.w8(odd, 0x10, 77);
    const Bag strange = campaign::bag_after({}, {}, game, 0, true, false);
    const auto unknown = std::ranges::find(strange.ships, -1, &sim::FleetShip::kind);
    REQUIRE(unknown != strange.ships.end());
    CHECK(unknown->officer == -1);
    CHECK(numbers(strange) == std::vector<int>{kOfficer});
}

TEST_CASE("campaign fleet: a whole fleet comes along after turns at home, with the ships nobody builds (#2860)",
          "[save][campaign]") {
    const int turns = GENERATE(1, 3, 30);
    CAPTURE(turns);
    NewMap first;
    auto& game = *first.game;
    const auto& rules = all_rules().design;
    const auto home_of = [](const sim::TurnState& g) {
        constexpr int kHomePlanet = 0x29, kPlanetStar = 2;
        return static_cast<int>(g.planets.u8(g.players.u16(0, kHomePlanet), kPlanetStar));
    };
    std::vector<std::string> names;
    // A ship in orbit at home, and then the design over it.
    const auto put = [&](const sim::DesignRecordBytes& bytes, int builder) {
        const sim::FleetShip any{.design = {.name = "Any"}};
        const int slot = sim::land_ship(game, all_rules(), first.mission, first.state, &any);
        REQUIRE(slot >= 0);
        REQUIRE(game.ships.i16(slot, 0x65) == home_of(game));
        for (int k = 0; k < sim::kDesignRecord; ++k) {
            game.ships.w8(slot, k, bytes[static_cast<std::size_t>(k)]);
        }
        game.ships.w8(slot, 0x5D, builder);
        game.ships.set_mark(slot, 0);  // won or captured on this map: none of them came along (#2885)
        names.push_back(sim::fleet_record(game.ships, slot).design.name);
        return slot;
    };
    game.num_ships = 0;
    const int prize = put(sim::prize_ship_design("Prize", &rules), 0);
    first.put(65, 1, 0);
    game.leaders.w8(65, kKind, 0);
    game.leaders.w16(65, kAssigned, prize);
    game.ships.w16(prize, 0x74, 65);
    const int invaders = sim::layout_of(game.players).code(sim::SpecialOwner::invaders);
    for (int hull = 0; hull < sim::kInvaderDesigns; ++hull) {
        for (const int difficulty : {0, 2, 4}) {
            put(sim::invader_design(sim::layout_of(game.players), hull, difficulty,
                                    std::format("R{}{}", hull, difficulty), &rules, difficulty == 2),
                invaders);
        }
    }
    // Other weapons, devices and shields under the same picture, as battles and other programs may leave them.
    for (const int like : {prize, prize + 1, prize + 10}) {
        const int slot = put(sim::prize_ship_design("X", &rules), 0);
        for (int k = 0; k < sim::kDesignRecord; ++k) {
            game.ships.w8(slot, k, game.ships.u8(like, k));
        }
        names.back() = std::format("Like{}", like);
        for (std::size_t k = 0; k <= names.back().size(); ++k) {
            game.ships.w8(slot, static_cast<int>(k), k < names.back().size() ? names.back()[k] : 0);
        }
        game.ships.w8(slot, 0x12, 3);
        game.ships.w8(slot, 0x1C, 9);
        game.ships.w8(slot, 0x1E, 7);
        game.ships.w8(slot, 0x1F, 7);
        game.ships.w8(slot, 0x20, 16);
        game.ships.w8(slot, 0x19, game.ships.u8(slot, 0x19) | 4);
    }
    // And some that an author gives.
    for (int i = 0; i < 12; ++i) {
        sim::CampaignDesign d{.name = std::format("Own{}", i), .hull = i % 6, .picture = i % 8, .drive = i % 7};
        d.weapons[0] = {.weapon = static_cast<std::uint8_t>(1 + 3 * i), .count = 5, .arc = 2, .ammo = 5};
        d.specials[0] = static_cast<std::uint8_t>(1 + 2 * i);
        names.push_back(d.name);
        first.mission.designs.push_back(std::move(d));
        REQUIRE(sim::carry_out_order(game, first.mission, first.state,
                                     {.kind = sim::CampaignOrderKind::create_ships,
                                      .who = 0,
                                      .star = home_of(game),
                                      .number = i,
                                      .amount = 1},
                                     first.step, &all_rules())
                    .empty());
    }
    const auto all = [](const sim::TurnState& g) {
        std::vector<std::pair<sim::FleetShip, int>> out;
        for (int i = 0; i < g.num_ships; ++i) {
            if (g.ships.i8(i, 0x63) == 0 && g.ships.u8(i, 0x64) == 0) {
                out.emplace_back(sim::fleet_record(g.ships, i), i);
            }
        }
        return out;
    };
    const auto named = [](const auto& ships, const std::string& name) {
        const auto found = std::ranges::find_if(ships, [&](const auto& s) { return s.first.design.name == name; });
        REQUIRE(found != ships.end());
        return *found;
    };
    const auto before = all(game);
    REQUIRE(before.size() == names.size());
    for (int t = 0; t < turns; ++t) {
        game.players.w32(0, kTreasury, 1'000'000);  // ships without command points are sold
        REQUIRE(sim::run_turn(game, all_rules()).ok);
    }
    const auto after = all(game);
    // Turns at home change the drive and the crew, nothing else.
    for (const std::string& name : names) {
        CAPTURE(name);
        const auto was = named(before, name).first;
        auto is = named(after, name).first;
        CHECK(is.kind == 0);
        CHECK(is.drive != (name == "Prize" ? 6 : -1));
        is.drive = was.drive;
        is.level = was.level;
        is.experience = was.experience;
        CHECK(is == was);
    }
    const Bag bag = campaign::bag_after({}, {}, game, 0, true, false);
    CHECK(bag.ships.size() == names.size());
    Bag read;
    for (const std::string& line : campaign::bag_lines(campaign::kBagWord, bag)) {
        CHECK(campaign::read_bag_line(line, read));
    }
    CHECK(read == bag);
    for (const bool tactical : {true, false}) {
        CAPTURE(tactical);
        NewMap next(tactical);
        next.game->num_ships = 0;
        next.game->leaders.w8(65, kKind, 0);
        auto take = leaders(std::nullopt);
        take.ships.emplace();
        const Bag along = next.bring(bag, take);
        CHECK(std::ranges::count(along.ship_results, sim::ShipPass::ready) == std::ssize(names));
        const auto there = all(*next.game);
        for (const std::string& name : names) {
            CAPTURE(name);
            const auto [was, from] = named(after, name);
            const auto [is, to] = named(there, name);
            CHECK(is == was);
            // The same record but for its price and date; an invader's speed and picture set, too.
            for (int k = 0; k < sim::kDesignRecord; ++k) {
                if (k != 0x11 && k < 0x5D && k != 0x14) {
                    CAPTURE(k);
                    CHECK(next.game->ships.u8(to, k) == game.ships.u8(from, k));
                }
            }
            if (name.starts_with("R") || name.starts_with("Prize")) {
                CHECK(next.game->ships.u8(to, 0x5D) == game.ships.u8(from, 0x5D));
                CHECK(next.game->ships.u8(to, 0x60) == game.ships.u8(from, 0x60));
            }
        }
        const auto [is, slot] = named(there, "Prize");
        CHECK(next.game->ships.i16(slot, 0x74) == 65);
        CHECK(next.game->leaders.i16(65, kAssigned) == slot);
    }
}

TEST_CASE("campaign fleet: a ship of which 0.167.0 has kept only the name is lost, not waiting (#2860)",
          "[save][campaign]") {
    Bag bag;
    REQUIRE(campaign::read_bag_line("bag ship -1 -1 0 0 0 0 -1 0:0:0:0///Prize", bag));
    REQUIRE(campaign::read_bag_line("bag ship -1 0 1 1 0 0 -1 0:0:0:0///Scout", bag));
    NewMap map;
    map.game->num_ships = 0;
    Bring take;
    take.ships.emplace();
    const Bag along = map.bring(bag, take);
    CHECK(along.ship_results == std::vector{sim::ShipPass::unsupported, sim::ShipPass::ready});
    // A map that takes no ships tells it, too: behind it the ship is gone.
    NewMap none;
    for (const int most : {-1, 0}) {
        Bring what;
        if (most == 0) {
            what.ships.emplace().choose = same_number(0);
        }
        CHECK(none.bring(bag, what).ship_results == std::vector{sim::ShipPass::unsupported, sim::ShipPass::absent});
    }
    // It was told on this map, so the next one does not speak of it again.
    const Bag next = campaign::bag_after(bag, along, *map.game, 0, true, false);
    REQUIRE(next.ships.size() == 1);
    CHECK(next.ships.front().design.name == "Scout");
}

TEST_CASE("campaign fleet: the starting designs come along, untouched and changed (#2861)", "[save][campaign]") {
    NewMap first;
    auto& game = *first.game;
    const auto& rules = all_rules().design;
    for (int i = 0; i < 5; ++i) {  // the made-up data have no names for them
        game.players.w8(0, 0x326 + i * sim::kDesignRecord, 'A' + i);
        game.players.w8(0, 0x327 + i * sim::kDesignRecord, 0);
    }
    Bag bag = campaign::bag_after({}, {}, game, 0, false, true);
    REQUIRE(bag.designs.size() == 5);
    // Each has a weapon with a number of shots that the weapon box does not give.
    CHECK(std::ranges::any_of(bag.designs, [&](const auto& d) {
        return std::ranges::any_of(d.design.weapons, [&](const auto& w) {
            return w.weapon != 0 && w.ammo != 0 && rules.weapon[w.weapon][1] != 1;
        });
    }));
    SECTION("untouched") {}
    SECTION("one weapon less") {
        sim::DesignState ds;
        ds.players = game.players;
        ds.num_players = game.num_players;
        ds.stardate = static_cast<int>(game.stardate);
        for (auto& d : bag.designs) {
            auto spec = d.design;
            const auto w = std::ranges::find_if(spec.weapons, [](const auto& x) { return x.count > 1; });
            if (w == spec.weapons.end()) {
                continue;
            }
            --w->count;
            // As BUILD does it: what the slot had before stays allowed there.
            const auto fault = sim::check_design(rules, ds, 0, d.source, spec);
            INFO((fault ? *fault : std::string{}));
            CHECK_FALSE(fault);
            sim::store_design(rules, ds, 0, d.source, spec);
        }
        game.players = ds.players;
        const Bag changed = campaign::bag_after({}, {}, game, 0, false, true);
        CHECK(changed.designs != bag.designs);
        bag = changed;
    }
    NewMap next;
    for (int k = 0; k < 5 * sim::kDesignRecord; ++k) {
        next.game->players.w8(0, 0x326 + k, 0);
    }
    Bring take;
    take.designs = true;
    const Bag along = next.bring(bag, take);
    CHECK(along.design_results == std::vector(5, sim::ShipPass::ready));
    const Bag there = campaign::bag_after({}, {}, *next.game, 0, false, true);
    REQUIRE(there.designs.size() == 5);
    for (std::size_t i = 0; i < there.designs.size(); ++i) {
        CAPTURE(i);
        CHECK(there.designs[i].design == bag.designs[i].design);
    }
}

TEST_CASE("campaign fleet: what a strategic battle renews stays aboard on the next map (#2525)", "[save][campaign]") {
    // Device 7 takes the shield's place in BUILD, but the renewal of a strategic ship fits both.
    NewMap first(false);
    auto& game = *first.game;
    const auto& rules = all_rules().design;
    for (int app = 1; app <= 212; ++app) {
        game.players.w8(0, kTech + app, 3);
    }
    game.num_ships = 0;
    for (int device = 1; device <= 38; ++device) {
        const int i = game.num_ships++;
        for (int b = 0; b < sim::kShipRecord; ++b) {
            game.ships.w8(i, b, 0);
        }
        game.ships.w8(i, 0, 'D');
        game.ships.w8(i, 1, '0' + device / 10);
        game.ships.w8(i, 2, '0' + device % 10);
        game.ships.w8(i, 0x10, 3);
        game.ships.w8(i, 0x5C, 24 + device % 8);
        game.ships.w8(i, 0x17 + device / 8, std::int64_t{1} << (device % 8));
        game.ships.w16(i, 0x74, -1);
    }
    sim::DesignState ds;
    ds.players = game.players;
    ds.num_players = game.num_players;
    ds.ships = game.ships;
    ds.num_ships = game.num_ships;
    ds.tactical_off = 1;
    sim::ShipDesign sd(rules, ds);
    for (int i = 0; i < game.num_ships; ++i) {
        sd.update_strategic_ship(i);
    }
    game.ships = ds.ships;
    const Bag bag = campaign::bag_after({}, {}, game, 0, true, false);
    REQUIRE(bag.ships.size() == 38);
    CHECK(std::ranges::all_of(bag.ships, [](const auto& s) {
        return s.kind == 0 && s.design.shield > 0 && s.design.computer > 0 && s.drive > 0 && s.armour > 0 &&
               s.design.weapons[0].weapon > 0;
    }));
    Bring take;
    take.ships.emplace();
    for (const bool tactical : {true, false}) {
        CAPTURE(tactical);
        NewMap next(tactical);
        next.game->num_ships = 0;
        const Bag along = next.bring(bag, take);
        REQUIRE(along.ships.size() == bag.ships.size());
        const Bag again = campaign::bag_after(bag, along, *next.game, 0, true, false);
        REQUIRE(again.ships.size() == bag.ships.size());
        for (const auto& ship : bag.ships) {
            CAPTURE(ship.design.name);
            CHECK(std::ranges::find(again.ships, ship) != again.ships.end());
        }
    }
}

TEST_CASE("campaign fleet: what the author's start creates keeps its room (#2525)", "[save][campaign]") {
    NewMap map;
    map.mission.designs.push_back({.name = "Escort", .hull = 1});
    map.mission.reserve_design = 0;
    map.mission.at_start = {
        {.kind = sim::CampaignOrderKind::create_ships, .who = 1, .star = 3, .number = 0, .amount = 20},
        {.kind = sim::CampaignOrderKind::create_ships, .who = 1, .star = 3, .number = 0, .amount = 5}};
    Bring take;
    auto& ships = take.ships.emplace();
    ships.at_least = same_number(campaign::kShipLimit);
    ships.reserve = "escort";
    Bag bag;
    SECTION("reserves") {}
    SECTION("ships of the player") {
        bag.ships.assign(600, {.design = {.name = "Many"}});
    }
    const int room = sim::fleet_room(*map.game);
    REQUIRE(room <= campaign::kShipLimit + 20);
    const Bag along = map.bring(bag, take);
    CHECK(static_cast<int>(along.ships.size()) == std::min(room - 25, campaign::kShipLimit));
    for (const auto& order : map.mission.at_start) {
        CHECK(sim::carry_out_order(*map.game, map.mission, map.state, order, map.step, &all_rules()).empty());
    }
}

TEST_CASE("campaign fleet: the start keeps the most places it takes at one time (#2851)", "[save][campaign]") {
    using Kind = sim::CampaignOrderKind;
    NewMap map;
    map.mission.designs.push_back({.name = "Escort", .hull = 1});
    map.mission.groups = 2;
    map.state.groups = {0, 0};
    const auto create = [](int amount, int group = -1) {
        return sim::CampaignOrder{
            .kind = Kind::create_ships, .who = 1, .star = 3, .index = group, .number = 0, .amount = amount};
    };
    const sim::CampaignOrder reach{.kind = Kind::end_goal, .index = 0, .state = sim::GoalState::reached};
    const sim::CampaignOrder first_goes{.kind = Kind::remove_group, .index = 0};
    const sim::CampaignOrder loose_go{.kind = Kind::remove_ships, .who = 1};
    map.mission.goals.push_back({.required = false, .then = {create(20)}});
    map.state.goals.push_back({});
    int most = 0;
    SECTION("behind a goal that is reached at once, and only once") {
        map.mission.at_start = {create(5), reach};
        most = 25;
    }
    SECTION("a goal that has failed gives nothing") {
        auto fails = reach;
        fails.state = sim::GoalState::failed;
        map.mission.at_start = {create(20), fails};
        most = 20;
    }
    SECTION("a group that goes makes room for the next one") {
        map.mission.at_start = {create(20, 0), first_goes, create(20, 0), create(5, 1)};
        most = 25;
    }
    SECTION("so do ships without a group") {
        map.mission.at_start = {create(20), loose_go, create(18, 1), create(7)};
        most = 25;
    }
    SECTION("the first ones can be the most") {
        map.mission.at_start = {create(20, 0), create(20, 1), first_goes, create(3)};
        most = 40;
    }
    REQUIRE(most > 0);
    Bring take;
    take.ships.emplace();
    Bag bag;
    bag.ships.assign(600, {.design = {.name = "Many"}});
    const int room = sim::fleet_room(*map.game);
    REQUIRE(room <= campaign::kShipLimit + 20);
    const Bag along = map.bring(bag, take);
    CHECK(static_cast<int>(along.ships.size()) == room - most);
    const auto begun = sim::begin_mission(*map.game, map.mission, map.state, &all_rules());
    CHECK(begun.refused == 0);
    CHECK(begun.dropped == 0);
}

TEST_CASE("campaign fleet: a thousand ships wait, the ones worth least are given up and told (#2525)",
          "[save][campaign]") {
    NewMap map;
    auto& game = *map.game;
    game.num_ships = 0;
    for (int i = 0; i < 3; ++i) {
        const sim::FleetShip ship{.design = {.name = "Big", .hull = 5, .picture = 43}, .experience = 100 + i};
        REQUIRE(sim::land_ship(game, all_rules(), map.mission, map.state, &ship) >= 0);
    }
    Bag bag{.leaders = {{3, 50}}};
    bag.ships.assign(static_cast<std::size_t>(campaign::kMostWaiting), {.design = {.name = "Old"}, .experience = 9});
    bag.ships[7] = {.design = {.name = "Freight"}, .kind = 2};
    bag.ships[8] = {.design = {.name = "Green"}, .experience = 1};
    bag.ships[9] = {.design = {.name = "Pilot"}, .officer = 3};
    const Bag after = campaign::bag_after(bag, {}, game, 0, true, false);
    CHECK(after.ships.size() == static_cast<std::size_t>(campaign::kMostWaiting));
    CHECK(after.given_up == 3);
    const auto count = [&](const std::string& name) {
        return std::ranges::count_if(after.ships, [&](const auto& s) { return s.design.name == name; });
    };
    CHECK(count("Big") == 3);
    CHECK(count("Pilot") == 1);
    CHECK(count("Freight") == 0);
    CHECK(count("Green") == 0);
    CHECK(count("Old") == campaign::kMostWaiting - 4);
    // The number goes with the run and is told once.
    Bag read;
    for (const auto& line : campaign::bag_lines(campaign::kBagWord, after)) {
        REQUIRE(campaign::read_bag_line(line, read));
    }
    CHECK(read == after);
    game.num_ships = 0;
    CHECK(campaign::bag_after(after, {}, game, 0, true, false).given_up == 0);
}

TEST_CASE("campaign fleet: refit snapshots survive saves and stop at completion", "[save][campaign]") {
    NewMap map;
    auto& g = *map.game;
    g.num_ships = 1;
    g.ships = sim::RecordTable(sim::kShipRecord, 1);
    g.ships.w8(0, 0, 'A');
    g.ships.w16(0, 0x74, -1);
    const auto before = g.players.marks();
    sim::remember_refit(g.players, g.ships, 0);
    CHECK(g.players.marks() == before);
    g.players.set_mark(sim::kWatchRefits, 1);
    sim::remember_refit(g.players, g.ships, 0);
    g.ships.w8(0, 0, 'B');
    g.ships.w8(0, 0x64, 4);
    g.ships.w16(0, 0x72, 81);
    sim::remember_refit(g.players, g.ships, 0);
    const auto lines = campaign::mark_lines({.players = g.players.marks()});
    const auto marks = campaign::parse_marks(lines, 0);
    REQUIRE(marks);
    auto twice = lines;
    twice.insert(twice.end(), lines.begin(), lines.end());
    CHECK_FALSE(campaign::parse_marks(twice, 0));
    CHECK_FALSE(campaign::parse_marks(std::vector<std::string>{"refit 0 " + std::string(200, '0')}, 0));
    CHECK_FALSE(campaign::parse_marks(std::vector<std::string>{"refit 2000 " + std::string(200, '1')}, 0));
    g.players.set_marks(marks->players);
    const auto old = campaign::bag_after({}, {}, g, 0, true, false);
    REQUIRE(old.ships.size() == 1);
    CHECK(old.ships.front().design.name == "A");
    CHECK(old.ships.front().experience == 81);
    CHECK(old.ships.front().refitting);
    g.ships.w8(0, 0x64, 0);
    const auto done = campaign::bag_after({}, {}, g, 0, true, false);
    CHECK(done.ships.front().design.name == "B");
    CHECK_FALSE(done.ships.front().refitting);
}

TEST_CASE("campaign fleet: strategic slots stay automatic and BUILD fits local engines", "[save][campaign]") {
    NewMap strategic(false);
    auto& game = *strategic.game;
    const auto prior = sim::fleet_record(game.players, 0, 0);
    const Bag bag{
        .designs = {{.design = {.name = "Custom", .hull = 2, .picture = 16}, .drive = 6, .armour = 6, .source = 0}}};
    Bring plans;
    plans.designs = true;
    const auto waiting = strategic.bring(bag, plans);
    CHECK(waiting.designs.empty());
    CHECK(sim::fleet_record(game.players, 0, 0) == prior);
    CHECK(campaign::bag_after(bag, waiting, game, 0, false, true).designs == bag.designs);
    NewMap next;
    const int tech = all_rules().design.drive[6][0];
    const int armour = all_rules().design.armour[6][0];
    auto& players = next.game->players;
    players.set_mark(sim::research_mark(0, sim::kResearchNoted), 1);
    for (const int part : {tech, armour}) {
        const int word = sim::research_mark(0, part / 32);
        players.set_mark(word, players.mark(word) | (1U << (part % 32)));
    }
    CHECK(sim::ship_pass(*next.game, all_rules(), 0, bag.designs.front()) == sim::ShipPass::locked);
    CHECK(next.bring(bag, plans).designs == bag.designs);
    CHECK(players.u8(0, 0x326) == 'C');
    CHECK(players.u8(0, 0x326 + 0x13) != 6);
    CHECK(players.u8(0, 0x326 + 0x16) != 6);
}

TEST_CASE("campaign fleet: survivors arrive repaired with design, crew and officer (#2525)", "[save][campaign]") {
    NewMap first;
    auto& old = *first.game;
    old.current_player = 1;  // the other seat does not supply the bag
    old.num_ships = 10;
    for (int i = 0; i < old.num_ships; ++i) {
        auto& table = old.ships;
        for (int b = 0; b < sim::kShipRecord; ++b) {
            table.w8(i, b, 0);
        }
        table.w8(i, 0, 'A' + i);
        table.w8(i, 0x63, i == 9 ? 1 : 0);
        table.w8(i, 0x64, i == 9 ? 0 : i);
        table.w8(i, 0x71, 2);
        table.w16(i, 0x72, 123 + i);
        table.w16(i, 0x74, i == 1 ? 3 : -1);
        table.w8(i, 0x7B, 8);
        table.w8(i, 0x7D, 9);
    }
    old.ships.w8(1, 0x10, 2);
    old.ships.w8(1, 0x5C, 18);
    old.ships.w8(1, 0x13, 1);
    old.ships.w8(1, 0x16, 1);
    old.ships.w8(1, 0x12, 1);
    old.ships.w8(1, 0x15, 1);
    old.ships.w8(1, 0x17, 2);
    old.ships.w16(1, 0x1C, 1);
    old.ships.w8(1, 0x1E, 3);
    old.ships.w8(1, 0x1F, 1);  // two mounts damaged
    old.ships.w8(1, 0x20, 1);
    old.ships.w8(0, 0x11, 1);
    old.ships.w8(2, 0x11, 2);
    old.ships.w8(4, 0x11, 4);
    first.put(3, 1, 0);
    old.leaders.w8(3, kKind, 0);
    old.leaders.w16(3, kAssigned, 1);
    const Bag bag = campaign::bag_after({}, {}, old, 0, true, false);
    REQUIRE(bag.ships.size() == 4);
    CHECK(bag.ships[1].officer == 3);
    CHECK(bag.ships[1].design.name == "B");
    CHECK(bag.ships[3].design.name == "E");
    CHECK(campaign::bag_after({}, {}, old, 0, false, false).ships.empty());

    NewMap next;
    auto& game = *next.game;
    game.current_player = 1;
    game.leaders.w8(3, kKind, 0);
    next.mission.groups = 1;
    next.mission.arrival_group = 0;
    next.state.groups = {0};
    Bring what = leaders(1);
    what.ships.emplace();
    const int tech = all_rules().design.shield[1][0];
    REQUIRE(tech > 0);
    game.players.w8(0, kTech + tech, 0);
    CHECK_FALSE(campaign::leader_choice(game, all_rules(), next.mission, bag, what, Level::normal));
    const Bag along = next.bring(bag, what);
    REQUIRE(along.ships.size() == 4);
    CHECK(next.state.groups == std::vector<std::int64_t>{4});
    CHECK_FALSE(next.knows(tech));
    const int slot = game.leaders.i16(3, kAssigned);
    REQUIRE(slot >= 0);
    CHECK(game.leaders.u8(3, kStatus) == 1);
    CHECK(game.ships.i16(slot, 0x74) == 3);
    CHECK(game.ships.u8(slot, 0x63) == 0);
    CHECK(game.ships.u8(slot, 0x64) == 0);
    CHECK(game.ships.u16(slot, 0x65) == game.planets.u8(game.players.u16(0, 0x29), 2));
    CHECK(game.ships.u8(slot, 0x71) == 2);
    CHECK(game.ships.u16(slot, 0x72) == 124);
    CHECK(game.ships.u8(slot, 0x7B) == 0);
    CHECK(game.ships.u8(slot, 0x7D) == 0);
    CHECK(game.ships.u8(slot, 0x1F) == 3);
    for (const int offset : {0, 0x10, 0x12, 0x13, 0x15, 0x16, 0x17, 0x1C, 0x1E, 0x20, 0x5C}) {
        CAPTURE(offset);
        CHECK(game.ships.u8(slot, offset) == old.ships.u8(1, offset));
    }
    std::vector<int> kinds;
    for (int i = 0; i < game.num_ships; ++i) {
        if (sim::ship_group(game.ships, i) == 0) {
            kinds.push_back(game.ships.u8(i, 0x11));
        }
    }
    std::ranges::sort(kinds);
    CHECK(kinds == std::vector<int>{0, 1, 2, 4});
}

TEST_CASE("campaign fleet: one mark takes both places and a reservation holds both back", "[save][campaign]") {
    NewMap map;
    auto& g = *map.game;
    g.leaders.w8(1, kKind, 0);
    g.leaders.w8(2, kKind, 1);
    Bag bag{.leaders = {{1, 200}, {2, 70}},
            .ships = {{.design = {.name = "Twin"}, .officer = 1}, {.design = {.name = "Twin"}}}};
    Bring take = leaders(1);
    take.ships.emplace().choose = same_number(1);
    const auto pick = [&] { return campaign::leader_choice(g, all_rules(), map.mission, bag, take, Level::normal); };
    auto choice = pick();
    REQUIRE(choice);
    CHECK(choice->marked() == std::vector<int>{1, -1});
    CHECK_FALSE(choice->toggle(1));
    CHECK_FALSE(choice->toggle(2));
    REQUIRE(choice->toggle(0));
    REQUIRE(choice->toggle(1));
    REQUIRE(choice->toggle(2));
    const auto ids = choice->marked();
    CHECK(ids == std::vector<int>{2, -2});
    CHECK(pick()->marked() == std::vector<int>{1, -1});  // another attempt
    SECTION("one twin waits and the other is lost") {
        const auto along =
            campaign::bring_along(g, all_rules(), map.mission, map.state, bag, take, Level::normal, map.step, &ids);
        REQUIRE(along.ships.size() == 1);
        CHECK(along.ships[0].source == 1);
        CHECK(map.serving() == std::vector<int>{2});
        CHECK(along.ship_results[0] == sim::ShipPass::left);
        g.num_ships = 0;
        const Bag later = campaign::bag_after(bag, along, g, 0);
        REQUIRE(later.ships.size() == 1);
        CHECK(later.ships.front() == bag.ships.front());
        NewMap third;
        third.game->leaders.w8(1, kKind, 0);
        CHECK(third.bring(later, take).ships.size() == 1);
        CHECK(third.game->leaders.i16(1, kAssigned) >= 0);
    }
    SECTION("reserved on the next map") {
        sim::reserve_map_leaders(g, {1});
        CHECK_FALSE(pick());
        const auto along = map.bring(bag, take);
        CHECK(along.ship_results == std::vector<sim::ShipPass>{sim::ShipPass::officer, sim::ShipPass::ready});
        CHECK(map.serving() == std::vector<int>{2});
    }
    SECTION("author takes no leaders") {
        take.leaders.reset();
        CHECK_FALSE(pick());
        CHECK(map.bring(bag, take).ships.front().source == 1);
    }
    SECTION("no ships, no detached officer") {
        take.ships->choose = same_number(0);
        CHECK_FALSE(pick());
        CHECK(map.bring(bag, take).ships.empty());
        CHECK(map.serving() == std::vector<int>{2});
    }
}

TEST_CASE("campaign fleet: reserves fill a shortfall within the fleet table, excess command costs BC",
          "[save][campaign]") {
    NewMap map;
    auto& g = *map.game;
    map.mission.designs.push_back({.name = "Escort", .hull = 2});
    map.mission.reserve_design = 0;
    map.mission.groups = 1;
    map.mission.arrival_group = 0;
    map.state.groups = {0};
    Bring take;
    auto& ships = take.ships.emplace();
    ships.at_least = same_number(8);
    ships.choose = same_number(8);
    ships.max_hull = 2;
    Bag bag{.ships = {{.design = {.name = "Scout"}}, {.design = {.name = "Giant", .hull = 3, .picture = 24}}}};
    SECTION("one survivor, seven reserves") {
        auto along = map.bring(bag, take);
        REQUIRE(along.ships.size() == 8);
        CHECK(along.ships.front().source == 0);
        CHECK(along.ships.back().design.name == "Escort");
        CHECK(along.ship_results[1] == sim::ShipPass::size);
        CHECK(map.state.groups[0] == 8);
        CHECK(along.command_cost > 0);
        CHECK(along.command_cost == g.players.u16(0, 0xBC));
    }
    SECTION("an empty bag") {
        CHECK(map.bring({}, take).ships.size() == 8);
    }
    SECTION("a locked reserve cannot evade the map's research rules") {
        map.mission.designs.front().shield = 1;
        const int tech = all_rules().design.shield[1][0];
        g.players.set_mark(sim::research_mark(0, sim::kResearchNoted), 1);
        g.players.set_mark(sim::research_mark(0, tech / 32), 1U << (tech % 32));
        const auto along = map.bring({}, take);
        CHECK(along.ships.empty());
        CHECK(along.missing == 8);
        CHECK(map.state.groups[0] == 0);
    }
    SECTION("one place in the table") {
        g.num_ships = g.ships.count();
        for (int i = 0; i < g.num_ships; ++i) {
            g.ships.w8(i, 0x64, 6);
        }
        g.ships.w8(0, 0x64, 5);
        bag.ships[1].design = {.name = "Other"};
        REQUIRE(campaign::leader_choice(g, all_rules(), map.mission, bag, take, Level::normal));
        const auto along = map.bring(bag, take);
        CHECK(along.ships.size() == 1);
        CHECK(along.ship_results[1] == sim::ShipPass::space);
        CHECK(along.missing == 7);
        CHECK(sim::fleet_room(g) == 0);
        CHECK_FALSE(campaign::leader_choice(g, all_rules(), map.mission, bag, take, Level::normal));
        CHECK(map.bring(bag, take).ship_results.front() == sim::ShipPass::space);
    }
}

TEST_CASE("campaign fleet: the newest plan of a slot goes first, an older one waits (#2861)", "[save][campaign]") {
    NewMap map;
    auto& game = *map.game;
    const int tech = all_rules().design.shield[1][0];
    game.players.w8(0, kTech + tech, 0);
    Bag bag{.designs = {{.design = {.name = "First", .shield = 1}, .source = 0},
                        {.design = {.name = "Next"}, .source = 0}}};
    Bring what{.designs = true};
    auto along = map.bring(bag, what);
    CHECK(along.design_results == std::vector<sim::ShipPass>{sim::ShipPass::space, sim::ShipPass::ready});
    CHECK(game.players.u8(0, 0x326) == 'N');
    auto later = campaign::bag_after(bag, along, game, 0, false, true);
    REQUIRE(later.designs.size() >= 2);
    CHECK(later.designs[0] == bag.designs[0]);
    CHECK(later.designs[1].design.name == "Next");
    NewMap next;
    next.game->players.w8(0, kTech + tech, 3);
    const auto arrived = next.bring(later, what);
    REQUIRE(arrived.design_results.size() >= 2);
    CHECK(arrived.design_results[0] == sim::ShipPass::space);
    CHECK(arrived.design_results[1] == sim::ShipPass::ready);
    CHECK(next.game->players.u8(0, 0x326) == 'N');
    REQUIRE(arrived.designs.size() >= 1);
    const auto lines = campaign::bag_lines(campaign::kAlongWord, arrived);
    CHECK(campaign::parse_along(lines, &later));  // a save of the first turn knows them again
}

TEST_CASE("campaign fleet: what the game designs for a map does not push out the player's design (#2861)",
          "[save][campaign]") {
    const auto name = [](NewMap& map, int slot, char letter) {
        map.game->players.w8(0, 0x326 + slot * sim::kDesignRecord, letter);
        map.game->players.w8(0, 0x327 + slot * sim::kDesignRecord, 0);
    };
    const auto& rules = all_rules().design;
    const auto behind = [&](const Bag& bag, const Bag& along, NewMap& map) {
        return campaign::bag_after(bag, along, *map.game, 0, false, true, &rules);
    };
    const auto build = [&](NewMap& map, int slot, const std::string& called, int date) {
        auto& game = *map.game;
        sim::DesignState ds;
        ds.players = game.players;
        ds.num_players = game.num_players;
        ds.stardate = date;
        sim::store_design(rules, ds, 0, slot, {.name = called});
        game.players = ds.players;
    };
    // Map one: the player's design stands in slot 0, the other four are those of the game.
    NewMap one;
    for (int i = 0; i < 5; ++i) {
        name(one, i, static_cast<char>('a' + i));
    }
    build(one, 0, "Mine", 35004);
    const Bag first = behind({}, {}, one);
    REQUIRE(first.designs.size() == 5);
    CHECK(first.designs.back().design.name == "Mine");
    // Map two takes no designs, and the game has five of its own there.
    NewMap two;
    for (int i = 0; i < 5; ++i) {
        name(two, i, static_cast<char>('p' + i));
    }
    const Bag second = behind(first, {}, two);
    CHECK(second.designs.size() == 10);
    CHECK(second.designs.back().design.name == "Mine");
    Bring take;
    take.designs = true;
    NewMap three;
    const Bag along = three.bring(second, take);
    CHECK(three.game->players.u8(0, 0x326) == 'M');
    CHECK(std::ranges::count(along.design_results, sim::ShipPass::ready) == 5);
    // Designed anew there, also in the first turn: the last wish counts, and one that came along stays one.
    build(three, 0, "Anew", 35000);
    const Bag third = behind(second, along, three);
    NewMap four;
    (void)four.bring(third, take);
    CHECK(four.game->players.u8(0, 0x326) == 'A');
}

TEST_CASE("campaign fleet: build slots, locked parts and designs the game cannot use", "[save][campaign]") {
    NewMap map;
    auto& g = *map.game;
    const int tech = all_rules().design.shield[1][0];
    REQUIRE(tech > 0);
    g.players.set_mark(sim::research_mark(0, sim::kResearchNoted), 1);
    g.players.set_mark(sim::research_mark(0, tech / 32), 1U << (tech % 32));
    Bag bag{.ships = {{.design = {.name = "Locked", .shield = 1}}, {.design = {.name = "Broken"}}},
            .designs = {{.design = {.name = "Locked", .shield = 1}, .source = 0},
                        {.design = {.name = "Yard"}, .source = 1}}};
    bag.ships[1].design.weapons[0] = {.weapon = 1, .count = 1, .arc = 1, .ammo = 2};
    const auto original = g.players.u8(0, 0x326);
    const auto scratch = g.players.u8(0, 0x326 + 5 * 99);
    sim::FleetShip conflict{.design = {.name = "Damper", .shield = 2}};
    conflict.design.specials[0] = 7;
    // BUILD would not offer these three, but they fly already: an author or a computer empire made them so.
    CHECK(sim::ship_pass(g, all_rules(), 0, conflict) == sim::ShipPass::ready);
    sim::FleetShip transport{.design = {.name = "Ferry"}, .kind = 2};
    constexpr int kTransport = 0xBD;
    g.players.set_mark(sim::research_mark(0, kTransport / 32), 1U << (kTransport % 32));
    CHECK(sim::ship_pass(g, all_rules(), 0, transport) == sim::ShipPass::locked);
    auto rules = std::make_unique<sim::TurnRules>(all_rules());
    rules->design.weapon_flags[1][2] = 0;
    sim::FleetShip modified{.design = {.name = "Modified"}};
    modified.design.weapons.front() = {.weapon = 1, .count = 1, .arc = 1, .mods = 2};
    CHECK(sim::ship_pass(g, *rules, 0, modified) == sim::ShipPass::ready);
    CHECK(sim::ship_pass(g, all_rules(), 0, {.design = {.name = "?"}, .kind = -1}) == sim::ShipPass::unsupported);
    sim::FleetShip veteran{.design = {.name = "Veteran"}, .experience = all_rules().small.crew_xp_cap + 1};
    CHECK(sim::ship_pass(g, all_rules(), 0, veteran) == sim::ShipPass::ready);
    sim::FleetShip titan{.design = {.name = "Large", .hull = 4, .picture = 32}, .source = 0};
    g.players.w8(0, kTech + 0xBA, 0);
    CHECK(sim::ship_pass(g, all_rules(), 0, titan) == sim::ShipPass::ready);
    CHECK(sim::install_design(g, all_rules(), 0, titan) == sim::ShipPass::unknown);
    Bring what;
    what.ships.emplace();
    what.designs = true;
    const auto along = map.bring(bag, what);
    CHECK(along.ship_results == std::vector<sim::ShipPass>{sim::ShipPass::locked, sim::ShipPass::ready});
    CHECK(along.design_results == std::vector<sim::ShipPass>{sim::ShipPass::locked, sim::ShipPass::ready});
    CHECK(g.players.u8(0, 0x326) == original);
    CHECK(g.players.u8(0, 0x326 + 99) == 'Y');
    CHECK(g.players.u8(0, 0x326 + 5 * 99) == scratch);
    const auto later = campaign::bag_after(bag, along, g, 0);
    CHECK(later.designs.front() == bag.designs.front());
    CHECK(std::ranges::none_of(later.designs, [](const auto& d) { return d.source == 5; }));
}

TEST_CASE("campaign bag: mark leaders within both limits, without changing the bag (#2524)", "[save][campaign]") {
    NewMap map;
    const Bag bag{.leaders = {{1, 90}, {2, 90}, {3, 80}, {4, 70}, {5, 60}, {6, 50}, {7, 40}}};
    for (int i = 1; i <= 7; ++i) {
        map.game->leaders.w8(i, kKind, i > 5 ? 1 : 0);
    }
    Bring what = leaders(5);
    what.leaders->choose = campaign::Number{{7, 5, 0}};
    const auto pick = [&](const Bring& bring, Level level = Level::normal) {
        return campaign::leader_choice(*map.game, all_rules(), map.mission, bag, bring, level);
    };
    CHECK_FALSE(pick({}));
    REQUIRE(pick(leaders(std::nullopt)));  // five officers for four places, also without a limit of the author
    CHECK(pick(leaders(std::nullopt))->marked() == std::vector<int>{1, 2, 3, 4, 6, 7});
    CHECK_FALSE(pick(what, Level::hard));
    const auto easy = pick(what, Level::easy);
    REQUIRE(easy);
    CHECK(easy->marked() == std::vector<int>{1, 2, 3, 4, 6, 7});
    auto choice = pick(what);
    REQUIRE(choice);
    CHECK_FALSE(choice->toggle(choice->rows.size()));
    CHECK(choice->places == std::array<int, 2>{4, 4});
    CHECK(choice->marked() == std::vector<int>{1, 2, 3, 4, 6});
    CHECK_FALSE(choice->toggle(6));  // total
    CHECK(choice->toggle(5));
    CHECK_FALSE(choice->toggle(4));  // officers
    CHECK(choice->toggle(0));
    CHECK(choice->toggle(4));
    CHECK(choice->toggle(6));
    CHECK(choice->counts() == std::array<int, 2>{4, 1});
    CHECK(map.serving().empty());
    const auto ids = choice->marked();
    const auto along =
        campaign::bring_along(*map.game, all_rules(), map.mission, map.state, bag, what, Level::normal, map.step, &ids);
    CHECK(map.serving() == std::vector<int>{2, 3, 4, 5, 7});
    CHECK(numbers(along) == map.serving());
    CHECK(campaign::bag_after(bag, along, *map.game, 0).leaders == bag.leaders);
}

TEST_CASE("campaign bag: nobody can be marked where no leader may come (#2524)", "[save][campaign]") {
    NewMap map;
    const Bag bag{.leaders = {{1, 90}}, .ships = {{.design = {.name = "One"}}, {.design = {.name = "Two"}}}};
    Bring take = leaders(0);
    take.ships.emplace().choose = same_number(1);
    auto choice = campaign::leader_choice(*map.game, all_rules(), map.mission, bag, take, Level::normal);
    REQUIRE(choice);
    REQUIRE(choice->rows.front().leader.number == 1);
    CHECK_FALSE(choice->rows.front().available);
    CHECK_FALSE(choice->toggle(0));
}

TEST_CASE("campaign bag: only a real choice opens a page, offers give way (#2524)", "[save][campaign]") {
    NewMap map;
    const Bag bag{.leaders = {{1, 90}, {2, 90}, {3, 80}}};
    map.put(1, kOffered, 1);
    const auto pick = [&](int limit) {
        return campaign::leader_choice(*map.game, all_rules(), map.mission, bag, leaders(limit), Level::normal);
    };
    CHECK_FALSE(pick(3));
    REQUIRE(pick(1));
    CHECK(pick(1)->marked() == std::vector<int>{1});
    map.put(1, 0, 1);
    auto choice = pick(1);
    REQUIRE(choice);
    CHECK(choice->marked() == std::vector<int>{2});
    REQUIRE(choice->toggle(1));
    CHECK_FALSE(choice->toggle(0));
    CHECK(choice->marked().empty());
}

TEST_CASE("campaign bag: no question if everyone who can come fits (#2524)", "[save][campaign]") {
    NewMap map;
    auto& game = *map.game;
    const Bag bag{.leaders = {{1, 90}, {2, 80}}};
    game.leaders.w8(1, kKind, 0);
    game.leaders.w8(2, kKind, 1);
    SECTION("one is reserved") {
        sim::reserve_map_leaders(game, {1});
    }
    SECTION("no room for officers") {
        for (int id = 3; id <= 6; ++id) {
            game.leaders.w8(id, kKind, 0);
            map.put(id, 0, 0);
        }
    }
    CHECK_FALSE(campaign::leader_choice(game, all_rules(), map.mission, bag, leaders(2), Level::normal));
    CHECK(numbers(map.bring(bag, leaders(2))) == std::vector<int>{2});
}

TEST_CASE("campaign bag: leaders come along with their experience, the most experienced first (#2488)",
          "[save][campaign][bag]") {
    const Bag bag{.leaders = {{3, 10}, {7, 400}, {9, 400}, {12, 90}}};
    struct Case {
        std::optional<std::int64_t> choose;
        std::vector<int> come;
    };
    for (const Case& c : {Case{0, {}}, Case{1, {7}}, Case{2, {7, 9}}, Case{3, {7, 9, 12}}, Case{4, {3, 7, 9, 12}},
                          Case{5, {3, 7, 9, 12}}, Case{std::nullopt, {3, 7, 9, 12}}}) {
        CAPTURE(c.choose.value_or(-1));
        NewMap map;
        const Bag along = map.bring(bag, leaders(c.choose));
        CHECK(numbers(along) == c.come);
        CHECK(map.serving() == c.come);
        for (const campaign::BagLeader& l : along.leaders) {
            CHECK(map.game->leaders.u16(l.number, kExperience) == l.experience);
        }
        // Who was left behind is still in the bag at the end, who came along as he is then; each once.
        for (const int l : c.come) {
            map.game->leaders.w16(l, kExperience, 500);
        }
        const Bag after = campaign::bag_after(bag, along, *map.game, 0);
        CHECK(numbers(after) == numbers(bag));
        for (const campaign::BagLeader& l : after.leaders) {
            const bool came = std::ranges::find(c.come, l.number) != c.come.end();
            const auto before = std::ranges::find(bag.leaders, l.number, &campaign::BagLeader::number);
            CHECK(l.experience == (came ? 500 : before->experience));
        }
    }
    // Above what a leader can have: only a made-up file says so.
    NewMap map;
    CHECK(numbers(map.bring({.leaders = {{5, 30'000}}}, leaders(1))) == std::vector<int>{5});
    CHECK(map.game->leaders.u16(5, kExperience) == all_rules().leaders.max_experience);
}

TEST_CASE("campaign: in 300 turns nobody meets a leader the story reserves (#2543)", "[save][campaign]") {
    // On in the Remake by default: without them a lucky event can stop a long game (campaign_research_test.cpp).
    auto rules = std::make_unique<sim::TurnRules>(all_rules());
    rules->events.fix_no_research_field = true;
    rules->research.fix_chain_self_loop = true;
    // Who was offered to somebody, served, waited at a star or died, in the whole game.
    const auto met = [&rules](std::uint32_t seed, const std::vector<int>& reserved) {
        NewMap map;
        auto& game = *map.game;
        game.colony_ship_name = "Settler";
        game.transport_name = "Troops";
        game.rng.set_seed(seed);
        sim::reserve_map_leaders(game, reserved);
        std::vector<bool> out(static_cast<std::size_t>(game.leaders.count()));
        for (int turn = 0; turn < 300; ++turn) {
            const auto report = sim::run_turn(game, *rules);
            INFO("turn " << turn << ": " << report.error);
            REQUIRE(report.ok);
            game.effects.clear();
            game.notes.clear();
            for (int l = 0; l < game.leaders.count(); ++l) {
                if (game.leaders.u8(l, kStatus) != kFree || game.leaders.i8(l, kEmployer) != -1) {
                    out[static_cast<std::size_t>(l)] = true;
                }
            }
        }
        return out;
    };
    for (const std::uint32_t seed : {11U, 12U}) {
        CAPTURE(seed);
        const auto free = met(seed, {});
        std::vector<int> story;  // every second one of those who turn up when nobody keeps them out
        bool take = true;
        for (std::size_t l = 0; l < free.size(); ++l) {
            if (free[l] && std::exchange(take, !take)) {
                story.push_back(static_cast<int>(l));
            }
        }
        REQUIRE(story.size() >= 3);
        const auto held = met(seed, story);
        for (const int l : story) {
            CAPTURE(l);
            CHECK_FALSE(held[static_cast<std::size_t>(l)]);
        }
        CHECK(std::ranges::count(held, true) >= 3);  // the others still come
    }
}

TEST_CASE("campaign: a reservation removes offers and finds before choosing leaders (#2543)", "[save][campaign]") {
    NewMap map;
    auto& game = *map.game;
    map.put(1, kOffered, 1);
    map.put(2, kFree, 2);
    game.players.w8(2, kPendingOffer, 2);
    map.put(3, kWaitsAtStar, -1);
    game.leaders.w16(3, kAssigned, 5);
    game.stars.w8(5, kStarSpecial, 8);
    sim::reserve_map_leaders(game, {1, 2, 3});
    for (const int id : {1, 2, 3}) {
        CHECK(sim::leader_reserved(game.players, id));
        CHECK(game.leaders.u8(id, kStatus) == kFree);
        CHECK(game.leaders.i8(id, kEmployer) == -1);
        CHECK(game.leaders.i16(id, kAssigned) == -1);
    }
    CHECK(game.players.i8(2, kPendingOffer) == -1);
    CHECK(game.stars.u8(5, kStarSpecial) == 0);
    const Bag bag{.leaders = {{1, 900}, {4, 90}, {5, 80}}};
    auto pick = campaign::leader_choice(game, all_rules(), map.mission, bag, leaders(1), Level::normal);
    REQUIRE(pick);
    CHECK_FALSE(pick->rows[0].available);
    CHECK(pick->marked() == std::vector<int>{4});
    REQUIRE(pick->toggle(1));
    CHECK_FALSE(pick->toggle(0));
    const Bag along = map.bring(bag, leaders(1));
    CHECK(numbers(along) == std::vector<int>{4});
    CHECK(numbers(campaign::bag_after(bag, along, game, 0)) == std::vector<int>{1, 4, 5});
}

TEST_CASE("campaign: a gift needs room, never takes an employed leader and costs nothing (#2543)", "[save][campaign]") {
    NewMap map;
    auto& game = *map.game;
    const auto order = [&](sim::CampaignOrderKind kind, int who) {
        return sim::carry_out_order(game, map.mission, map.state, {.kind = kind, .who = who, .number = 5, .hold = true},
                                    map.step, &all_rules());
    };
    for (int id = 1; id <= 5; ++id) {
        game.leaders.w8(id, kKind, 0);
        if (id < 5) {
            map.put(id, 0, 0);
        }
    }
    REQUIRE(order(sim::CampaignOrderKind::lock_leader, -1).empty());
    const auto money = map.money();
    CHECK_FALSE(order(sim::CampaignOrderKind::give_leader, 0).empty());
    CHECK(sim::leader_reserved(game.players, 5));
    map.put(4, kFree, -1);
    REQUIRE(order(sim::CampaignOrderKind::give_leader, 0).empty());
    CHECK_FALSE(sim::leader_reserved(game.players, 5));
    CHECK(map.money() == money);
    CHECK_FALSE(order(sim::CampaignOrderKind::give_leader, 1).empty());
    CHECK_FALSE(order(sim::CampaignOrderKind::lock_leader, -1).empty());
    CHECK(map.serving() == std::vector<int>{1, 2, 3, 5});
}

TEST_CASE("campaign: a gift withdraws only an offer that no longer fits (#2543)", "[save][campaign]") {
    for (const int empire : {0, 1}) {
        for (const int kind : {0, 1}) {
            CAPTURE(empire, kind);
            NewMap map;
            auto& game = *map.game;
            for (int id = 1; id <= 4; ++id) {
                game.leaders.w8(id, kKind, 0);
                if (id < 4) {
                    map.put(id, 0, empire);
                }
            }
            map.put(5, kFree, empire);
            game.leaders.w8(5, kKind, kind);
            game.leaders.w16(5, kExperience, 90);
            game.players.w8(empire, kPendingOffer, 5);
            game.players.w32(empire, kTreasury, 10000);
            REQUIRE(sim::carry_out_order(game, map.mission, map.state,
                                         {.kind = sim::CampaignOrderKind::give_leader, .who = empire, .number = 4},
                                         map.step, &all_rules())
                        .empty());
            CHECK(map.serving(empire) == std::vector<int>{1, 2, 3, 4});
            CHECK(game.players.i8(empire, kPendingOffer) == (kind == 0 ? -1 : 5));
            CHECK(game.leaders.i8(5, kEmployer) == (kind == 0 ? -1 : empire));
            CHECK(game.leaders.u16(5, kExperience) == 90);
            if (kind == 0) {
                const auto player = static_cast<sim::PlayerId>(empire);
                CHECK_FALSE(sim::answer_leader_offer(game, all_rules(), player, true).ok());
                CHECK(game.players.u32(empire, kTreasury) == 10000);
            }
        }
    }
}

TEST_CASE("campaign bag: no leader is there twice, wherever the new map would have offered him (#2488)",
          "[save][campaign][bag]") {
    const Bag bag{.leaders = {{4, 77}}};
    const auto alone = [](const NewMap& map) {
        CHECK(map.serving() == std::vector<int>{4});
        CHECK(map.game->leaders.u8(4, kStatus) == 0);
        CHECK(map.game->leaders.i16(4, kAssigned) == -1);
        for (int p = 0; p < map.game->num_players; ++p) {
            CHECK(map.game->players.i8(p, kPendingOffer) != 4);
            CHECK((p == 0 || map.serving(p).empty()));
        }
    };
    for (const int empire : {0, 1, 2}) {  // in the list of an empire, or on his way there
        CAPTURE(empire);
        NewMap offered, on_his_way;
        offered.put(4, kOffered, empire);
        on_his_way.put(4, kFree, empire);
        on_his_way.game->players.w8(empire, kPendingOffer, 4);
        for (NewMap* map : {&offered, &on_his_way}) {
            CHECK(numbers(map->bring(bag, leaders(1))) == std::vector<int>{4});
            alone(*map);
        }
    }
    for (const int kind : {0, 1}) {  // as the find at a star
        CAPTURE(kind);
        NewMap map;
        constexpr int kStar = 5;
        map.put(4, kWaitsAtStar, 0xFF);
        map.game->leaders.w8(4, kKind, kind);
        map.game->leaders.w16(4, kAssigned, kStar);
        map.game->stars.w8(kStar, kStarSpecial, 8);
        CHECK(numbers(map.bring(bag, leaders(1))) == std::vector<int>{4});
        alone(map);
        CHECK(map.game->stars.u8(kStar, kStarSpecial) == 0);  // and nobody looks for him there
    }
    // Whom another empire has already does not come, and is not lost.
    NewMap taken;
    taken.put(4, 0, 1);
    const Bag along = taken.bring(bag, leaders(1));
    CHECK(along.empty());
    CHECK(taken.serving(1) == std::vector<int>{4});
    CHECK_FALSE(taken.step.game_changed);
    CHECK(numbers(campaign::bag_after(bag, along, *taken.game, 0)) == std::vector<int>{4});
}

TEST_CASE("campaign bag: only as many leaders come as there are places, offers make room (#2488)",
          "[save][campaign][bag]") {
    const int places = all_rules().leaders.max_per_kind;
    REQUIRE(places == 4);
    const Bag bag{.leaders = {{1, 600}, {2, 500}, {3, 400}, {4, 300}, {5, 200}, {6, 100}}};
    NewMap map;
    map.game->leaders.w8(6, kKind, 1);  // the only one of his kind
    for (const int waiting : {20, 21, 22}) {
        map.put(waiting, kOffered, 0);
    }
    const Bag along = map.bring(bag, leaders(std::nullopt));
    CHECK(numbers(along) == std::vector<int>{1, 2, 3, 4, 6});
    CHECK(map.serving() == std::vector<int>{1, 2, 3, 4, 6});
    for (const int waiting : {20, 21, 22}) {  // nobody pays for one who has no place
        CHECK(map.game->leaders.u8(waiting, kStatus) == kFree);
        CHECK(map.game->leaders.i8(waiting, kEmployer) == -1);
    }
    CHECK(numbers(campaign::bag_after(bag, along, *map.game, 0)) == std::vector<int>{1, 2, 3, 4, 5, 6});
    CHECK(sim::run_turn(*map.game, all_rules()).ok);
}

TEST_CASE("campaign bag: who dies or is let go is gone, who is hired anew keeps the higher experience (#2488)",
          "[save][campaign][bag]") {
    const Bag bag{.leaders = {{1, 600}, {2, 500}, {3, 400}, {8, 90}}};
    NewMap map;
    const Bag along = map.bring(bag, leaders(3));
    REQUIRE(numbers(along) == std::vector<int>{1, 2, 3});
    map.put(1, kDead, 0);
    map.put(2, kFree, -1);  // let go
    map.put(8, 0, 0);       // stayed behind, and serves again
    map.game->leaders.w16(8, kExperience, 5);
    map.put(9, 1, 0);   // hired on this map
    map.put(10, 0, 1);  // somebody else's
    map.put(11, kOffered, 0);
    CHECK(campaign::bag_after(bag, along, *map.game, 0).leaders ==
          std::vector<campaign::BagLeader>{{3, 400}, {8, 90}, {9, 0}});
    map.game->leaders.w16(8, kExperience, 95);  // he has learned more here
    CHECK(campaign::bag_after(bag, along, *map.game, 0).leaders ==
          std::vector<campaign::BagLeader>{{3, 400}, {8, 95}, {9, 0}});
}

TEST_CASE("campaign bag: who stayed behind, was hired anew and let go does not come any more (#2488)",
          "[save][campaign][bag]") {
    const Bag bag{.leaders = {{1, 600}, {8, 900}, {40, 700}}};
    const auto dismiss = [](NewMap& map, int leader) {
        const auto done = sim::run_leader_steps(
            *map.game, all_rules(), sim::PlayerId{0},
            {{.action = sim::LeaderAction::dismiss, .leader = static_cast<std::uint8_t>(leader)}}, true);
        INFO(done.message);
        REQUIRE(done.ok());
        REQUIRE(map.game->leaders.u8(leader, kStatus) == kFree);
    };
    NewMap map;
    const Bag along = map.bring(bag, leaders(1));
    REQUIRE(numbers(along) == std::vector<int>{8});
    campaign::watch_leaders(*map.game, 0, bag, along);
    CHECK(campaign::bag_after(bag, along, *map.game, 0).leaders.size() == 3);  // nobody has left
    map.put(40, 0, 0);
    dismiss(map, 40);
    CHECK(numbers(campaign::bag_after(bag, along, *map.game, 0)) == std::vector<int>{1, 8});
    map.put(40, 0, 0);  // and hired once more: as he is then
    map.game->leaders.w16(40, kExperience, 7);
    CHECK(campaign::bag_after(bag, along, *map.game, 0).leaders ==
          std::vector<campaign::BagLeader>{{1, 600}, {8, 900}, {40, 7}});
    map.put(1, kOffered, 0);  // a refused offer is no dismissal: he has not served
    dismiss(map, 1);
    CHECK(numbers(campaign::bag_after(bag, along, *map.game, 0)) == std::vector<int>{1, 8, 40});
    map.put(2, 0, 1);  // somebody else's
    sim::note_let_go(map.game->players, 1, 2);
    CHECK_FALSE(sim::was_let_go(map.game->players, 2));

    // In a save, and with nobody waiting there is nothing to note.
    const campaign::MapMarks marks{.ships = {}, .players = map.game->players.marks()};
    const auto lines = campaign::mark_lines(marks);
    CHECK(lines.size() == 2);
    const auto back = campaign::parse_marks(lines, 0);
    REQUIRE(back.has_value());
    CHECK(back->players == marks.players);
    REQUIRE(campaign::parse_mission(lines).has_value());
    for (const std::string bad : {"service 1 0 1", "service 0 4 1", "service 0 3 17", "service 0 0 0", "service 0 0"}) {
        INFO(bad);
        CHECK_FALSE(campaign::parse_marks(std::vector<std::string>{bad}, 0).has_value());
    }
    NewMap plain;
    const Bag all = plain.bring(bag, leaders({}));
    campaign::watch_leaders(*plain.game, 0, bag, all);
    dismiss(plain, 40);
    CHECK(plain.game->players.marks().empty());
    CHECK(numbers(campaign::bag_after(bag, all, *plain.game, 0)) == std::vector<int>{1, 8});
}

TEST_CASE("campaign bag: the two heroes whose skills every game draws keep theirs (#2488)", "[save][campaign][bag]") {
    constexpr int kGeneral = 0x26, kSpecial = 0x2A, kValue = 0x32;
    const std::array<std::uint32_t, 2> known = sim::leader_skill_bits(all_rules().leaders);
    for (const int hero : sim::kLeadersWithDrawnSkills) {
        CAPTURE(hero);
        NewMap one;
        one.put(hero, 0, 0);
        one.game->leaders.w16(hero, kExperience, 300);
        const std::array<std::uint32_t, 2> had{one.game->leaders.u32(hero, kGeneral),
                                               one.game->leaders.u32(hero, kSpecial)};
        const int value = one.game->leaders.u16(hero, kValue);
        CHECK(value == sim::leader_hire_value(one.game->leaders, hero, all_rules().leaders, all_rules().research));
        const Bag bag{.leaders = campaign::bag_after({}, {}, *one.game, 0).leaders};
        REQUIRE(bag.leaders == std::vector<campaign::BagLeader>{{hero, 300, had}});

        // Through a save, into a game that has drawn others.
        const auto lines = campaign::bag_lines(campaign::kBagWord, bag);
        REQUIRE(lines.size() == 1);
        Bag read;
        REQUIRE(campaign::read_bag_line(lines[0], read));
        CHECK(read == bag);
        NewMap two;
        const std::uint32_t others = known[0] & ~had[0];
        two.game->leaders.w32(hero, kGeneral, others);
        two.game->leaders.w32(hero, kSpecial, 0);
        two.game->leaders.w16(hero, kValue, 1);
        const Bag along = two.bring(read, leaders({}));
        CHECK(along.leaders == bag.leaders);
        CHECK(two.game->leaders.u32(hero, kGeneral) == had[0]);
        CHECK(two.game->leaders.u32(hero, kSpecial) == had[1]);
        CHECK(two.game->leaders.u16(hero, kValue) == value);
        // Bits that no skill has never get into a game.
        NewMap three;
        (void)three.bring({.leaders = {{hero, 5, {0xFFFF'FFFFU, 0xFFFF'FFFFU}}}}, leaders({}));
        CHECK(three.game->leaders.u32(hero, kGeneral) == known[0]);
        CHECK(three.game->leaders.u32(hero, kSpecial) == known[1]);
        // A line without them is one of a leader whose skills the new game says.
        Bag bare;
        CHECK(campaign::read_bag_line(std::format("bag leader {} 300", hero), bare));
        for (const std::string bad : {"5", "0 0", "4294967296 1", "1 2 3", "-1 2", "1 "}) {
            INFO(bad);
            Bag none;
            CHECK_FALSE(campaign::read_bag_line(std::format("bag leader {} 300 {}", hero, bad), none));
        }
    }
    Bag none;
    CHECK_FALSE(campaign::read_bag_line("bag leader 12 300 1 1", none));  // everybody else has the same in each game
}

TEST_CASE("campaign bag: what the new map leaves out of the game waits in the bag (#2488)", "[save][campaign][bag]") {
    constexpr int kInvaderApp = 0x34;
    const auto& research = all_rules().research;
    int battle = 0;  // a technology for battles by hand
    for (int t = 1; t < sim::kResearchApps && battle == 0; ++t) {
        const bool level = research.app_field[static_cast<std::size_t>(t)] >= sim::kFirstRepeatField;
        const bool here = campaign::technology_cost(research, t).has_value() && !level && !NewMap{}.knows(t);
        battle = here && research.app_flag[static_cast<std::size_t>(t)] == 0 && t != kInvaderApp ? t : 0;
    }
    REQUIRE(battle != 0);
    const Bag bag{.technologies = {std::min(battle, kInvaderApp), std::max(battle, kInvaderApp)}};
    for (const bool open : {true, false}) {
        CAPTURE(open, battle);
        NewMap map;
        map.game->options.invader_attacks = open ? 1 : 0;
        map.game->options.tactical_combat_off = open ? 0 : 1;
        const Bag along = map.bring(bag, technologies({}));
        CHECK(along.technologies == (open ? bag.technologies : std::vector<int>{}));
        CHECK(map.knows(kInvaderApp) == open);
        CHECK(map.knows(battle) == open);
        CHECK(campaign::bag_after(bag, along, *map.game, 0).technologies.size() >= bag.technologies.size());
    }
}

TEST_CASE("campaign bag: a new tactical technology keeps a field open at either price", "[save][campaign][bag]") {
    constexpr int kBranchField = 4;
    auto rules = std::make_unique<sim::TurnRules>(all_rules());
    rules->research.repeat_each_tech = true;
    for (const bool random : {false, true}) {
        NewMap first(false, random);
        REQUIRE((first.game->players.u8(0, 0x8B4) != 0) == random);
        REQUIRE(first.field(kBranchField) == 2);
        REQUIRE(first.game->players.u8(0, kTech + 56) == 0);
        for (const int t : {13, 66}) {
            REQUIRE(sim::carry_out_order(*first.game, first.mission, first.state,
                                         {.kind = sim::CampaignOrderKind::give_technology, .who = 0, .number = t},
                                         first.step, rules.get())
                        .empty());
        }
        REQUIRE(first.field(kBranchField) == 3);
        const auto earned = campaign::bag_after({}, {}, *first.game, 0);
        Bag saved;
        for (const auto& line : campaign::bag_lines(campaign::kBagWord, earned)) {
            REQUIRE(campaign::read_bag_line(line, saved));
        }
        REQUIRE(saved == earned);
        REQUIRE(std::ranges::binary_search(saved.fields, kBranchField));
        for (const bool half : {false, true}) {
            rules->research.half_further = half;
            for (const bool progress : {false, true}) {
                CAPTURE(random, half, progress);
                NewMap next(true, random);
                REQUIRE(next.field(kBranchField) == 2);
                if (random) {  // A draw that hides the new technology.
                    for (const int t : {13, 56, 66}) {
                        next.game->players.w8(0, kTech + t, t == 13 ? 1 : 0);
                    }
                }
                Bring what = technologies({});
                what.technologies->progress = progress;
                const Bag along = campaign::bring_along(*next.game, *rules, next.mission, next.state, saved, what,
                                                        Level::normal, next.step);
                CHECK_FALSE(std::ranges::binary_search(along.fields, kBranchField));
                CHECK(next.knows(13));
                CHECK(next.knows(66));
                CHECK(next.field(kBranchField) == 2);
                CHECK(next.game->players.u8(0, kTech + 56) == 1);
                CHECK(sim::apply_command(*next.game, *rules, {.player = 0, .order = sim::ChooseResearch{4, 56}}).ok());
            }
        }
    }
}

TEST_CASE("campaign bag: who gets all of a field can still research what the map before did not have (#2488)",
          "[save][campaign][bag]") {
    constexpr int kGetsAll = 0x8B5;
    const auto& research = all_rules().research;
    // The first field of a branch that is open on a new map and has several technologies.
    const NewMap look;
    int field = 0;
    std::vector<int> all;
    for (int f = 1; f < sim::kFirstRepeatField && field == 0; ++f) {
        all.clear();
        for (const int t : research.field_apps[static_cast<std::size_t>(f)]) {
            if (t > 0 && look.game->players.u8(0, kTech + t) == 1) {
                all.push_back(t);
            }
        }
        field = look.field(f) == 2 && all.size() > 1 ? f : 0;
    }
    REQUIRE(field != 0);
    std::ranges::sort(all);
    const std::vector<int> without{all.begin(), all.end() - 1};
    for (const bool gets_all : {true, false}) {
        for (const bool whole : {true, false}) {
            CAPTURE(field, gets_all, whole);
            NewMap map;
            map.game->players.w8(0, kGetsAll, gets_all ? 1 : 0);
            const Bag bag{.technologies = whole ? all : without, .fields = {field}};
            const Bag along = map.bring(bag, technologies({}));
            CHECK(along.technologies == bag.technologies);
            const bool finished = whole || !gets_all;
            CHECK(map.field(field) == (finished ? 3 : 2));
            // Only the one that did not come is left to research.
            CHECK((map.game->players.u8(0, kTech + all.back()) == 1) == !whole);
            CHECK(along.fields == (finished ? std::vector<int>{field} : std::vector<int>{}));
        }
    }
}

TEST_CASE("campaign fleet: a ship that came along keeps its better drive, a weaker one is improved (#2885)",
          "[save][campaign]") {
    constexpr int kDrive = 0x13, kSpeed = 0x60;
    for (const bool group : {false, true}) {
        CAPTURE(group);
        NewMap map;
        auto& g = *map.game;
        map.mission.groups = 1;
        map.mission.arrival_group = group ? 0 : -1;
        map.state.groups = {0};
        map.mission.designs.push_back({.name = "Gift", .hull = 1, .drive = 6});
        Bring take;
        take.ships.emplace();
        const Bag bag{.ships = {{.design = {.name = "Fast", .hull = 1, .picture = 8}, .drive = 6, .armour = 1},
                                {.design = {.name = "Slow", .hull = 1, .picture = 8}, .drive = 1, .armour = 1}}};
        REQUIRE(map.bring(bag, take).ships.size() == 2);
        // A present of the author on this map, without a group: as before it gets what the empire knows.
        REQUIRE(sim::apply_campaign_order(g, map.mission, map.state,
                                          {.kind = sim::CampaignOrderKind::create_ships,
                                           .who = 0,
                                           .star = g.planets.u8(g.players.u16(0, 0x29), 2),
                                           .index = -1,
                                           .number = 0,
                                           .amount = 1},
                                          nullptr, &all_rules())
                    .empty());
        const auto slot = [&g](const std::string& name) {
            for (int i = 0; i < g.num_ships; ++i) {
                if (sim::fleet_record(g.ships, i).design.name == name) {
                    return i;
                }
            }
            FAIL("no ship " << name);
        };
        const int fast = slot("Fast"), slow = slot("Slow"), gift = slot("Gift");
        const int speed = g.ships.u8(fast, kSpeed);
        // The empire learns the second drive meanwhile.
        g.players.w8(0, kTech + all_rules().design.drive[1][0], 3);
        g.players.w8(0, kTech + all_rules().design.drive[2][0], 3);
        for (int turn = 0; turn < 3; ++turn) {
            const auto report = sim::run_turn(g, all_rules(), {});
            INFO(report.error);
            REQUIRE(report.ok);
        }
        CHECK(g.ships.u8(fast, kDrive) == 6);
        CHECK(g.ships.u8(fast, kSpeed) == speed);
        CHECK(g.ships.u8(slow, kDrive) == 2);
        CHECK(g.ships.u8(gift, kDrive) == 2);
        // So it goes on to the map after this one.
        const Bag after = campaign::bag_after(bag, {}, g, 0, true, false);
        const auto next =
            std::ranges::find(after.ships, std::string{"Fast"}, [](const sim::FleetShip& s) { return s.design.name; });
        REQUIRE(next != after.ships.end());
        CHECK(next->drive == 6);
        // Another ship in the slot did not come along.
        g.ships.w8(fast, 0x64, 5);
        sim::tidy_ship_marks(g);
        CHECK_FALSE(sim::ship_brought(g.ships, fast));
    }
}

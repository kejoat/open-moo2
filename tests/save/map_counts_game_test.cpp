// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The counts of a campaign map (#1814) in whole turns: a battle counts the same whoever fights it and however, every
// way to lose a ship or a colony is counted as the page for authors says, and in long games a second count, made from
// the tables before and after each step, comes to the same numbers. Made-up names, no player data.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../new_game_input.hpp"
#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/save/new_game_state.hpp"
#include "openmoo2/save/turn_state.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/economy.hpp"
#include "openmoo2/sim/empire_record.hpp"
#include "openmoo2/sim/map_counts.hpp"
#include "openmoo2/sim/mission.hpp"
#include "openmoo2/sim/tactical_campaign.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
using Order = sim::CampaignOrderKind;
using sim::CampaignOrder;
using Count = sim::MapCountKind;
using Kind = sim::ConditionKind;

namespace {

constexpr int kEliminated = 0x24, kControl = 0x28, kHuman = 100, kSpies = 0xE57, kTechnology = 0x117;
constexpr int kOwner = 0x63, kMode = 0x64, kStar = 0x65, kShipKind = 0x11, kFree = 5, kLost = 8;
constexpr int kBuildings = 0x136, kOutpost = 6, kPeople = 0x0A;
constexpr std::array<int, 7> kDefences{40, 8, 41, 47, 26, 27, 42};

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

// A new game; the human is empire 0. Its map counts.
std::unique_ptr<sim::TurnState> new_game(std::uint32_t seed, std::uint8_t players, std::uint8_t difficulty,
                                         bool tactical, std::uint8_t size = 0) {
    sim::NewGameSettings s;
    s.players = players;
    s.galaxy_size = size;
    s.tech_level = 1;
    s.difficulty = difficulty;
    s.tactical_combat = tactical;
    auto built = save::build_new_game_save(test::make_input(s, seed, test::plain_picks()), "counts");
    REQUIRE(built.has_value());
    auto state = save::to_turn_state(*built, "counts");
    REQUIRE(state.has_value());
    state->hull_names = {"H0", "H1", "H2", "H3", "H4", "H5"};
    state->colony_ship_name = "Settler";
    state->transport_name = "Troops";
    state->counts_for_campaign = true;
    return std::make_unique<sim::TurnState>(std::move(*state));
}

int home_colony(const sim::TurnState& s, int empire) {
    for (int c = 0; c < s.num_colonies; ++c) {
        if (s.colonies.i8(c, 0) == empire) {
            return c;
        }
    }
    FAIL("empire " << empire << " has no colony");
}
int star_of(const sim::TurnState& s, int colony) {
    return s.planets.u8(s.colonies.i16(colony, 2), 2);
}

// A star with neither ships nor colonies.
int empty_star(const sim::TurnState& s) {
    for (int k = 0; k < s.num_stars; ++k) {
        bool empty = s.stars.mask(k, 0x38) == 0;
        for (int i = 0; i < s.num_ships; ++i) {
            empty = empty && !(s.ships.u8(i, kMode) == 0 && s.ships.i16(i, kStar) == k);
        }
        if (empty) {
            return k;
        }
    }
    FAIL("no empty star");
}

// Designs: 0 the player's good warship, 1 a tiny scout, 2 a small ship with one weak beam, 3 a colony ship.
sim::Mission map_with_ships() {
    sim::Mission m;
    m.groups = 2;
    m.designs.resize(4);
    m.designs[0].hull = 5;
    m.designs[0].drive = 6;
    m.designs[0].armour = 6;
    m.designs[0].shield = 5;
    m.designs[0].computer = 5;
    m.designs[0].weapons[0] = {.weapon = 11, .count = 50, .arc = 16};
    m.designs[1].hull = 0;
    m.designs[2].hull = 0;
    m.designs[2].weapons[0] = {.weapon = 3, .count = 1, .arc = 1};
    m.designs[3].kind = sim::CampaignDesign::Kind::colony_ship;
    return m;
}

CampaignOrder ships(int who, int star, int design, int group, bool hold) {
    return {.kind = Order::create_ships,
            .who = who,
            .star = star,
            .index = group,
            .number = design,
            .amount = 1,
            .hold = hold};
}

std::vector<int> group_of(const sim::TurnState& s, int group) {
    std::vector<int> out;
    for (int i = 0; i < s.num_ships; ++i) {
        if (sim::ship_group(s.ships, i) == group) {
            out.push_back(i);
        }
    }
    return out;
}

// Two fleets at an empty star, at war: one good ship of the player, and a scout, a weak ship and a colony ship.
struct Fight {
    std::unique_ptr<sim::TurnState> game;
    int star = -1;
    sim::TurnHooks hooks{};

    Fight(std::uint32_t seed, bool tactical, bool hold) : game(new_game(seed, 2, 0, tactical)) {
        const sim::Mission m = map_with_ships();
        sim::MissionState state = sim::start_mission(m, {});
        star = empty_star(*game);
        for (const CampaignOrder& o :
             {CampaignOrder{.kind = Order::declare_war, .who = 0, .whom = 1}, ships(1, star, 1, 0, hold),
              ships(1, star, 2, 0, hold), ships(1, star, 3, 0, hold), ships(0, star, 0, 1, false)}) {
            const std::string why = sim::apply_campaign_order(*game, m, state, o, nullptr, &all_rules());
            INFO(why);
            REQUIRE(why.empty());
        }
        hooks.battle_target = [](sim::TurnState&, sim::EconomyState&, int, int) { return std::pair{1, -1}; };
        hooks.replace[sim::kStepAiFleetPass] = [](sim::TurnState&) {};  // they stay where they are
        hooks.replace[sim::kStepAiColonisePass] = [](sim::TurnState&) {};
        hooks.replace[sim::kStepSupplyRecallPass] = [](sim::TurnState&) {};
    }
    sim::MapCounts turn() {
        const sim::TurnReport report = sim::run_turn(*game, all_rules(), hooks);
        INFO(report.error);
        REQUIRE(report.ok);
        sim::MapCounts out;
        sim::count_turn(*game, out);
        game->effects.clear();
        return out;
    }
};

std::int64_t fought(const sim::MapCounts& t, int who, int star = -1) {
    return t.sum(Count::battle_won, who, -1, star) + t.sum(Count::battle_won, -1, who, star) +
           t.sum(Count::battle_drawn, who, -1, star) + t.sum(Count::battle_drawn, -1, who, star);
}

void remove(sim::EconomyState& tables, int ship) {
    tables.ships.w8(ship, kMode, kFree);
    tables.ships.w16(ship, kStar, 0xFFFF);
}

}  // namespace

TEST_CASE("map counts: a battle counts the same by hand, by the computer and broken off (#1814)",
          "[save][campaign][counts]") {
    enum class Way { computed, by_auto, by_hand, broken_off };
    for (const Way way : {Way::computed, Way::by_auto, Way::by_hand, Way::broken_off}) {
        for (const bool hold : {true, false}) {
            int gone = 0, stayed = 0, broken = 0;
            for (std::uint32_t n = 0; n < 12; ++n) {
                INFO("way " << static_cast<int>(way) << " hold " << hold << " game " << n);
                Fight f{50U + n * 104729U, way != Way::computed, hold};
                sim::TurnState& s = *f.game;
                // The hooks for the message log (#2633): one line after a battle on a screen, one after a battle that
                // the program had to take over, and none where another window tells it.
                int told = 0, taken_over = 0;
                f.hooks.tactical_report = [&told, &f](sim::EconomyState&, const sim::CombatState&, int star, int,
                                                      int unseen, bool was_fought) {
                    ++told;
                    CHECK(was_fought);
                    CHECK(star == f.star);
                    CHECK(unseen == 0);
                };
                f.hooks.fallback_report = [&taken_over, &f](sim::EconomyState&, const sim::CombatSummary& summary) {
                    ++taken_over;
                    CHECK(summary.star == f.star);
                };
                if (way == Way::by_hand) {  // a screen that plays the rounds itself
                    f.hooks.tactical_play = [](sim::TurnState& ts, sim::TacticalSetup& setup) -> std::optional<int> {
                        sim::TacticalBattle battle(setup.state, all_rules().combat, all_rules().tactical,
                                                   ts.effect_pictures, ts.tactical_options);
                        battle.on_colony_hits(setup.colony_hits);
                        return battle.play(1000).result;
                    };
                } else if (way == Way::broken_off) {  // the window is closed in the middle of it
                    f.hooks.tactical_play = [&broken](sim::TurnState&, sim::TacticalSetup&) -> std::optional<int> {
                        ++broken;
                        return std::nullopt;
                    };
                }
                REQUIRE(group_of(s, 0).size() == 3);
                const sim::MapCounts t = f.turn();
                const auto left = static_cast<std::int64_t>(group_of(s, 0).size());
                CHECK(told == (way == Way::by_hand ? 1 : 0));
                CHECK(taken_over == (way == Way::broken_off ? 1 : 0));
                CHECK(fought(t, 0) == 1);
                CHECK(fought(t, 0, f.star) == 1);
                CHECK(fought(t, 1) == 1);
                CHECK(t.sum(Count::battle_won, 0, 1, f.star) == 1);
                CHECK(t.sum(Count::ship_lost, 1, 0) == 3 - left);
                CHECK(t.sum(Count::ship_lost, 1, -1) == 3 - left);
                CHECK(t.sum(Count::ship_lost, 0, -1) == 0);
                CHECK(group_of(s, 1).size() == 1);
                gone += static_cast<int>(3 - left);
                stayed += static_cast<int>(left);
            }
            CHECK(gone > 0);
            CHECK((broken > 0) == (way == Way::broken_off));
            WARN("way " << static_cast<int>(way) << (hold ? ", held" : ", free") << ": " << gone
                        << " of 36 ships lost, " << stayed << " got away");
        }
    }
}

TEST_CASE("map counts: a fleet that the mines destroy is reported although no battle opens (#2892)",
          "[save][campaign][counts]") {
    constexpr int kHull = 0x10, kShield = 0x12, kArmour = 0x16, kMines = 0x3F;
    for (const bool all : {true, false}) {
        CAPTURE(all);
        Fight f{77, true, false};
        sim::TurnState& s = *f.game;
        const int mine = group_of(s, 1).front();
        s.ships.w8(mine, kHull, 0);
        s.ships.w8(mine, kShield, 0);
        s.ships.w8(mine, kArmour, 1);
        s.stars.w8(f.star, kMines, all ? 0b10 : 0);  // they belong to empire 1
        sim::TurnRules rules = all_rules();
        rules.combat.net_chance.fill(100);
        int opened = 0;
        std::vector<std::pair<int, bool>> told;
        f.hooks.tactical_play = [&opened](sim::TurnState&, sim::TacticalSetup&) -> std::optional<int> {
            ++opened;
            return -1;
        };
        f.hooks.tactical_report = [&](sim::EconomyState&, const sim::CombatState& combat, int star, int result,
                                      int unseen, bool fought) {
            CHECK(star == f.star);
            CHECK(result == -1);
            CHECK(combat.attacker_player == 0);
            told.emplace_back(unseen, fought);
        };
        const sim::TurnReport report = sim::run_turn(s, rules, f.hooks);
        INFO(report.error);
        REQUIRE(report.ok);
        CHECK(opened == (all ? 0 : 1));
        CHECK(told == std::vector<std::pair<int, bool>>{all ? std::pair{1, false} : std::pair{0, true}});
        CHECK((s.ships.u8(mine, kMode) == kFree) == all);
    }
}

TEST_CASE("map counts: shot down, captured, fled, and a battle nobody wins (#1814)", "[save][campaign][counts]") {
    struct Case {
        const char* what;
        int result;
        std::int64_t won, lost, drawn;
    };
    for (const Case& c : {Case{"won", 1, 1, 0, 0}, Case{"lost", -1, 0, 1, 0}, Case{"nobody", 0, 0, 0, 1}}) {
        INFO(c.what);
        Fight f{77, true, false};
        sim::TurnState& s = *f.game;
        const std::vector<int> enemy = group_of(s, 0);
        const int mine = group_of(s, 1).front();
        f.hooks.tactical_battle = [&](sim::TurnState&, sim::EconomyState& tables, const sim::BattleFight&) {
            remove(tables, enemy[0]);              // the scout is shot down,
            tables.ships.w8(enemy[1], kOwner, 0);  // the weak ship is boarded,
            if (c.result < 0) {
                remove(tables, mine);
            }
            return c.result;  // the colony ship flees or stays
        };
        const sim::MapCounts t = f.turn();
        CHECK(t.sum(Count::battle_won, 0, 1, f.star) == c.won);
        CHECK(t.sum(Count::battle_won, 1, 0, f.star) == c.lost);
        CHECK(t.sum(Count::battle_drawn, 0, 1, f.star) == c.drawn);
        CHECK(fought(t, 0) == 1);
        const std::int64_t settler = s.ships.u8(enemy[2], kMode) == kFree ? 1 : 0;  // no place to flee to
        CHECK(t.sum(Count::ship_lost, 1, 0) == 2 + settler);
        CHECK(t.sum(Count::ship_lost, 1, 0, -1, 0) == 2);  // warships
        CHECK(t.sum(Count::ship_lost, 0, 1) == (c.result < 0 ? 1 : 0));
    }
}

namespace {

// What came of a person's computed attack on the guardian, which has fought somebody else before in the same turn.
struct LastRound {
    int rounds = -1;  // of his attack; -1: the guardian chose him first
    bool falls = false, prize = false;
    int report = 99;  // the result in the report he sees
    std::int64_t won = 0, lost = 0, drawn = 0;
};

// The guardian destroys the scout of empire 1 in no time. Computed battles go by hull class and technology, not by the
// ship's own weapons: the person knows a beam that gets through the guardian's shield and a computer with which it
// always hits, his ship outlives fifty rounds, and a small hull keeps missiles and special weapons out of it. So the
// guardian, which has taken `damage` before, is hit once in every round. With `dies_too` the first hit destroys his
// ship, and `settlers` stand beside it, a ship without weapons.
LastRound attack_guardian(std::uint32_t seed, int damage, bool fix, bool dies_too = false, bool settlers = false) {
    static constexpr int kGuardian = 9;  // static: the hooks below use it without a capture
    constexpr int kHull = 0x10, kDamage = 0x7D, kPrize = 0x1EF, kStrongBeam = 47, kBestComputer = 110;
    sim::TurnRules rules = all_rules();
    rules.combat.fix_guardian_must_fall = fix;
    Fight f{seed, false, false};
    sim::TurnState& s = *f.game;
    const std::vector<int> others = group_of(s, 0);
    const int guardian = group_of(s, 1).front();
    s.ships.w8(guardian, kOwner, kGuardian);
    s.ships.w8(guardian, kHull, 1);
    s.ships.w16(guardian, kDamage, damage);
    for (const int technology : {kStrongBeam, kBestComputer}) {
        s.players.w8(0, kTechnology + technology, 3);
    }
    s.ships.w8(others[1], kOwner, 0);
    s.ships.w16(others[1], kDamage, dies_too ? 1 : -32000);  // the latter is more than fifty rounds can do
    s.ships.w8(others[2], settlers ? kOwner : kMode, settlers ? 0 : kFree);
    LastRound out;
    f.hooks.battle_target = [](sim::TurnState&, sim::EconomyState&, int, int) { return std::pair{kGuardian, -1}; };
    f.hooks.battle_fought = [&out](const sim::TurnState&, const sim::BattleFight& b, int rounds) {
        if (b.attacker == 0 && b.defender == kGuardian) {
            out.rounds = rounds;
        }
    };
    f.hooks.battle_summary = [&out](sim::TurnState&, sim::EconomyState&, const sim::CombatSummary& c) {
        if (c.attacker == 0 && c.defender == kGuardian) {
            out.report = c.result;
        }
    };
    const sim::TurnReport report = sim::run_turn(s, rules, f.hooks);
    INFO(report.error);
    REQUIRE(report.ok);
    sim::MapCounts t;
    sim::count_turn(s, t);
    out.prize = s.players.u8(0, kPrize) != 0;
    out.falls = s.ships.i8(guardian, kOwner) != kGuardian || s.ships.u8(guardian, kMode) == kFree;
    out.won = t.sum(Count::battle_won, 0, kGuardian, f.star);
    out.lost = t.sum(Count::battle_won, kGuardian, 0, f.star);
    out.drawn = t.sum(Count::battle_drawn, 0, kGuardian, f.star);
    return out;
}

}  // namespace

TEST_CASE("map counts: the guardian that falls in the very last round is a won battle, also in the report (#2588)",
          "[save][campaign][counts][fixes]") {
    // The least damage before the battle with which the guardian falls at all: it is hit in every round, so then it
    // falls in the very last one, where the original calls the battle undecided.
    constexpr int kNearlyGone = 149;  // one point is left: the scout's shots do nothing to its shield
    int last = 0;
    for (std::uint32_t n = 0; n < 40 && last < 2; ++n) {
        const std::uint32_t seed = 50U + n * 104729U;
        int stands = -8000, falls = kNearlyGone;  // below zero: more to destroy than the ship has
        if (const LastRound far = attack_guardian(seed, falls, true); far.rounds < 0 || !far.falls) {
            continue;
        }
        while (falls - stands > 1) {
            const int middle = (stands + falls) / 2;
            (attack_guardian(seed, middle, true).falls ? falls : stands) = middle;
        }
        CAPTURE(seed, falls);
        const LastRound with = attack_guardian(seed, falls, true);
        const LastRound without = attack_guardian(seed, falls, false);
        ++last;
        CHECK(with.rounds == 50);
        CHECK(with.falls);
        CHECK(with.prize);
        CHECK(with.report == 1);
        CHECK(std::array{with.won, with.lost, with.drawn} == std::array<std::int64_t, 3>{1, 0, 0});
        CHECK(without.rounds == 50);
        CHECK(without.report == 0);
        CHECK(std::array{without.won, without.lost, without.drawn} == std::array<std::int64_t, 3>{0, 0, 1});
        // One point less, and it stands when the rounds are over: no victory with the switch either.
        const LastRound over = attack_guardian(seed, stands, true);
        CHECK(over.rounds == 50);
        CHECK_FALSE(over.falls);
        CHECK_FALSE(over.prize);
        CHECK(over.report < 0);
        CHECK(over.won == 0);
        // The guardian and his only warship destroy each other in one round: he has won when any ship of his is left.
        for (const bool settlers : {false, true}) {
            CAPTURE(settlers);
            const LastRound both = attack_guardian(seed, kNearlyGone, true, true, settlers);
            CHECK(both.rounds == 3);  // the first round in which beams fire
            CHECK(both.falls);
            CHECK(both.prize == settlers);
            CHECK(both.report == (settlers ? 1 : 0));
            CHECK(both.won == (settlers ? 1 : 0));
            CHECK(both.drawn == (settlers ? 0 : 1));
        }
    }
    CHECK(last > 0);
}

TEST_CASE("map counts: ships that have nowhere to go fall to the side that beat them (#1814)",
          "[save][campaign][counts]") {
    Fight f{91, true, false};
    sim::TurnState& s = *f.game;
    const std::vector<int> enemy = group_of(s, 0);
    f.hooks.tactical_battle = [&](sim::TurnState&, sim::EconomyState& tables, const sim::BattleFight&) {
        // Its last colonies go in the same moment: the beaten ships find no way home.
        for (int c = 0; c < tables.num_colonies; ++c) {
            if (tables.colonies.i8(c, 0) == 1) {
                tables.colonies.w8(c, kOutpost, 1);
                tables.colonies.w8(c, 0, 0xFF);
            }
        }
        return 1;
    };
    f.hooks.battles_alone = true;  // the empire stays in the game for the test
    const sim::MapCounts t = f.turn();
    for (const int ship : enemy) {
        CHECK(s.ships.u8(ship, kMode) == kFree);
    }
    CHECK(t.sum(Count::ship_lost, 1, 0) == 3);
}

TEST_CASE("map counts: the invaders at their home are ships like others (#1814)", "[save][campaign][counts]") {
    Fight f{77, true, false};
    sim::TurnState& s = *f.game;
    const int home = s.num_stars, invaders = 8;  // the star behind the last one
    for (const int mine : group_of(s, 1)) {
        s.ships.w16(mine, kStar, home);
    }
    s.invaders.defense = {};
    s.invaders.defense[0] = 2;
    s.invaders.defense[1] = 1;  // and the one of class 4 that is always there
    int battles = 0;
    f.hooks.tactical_battle = [&](sim::TurnState& ts, sim::EconomyState&, const sim::BattleFight& b) {
        battles += b.star == home ? 1 : 0;
        ts.invaders.defense[0] = 0;
        ts.invaders.defense[4] = 0;
        return 1;
    };
    const sim::MapCounts t = f.turn();
    CHECK(battles == 1);
    CHECK(t.sum(Count::battle_won, 0, invaders, home) == 1);
    CHECK(t.sum(Count::ship_lost, invaders, 0) == 3);
    CHECK(t.sum(Count::ship_lost, invaders, 0, -1, 4) == 1);
}

TEST_CASE("map counts: two people at one computer, each has his own counts (#1814)", "[save][campaign][counts]") {
    Fight f{77, true, false};
    sim::TurnState& s = *f.game;
    s.game_mode = sim::kHotseatMode;
    s.people_equal = true;
    s.players.w8(1, kControl, kHuman);
    const std::vector<int> second = group_of(s, 0);
    f.hooks.battle_target = [](sim::TurnState&, sim::EconomyState&, int, int human) {
        return std::pair{1 - human, -1};
    };
    int battles = 0;
    f.hooks.tactical_battle = [&](sim::TurnState&, sim::EconomyState& tables, const sim::BattleFight& b) {
        ++battles;
        for (const int ship : second) {
            remove(tables, ship);
        }
        return b.attacker == 0 ? 1 : -1;
    };
    const sim::MapCounts t = f.turn();
    CHECK(battles == 1);
    CHECK(t.sum(Count::battle_won, 0, 1, f.star) == 1);
    CHECK(fought(t, 1) == 1);
    CHECK(t.sum(Count::ship_lost, 1, 0) == 3);
    CHECK(t.sum(Count::ship_lost, 0, -1) == 0);
}

TEST_CASE("map counts: an attack nobody can answer is no battle, but its colony is lost (#1814)",
          "[save][campaign][counts]") {
    for (const bool tactical : {true, false}) {
        for (const bool defended : {false, true}) {
            INFO("tactical " << tactical << " defended " << defended);
            auto game = new_game(505, 2, 0, tactical);
            sim::TurnState& s = *game;
            const sim::Mission m = map_with_ships();
            sim::MissionState state = sim::start_mission(m, {});
            const int colony = home_colony(s, 1), star = star_of(s, colony);
            for (const CampaignOrder& o : {CampaignOrder{.kind = Order::remove_ships, .who = 1},
                                           CampaignOrder{.kind = Order::declare_war, .who = 0, .whom = 1},
                                           ships(0, star, 0, 1, false), ships(0, star, 0, 1, false)}) {
                REQUIRE(sim::apply_campaign_order(s, m, state, o, nullptr, &all_rules()).empty());
            }
            for (const int building : kDefences) {
                s.colonies.w8(colony, kBuildings + building, 0);
            }
            if (defended) {
                s.colonies.w8(colony, kBuildings + 26, 1);
            }
            sim::TurnHooks hooks;
            hooks.battle_target = [colony](sim::TurnState&, sim::EconomyState&, int, int) {
                return std::pair{-1, colony};
            };
            hooks.colony_choice = [](sim::TurnState&, sim::EconomyState&, const sim::ColonyChoice&) { return 1; };
            const sim::TurnReport report = sim::run_turn(s, all_rules(), hooks);
            INFO(report.error);
            REQUIRE(report.ok);
            sim::MapCounts t;
            sim::count_turn(s, t);
            CHECK(t.sum(Count::battle_won, 0, 1, star) == (defended ? 1 : 0));
            CHECK(fought(t, 0) == (defended ? 1 : 0));
            CHECK(t.sum(Count::colony_lost, 1, -1) == 1);
            CHECK(t.sum(Count::colony_lost, 0, -1) == 0);
        }
    }
}

TEST_CASE("map counts: a colony goes with its exploding star, an outpost is none (#1814)", "[save][campaign][counts]") {
    for (const bool outpost : {false, true}) {
        INFO("outpost " << outpost);
        auto game = new_game(505, 2, 0, false);
        sim::TurnState& s = *game;
        const int colony = home_colony(s, 0), star = star_of(s, colony), planet = s.colonies.i16(colony, 2);
        s.colonies.w8(colony, kOutpost, outpost ? 1 : 0);
        constexpr int kSlot = 24;
        sim::TurnHooks hooks;
        hooks.replace[sim::kStepDetermineEvent] = [star](sim::TurnState& ts) {  // the last turn of the danger
            ts.events.w8(kSlot, 0, 0);
            ts.events.w8(kSlot, 1, 2);
            ts.events.w8(kSlot, 2, 1);
            ts.events.w16(kSlot, 3, star);
            ts.events.w16(kSlot, 5, 5000);  // far more research than one turn brings
        };
        const sim::TurnReport report = sim::run_turn(s, all_rules(), hooks);
        INFO(report.error);
        REQUIRE(report.ok);
        CHECK(s.planets.i16(planet, 0) == -1);
        sim::MapCounts t;
        sim::count_turn(s, t);
        CHECK(t.sum(Count::colony_lost, 0, -1) == (outpost ? 0 : 1));
    }
}

TEST_CASE("map counts: scrapped, refitted and used ships are not lost (#1814)", "[save][campaign][counts]") {
    auto game = new_game(303, 2, 0, false);
    sim::TurnState& s = *game;
    const sim::Mission m = map_with_ships();
    sim::MissionState state = sim::start_mission(m, {});
    const int star = star_of(s, home_colony(s, 0));
    for (int n = 0; n < 4; ++n) {
        REQUIRE(sim::apply_campaign_order(s, m, state, ships(0, star, 0, 1, false), nullptr, &all_rules()).empty());
    }
    const std::vector<int> fleet = group_of(s, 1);
    REQUIRE(fleet.size() == 4);
    s.ships.w8(fleet[0], kMode, 7);  // scrapped by an order
    s.ships.w8(fleet[1], kMode, 6);  // in the dock for a refit
    s.players.w32(0, 0x32, -5000);   // and what the treasury sells for want of money
    for (int turn = 0; turn < 5; ++turn) {
        const sim::TurnReport report = sim::run_turn(s, all_rules());
        REQUIRE(report.ok);
    }
    CHECK(group_of(s, 1).size() < 3);
    sim::MapCounts t;
    sim::count_turn(s, t);
    CHECK(t.sum(Count::ship_lost, -1, -1) == 0);
}

namespace {

// The second count: what is there before and after a step, whatever the steps have reported.
class SlowCount {
public:
    sim::PerEmpire<std::int64_t> warships{}, colonies{}, spies{}, thefts{}, hungry{};
    sim::PerEmpire<int> spies_had{};
    sim::PerEmpire<bool> ended{};  // left the game in this turn: its ships go with it

    void clear() { *this = SlowCount{}; }
    void before(const sim::TurnState& s, int step) {
        players_ = s.players;
        if (step == sim::kStepTurnBattleSearch || step == sim::kStepDetermineEvent ||
            step == sim::kStepEventTurnEffects || step == sim::kStepSupplyRecallPass) {
            ships_ = s.ships;
        }
        owners_ = owners(s);
        if (step == sim::kStepTurnColonyStep) {
            look_for_hunger(s);
        }
    }
    void after(const sim::TurnState& s, int step) {
        for (int e = 0; e < s.num_players; ++e) {
            const auto at = static_cast<std::size_t>(e);
            ended[at] = ended[at] || (s.players.u8(e, kEliminated) != 0 && players_.u8(e, kEliminated) == 0);
        }
        switch (step) {
            case sim::kStepTurnBattleSearch:
            case sim::kStepDetermineEvent:
            case sim::kStepEventTurnEffects:
            case sim::kStepSupplyRecallPass:
                compare_ships(s);
                compare_colonies(s);
                break;
            case sim::kStepColonyGroundPass:
                compare_colonies(s);
                break;
            case sim::kStepSpyTurn:
                compare_spies(s);
                break;
            default:
                break;
        }
    }

private:
    static bool there(const sim::RecordTable& ships, int slot) {
        const int mode = ships.u8(slot, kMode);
        return mode < kFree || mode == 9;
    }
    static std::map<int, int> owners(const sim::TurnState& s) {  // planet -> empire, without outposts
        std::map<int, int> out;
        for (int c = 0; c < s.num_colonies; ++c) {
            if (s.colonies.i8(c, 0) >= 0 && s.colonies.u8(c, kOutpost) == 0) {
                out[s.colonies.i16(c, 2)] = s.colonies.i8(c, 0);
            }
        }
        return out;
    }
    void compare_ships(const sim::TurnState& s) {
        for (int i = 0; i < std::min(ships_.count(), s.num_ships); ++i) {
            const int owner = ships_.i8(i, kOwner);
            if (owner < 0 || owner >= s.num_players || !there(ships_, i) || ships_.u8(i, kShipKind) != 0) {
                continue;
            }
            const int mode = s.ships.u8(i, kMode);
            if (mode == kFree || mode == kLost || s.ships.i8(i, kOwner) != owner) {
                ++warships[static_cast<std::size_t>(owner)];
            }
        }
    }
    void compare_colonies(const sim::TurnState& s) {
        const std::map<int, int> now = owners(s);
        for (const auto& [planet, owner] : owners_) {
            const auto found = now.find(planet);
            if (found == now.end() || found->second != owner) {
                ++colonies[static_cast<std::size_t>(owner)];
            }
        }
    }
    void compare_spies(const sim::TurnState& s) {
        for (int e = 0; e < s.num_players; ++e) {
            int had = 0, has = 0, knew = 0, knows = 0;
            for (int o = 0; o < s.num_players; ++o) {
                had += players_.u8_of(e, kSpies, o) & 0x3F;
                has += s.players.u8_of(e, kSpies, o) & 0x3F;
            }
            for (int k = 1; k < 212; ++k) {
                knew += players_.u8(e, kTechnology + k) == 3 ? 1 : 0;
                knows += s.players.u8(e, kTechnology + k) == 3 ? 1 : 0;
            }
            spies[static_cast<std::size_t>(e)] += had - has;
            spies_had[static_cast<std::size_t>(e)] = had;
            thefts[static_cast<std::size_t>(e)] += knows - knew;
        }
    }
    void look_for_hunger(const sim::TurnState& s) {
        std::array<bool, sim::kMostEmpires> now{};
        for (int c = 0; c < s.num_colonies; ++c) {
            const int owner = s.colonies.i8(c, 0);
            if (owner < 0 || owner >= s.num_players || s.colonies.u8(c, kOutpost) != 0 ||
                s.colonies.u8(c, kPeople) == 0) {
                continue;
            }
            const int eaten = s.colonies.u8(c, 0xEF), made = s.colonies.i16(c, 0xE7), sent = s.colonies.i16(c, 0xF3);
            // Where little is missing people may still become more, and the game says nothing.
            bool fewer = false;
            for (int people = 0; people < 10; ++people) {
                fewer = fewer || s.colonies.i16(c, 0xC8 + 2 * people) < 0;
            }
            now.at(static_cast<std::size_t>(owner)) |= fewer && made + sent < eaten;
        }
        for (std::size_t e = 0; e < now.size(); ++e) {
            hungry[e] += now[e] ? 1 : 0;
        }
    }

    sim::RecordTable players_{}, ships_{};
    std::map<int, int> owners_{};
};

// Everything a turn can change that a save keeps.
bool same_game(const sim::TurnState& a, const sim::TurnState& b) {
    return a.players.bytes() == b.players.bytes() && a.colonies.bytes() == b.colonies.bytes() &&
           a.planets.bytes() == b.planets.bytes() && a.stars.bytes() == b.stars.bytes() &&
           a.leaders.bytes() == b.leaders.bytes() && a.events.bytes() == b.events.bytes() &&
           a.ships.bytes() == b.ships.bytes() && a.rng.seed() == b.rng.seed();
}

}  // namespace

TEST_CASE("map counts: long games, counted a second time from the tables (#1814)", "[save][campaign][counts]") {
    std::map<std::string, std::int64_t> seen;
    std::int64_t battles = 0, destroyed = 0;
    for (std::uint32_t n = 0; n < 6; ++n) {
        const auto difficulty = static_cast<std::uint8_t>(n % 2 == 0 ? 4 : 3);
        const auto players = static_cast<std::uint8_t>(5 + n % 4);
        const std::uint32_t seed = 4242U + n * 7919U;
        INFO("seed " << seed << " players " << static_cast<int>(players));
        auto game = new_game(seed, players, difficulty, n % 3 == 0, 1);
        auto plain = new_game(seed, players, difficulty, n % 3 == 0, 1);  // the same game without a campaign
        plain->counts_for_campaign = false;
        // The player's people all work, so they lack food from the first turns on.
        for (sim::TurnState* s : {game.get(), plain.get()}) {
            const int home = home_colony(*s, 0);
            for (int k = 0; k < s->colonies.u8(home, kPeople); ++k) {
                const int at = 0x0C + 4 * k;
                s->colonies.w32(home, at, (s->colonies.u32(home, at) & ~0x180U) | 0x80U);
            }
        }
        SlowCount slow;
        sim::TurnHooks hooks;
        hooks.before_step = [&slow](sim::TurnState& s, int step) { slow.before(s, step); };
        hooks.after_step = [&slow](sim::TurnState& s, const sim::StepRun& run) { slow.after(s, run.step); };
        sim::MapCounts total;
        for (int turn = 1; turn <= 150; ++turn) {
            INFO("turn " << turn);
            slow.clear();
            const sim::TurnReport report = sim::run_turn(*game, all_rules(), hooks);
            const sim::TurnReport same = sim::run_turn(*plain, all_rules());
            REQUIRE(report.error == same.error);
            if (!report.ok) {  // the rules without repairs know turns the original never ends (#166)
                WARN("seed " << seed << " ends in turn " << turn << ": " << report.error);
                break;
            }
            REQUIRE(same_game(*game, *plain));  // counting changes nothing
            REQUIRE(std::ranges::none_of(plain->effects,
                                         [](const sim::TurnEffect& e) { return e.source == sim::kMapCountEffect; }));
            sim::MapCounts now;
            sim::count_turn(*game, now);
            std::int64_t reported = 0;
            for (const sim::TurnEffect& e : game->effects) {
                reported += e.source == "battles" && e.v.at(0) == 1 ? 1 : 0;
            }
            for (int e = 0; e < game->num_players; ++e) {
                const auto at = static_cast<std::size_t>(e);
                INFO("empire " << e);
                if (!slow.ended[at]) {
                    CHECK(now.sum(Count::ship_lost, e, -1, -1, 0) == slow.warships[at]);
                }
                CHECK(now.sum(Count::colony_lost, e, -1) == slow.colonies[at]);
                // An empire without a spy may get its first one in the same step: then the tables say nothing.
                const std::int64_t spies = now.sum(Count::spy_lost, e, -1);
                CHECK((spies == slow.spies[at] || spies >= slow.spies_had[at]));
                CHECK(now.sum(Count::theft, e, -1) == slow.thefts[at]);
                CHECK(now.sum(Count::hungry_turn, e, -1) == slow.hungry[at]);
                seen["ships"] += slow.warships[at];
                seen["colonies"] += slow.colonies[at];
                seen["spies"] += spies;
                seen["thefts"] += slow.thefts[at];
                seen["hungry"] += slow.hungry[at];
            }
            CHECK(now.sum(Count::battle_won, -1, -1) + now.sum(Count::battle_drawn, -1, -1) <= reported);
            for (const sim::MapCount& row : now.rows()) {
                total.add(row.kind, row.who, row.whom, row.detail, row.n);
            }
            game->effects.clear();
            game->notes.clear();
            plain->effects.clear();
            plain->notes.clear();
        }
        battles += total.sum(Count::battle_won, -1, -1);
        for (int e = 0; e < game->num_players; ++e) {
            destroyed += total.sum(Count::ship_lost, -1, e);
        }
    }
    WARN("6 games, 150 turns at most: " << battles << " battles won, " << destroyed
                                        << " ships destroyed; lost: " << seen["ships"] << " warships, "
                                        << seen["colonies"] << " colonies, " << seen["spies"] << " spies; "
                                        << seen["thefts"] << " thefts, " << seen["hungry"] << " hungry turns");
    CHECK(battles > 0);
    CHECK(destroyed > 0);
    for (const auto& [what, count] : seen) {
        INFO(what);
        CHECK(count > 0);
    }
}

namespace {

// What a turn does to colonies and ships, seen from outside: the tables before and after each step.
class SeenFromOutside {
public:
    // Planets that were somebody else's: taken in the steps that fight, or got in any other way (a treaty, the council,
    // a foreign outpost that was settled by the original's rules).
    sim::PerEmpire<int> built{}, refits{}, conquered{}, given{}, away{};
    static constexpr int kQueue = 0x115, kRefit = 4;  // the first item of a colony; a ship that is being refitted

    void before(const sim::TurnState& s) {
        owners_ = owners(s);
        refit_.clear();
        for (int c = 0; c < s.num_colonies; ++c) {
            const int item = s.colonies.i16(c, kQueue);
            if (item < -99 && s.ships.u8(-(item + 100), kMode) == kRefit) {
                refit_.insert(c);
            }
        }
        effects_ = s.effects.size();
    }
    void after(const sim::TurnState& s, int step) {
        const bool fights = step == sim::kStepTurnBattleSearch || step == sim::kStepColonyGroundPass;
        const std::map<int, int> now = owners(s);
        for (const auto& [planet, owner] : owners_) {
            const auto found = now.find(planet);
            const int next = found == now.end() ? -1 : found->second;
            if (next != owner) {
                ++away.at(static_cast<std::size_t>(owner));
                if (next >= 0) {
                    ++(fights ? conquered : given).at(static_cast<std::size_t>(next));
                }
            }
        }
        // Who holds the colony at this very step has built the ship.
        for (std::size_t i = effects_; i < s.effects.size(); ++i) {
            const sim::TurnEffect& e = s.effects[i];
            if (e.source == "economy" && e.v.at(0) == static_cast<std::int64_t>(sim::EffectKind::ship_completion)) {
                const int colony = static_cast<int>(e.v.at(1));
                auto& ships = refit_.contains(colony) ? refits : built;
                ++ships.at(static_cast<std::size_t>(s.colonies.i8(colony, 0)));
            }
        }
    }

private:
    static std::map<int, int> owners(const sim::TurnState& s) {  // planet -> empire, outposts, too
        std::map<int, int> out;
        for (int c = 0; c < s.num_colonies; ++c) {
            if (s.colonies.i8(c, 0) >= 0 && s.colonies.i8(c, 0) < s.num_players && s.colonies.i16(c, 2) >= 0) {
                out[s.colonies.i16(c, 2)] = s.colonies.i8(c, 0);
            }
        }
        return out;
    }
    std::map<int, int> owners_{};
    std::set<int> refit_{};
    std::size_t effects_ = 0;
};

}  // namespace

TEST_CASE("empire records: long games, counted a second time from the tables (#2416)", "[save][record][counts]") {
    std::map<std::string, std::int64_t> seen;
    for (std::uint32_t n = 0; n < 3; ++n) {
        const std::uint32_t seed = 4242U + n * 7919U;
        INFO("seed " << seed);
        auto game = new_game(seed, static_cast<std::uint8_t>(6 + n), 4, false, 1);
        sim::EmpireRecords records;
        for (int turn = 1; turn <= 150; ++turn) {
            INFO("turn " << turn);
            SeenFromOutside outside;
            sim::TurnHooks hooks;
            hooks.before_step = [&outside](sim::TurnState& s, int) { outside.before(s); };
            hooks.after_step = [&outside](sim::TurnState& s, const sim::StepRun& run) { outside.after(s, run.step); };
            for (int e = 0; e < game->num_players; ++e) {
                sim::begin_record(records.at(static_cast<std::size_t>(e)), *game, e);
            }
            const sim::EmpireRecords before = records;
            if (!sim::run_turn(*game, all_rules(), hooks).ok) {
                break;  // the rules without repairs know turns the original never ends (#166)
            }
            sim::MapCounts now;
            sim::count_turn(*game, now);
            for (int e = 0; e < game->num_players; ++e) {
                const auto at = static_cast<std::size_t>(e);
                INFO("empire " << e);
                const sim::EmpireRecord& old = before.at(at);
                sim::EmpireRecord& r = records.at(at);
                sim::note_turn(r, *game, e, 0);
                CHECK(r.ships_built - old.ships_built == outside.built.at(at));
                // A step can change a planet more than once, so from outside there may be less to see, never more.
                CHECK(r.conquered - old.conquered >= outside.conquered.at(at));
                CHECK(r.founded - old.founded >= outside.given.at(at));
                CHECK(r.colonies_lost - old.colonies_lost >= outside.away.at(at));
                if (game->players.u8(e, kEliminated) == 0) {
                    CHECK(static_cast<int>(old.planets.size()) + (r.founded - old.founded) +
                              (r.conquered - old.conquered) - (r.colonies_lost - old.colonies_lost) ==
                          static_cast<int>(r.planets.size()));
                }
                // Every battle and every ship stands in one row, named or not.
                std::int64_t won = 0, lost = 0, destroyed = 0, ships = 0;
                const auto add = [&](const sim::EmpireRecord& one, int sign) {
                    for (const sim::WarRow& w : one.wars) {
                        won += sign * w.won;
                        lost += sign * w.lost;
                        destroyed += sign * w.destroyed;
                        ships += sign * w.ships_lost;
                    }
                };
                add(r, 1);
                add(old, -1);
                CHECK(won == now.sum(Count::battle_won, e, -1));
                CHECK(lost == now.sum(Count::battle_won, -1, e));
                CHECK(destroyed == now.sum(Count::ship_lost, -1, e));
                CHECK(ships == now.sum(Count::ship_lost, e, -1));
                seen["built"] += outside.built.at(at);
                seen["conquered"] += outside.conquered.at(at);
                seen["given"] += outside.given.at(at);
                seen["lost"] += outside.away.at(at);
                seen["battles"] += won;
            }
            game->effects.clear();
            game->notes.clear();
        }
    }
    for (const auto& [what, count] : seen) {
        INFO(what);
        CHECK(count > 0);
    }
}

namespace {

constexpr int kContactNow = 0x584, kEverMet = 0x60F, kTreasury = 0x32;

// The person (empire 0) and the empire 1 have met, as after their first meeting.
void meet(sim::TurnState& s) {
    s.players.w8_of(0, kContactNow, 1, 1);
    s.players.w8_of(1, kContactNow, 0, 1);
    s.players.w8_of(0, kEverMet, 1, 1);
}
std::int64_t ships_of(const sim::TurnState& s, int empire) {
    std::int64_t n = 0;
    for (int i = 0; i < s.num_ships; ++i) {
        n += s.ships.i8(i, kOwner) == empire && s.ships.u8(i, kMode) < kFree ? 1 : 0;
    }
    return n;
}
sim::WarRow row_about(const sim::EmpireRecord& r, int foe) {
    const auto at = std::ranges::find(r.wars, foe, &sim::WarRow::foe);
    return at == r.wars.end() ? sim::WarRow{.foe = foe} : *at;
}

}  // namespace

TEST_CASE("empire records: the battle that ends an empire stands in its row (#2416)", "[save][record][counts]") {
    auto game = new_game(505, 2, 0, false);
    sim::TurnState& s = *game;
    const sim::Mission m = map_with_ships();
    sim::MissionState state = sim::start_mission(m, {});
    const int colony = home_colony(s, 1), star = star_of(s, colony);
    for (const CampaignOrder& o : {CampaignOrder{.kind = Order::remove_ships, .who = 1},
                                   CampaignOrder{.kind = Order::declare_war, .who = 0, .whom = 1},
                                   ships(0, star, 0, 1, false), ships(0, star, 0, 1, false)}) {
        REQUIRE(sim::apply_campaign_order(s, m, state, o, nullptr, &all_rules()).empty());
    }
    for (const int building : kDefences) {
        s.colonies.w8(colony, kBuildings + building, 0);
    }
    s.colonies.w8(colony, kBuildings + 26, 1);  // it can defend itself: a battle
    meet(s);
    sim::TurnHooks hooks;
    hooks.battle_target = [colony](sim::TurnState&, sim::EconomyState&, int, int) { return std::pair{-1, colony}; };
    hooks.colony_choice = [](sim::TurnState&, sim::EconomyState&, const sim::ColonyChoice&) { return 1; };
    sim::EmpireRecord r;
    sim::begin_record(r, s, 0);
    const sim::TurnReport report = sim::run_turn(s, all_rules(), hooks);
    INFO(report.error);
    REQUIRE(report.ok);
    sim::note_turn(r, s, 0, 0);
    REQUIRE(s.players.u8_of(0, kContactNow, 1) == 0);  // the end of the turn has broken the contact
    CHECK(row_about(r, 1).won == 1);
    CHECK(row_about(r, sim::kFoeUnknown) == sim::WarRow{.foe = sim::kFoeUnknown});
}

TEST_CASE("empire records: an unarmed ship caught at one star and a battle at another one (#2416)",
          "[save][record][counts]") {
    auto game = new_game(77, 2, 0, false);
    sim::TurnState& s = *game;
    const sim::Mission m = map_with_ships();
    sim::MissionState state = sim::start_mission(m, {});
    const auto order = [&](const CampaignOrder& o) {
        const std::string why = sim::apply_campaign_order(s, m, state, o, nullptr, &all_rules());
        INFO(why);
        REQUIRE(why.empty());
    };
    order({.kind = Order::declare_war, .who = 0, .whom = 1});
    const int battle = empty_star(s);
    order(ships(0, battle, 0, 1, false));
    order(ships(1, battle, 2, 0, true));
    const int trap = empty_star(s);
    REQUIRE(trap != battle);
    order(ships(0, trap, 3, 1, false));
    order(ships(1, trap, 0, 0, false));
    meet(s);
    int settler = -1;
    for (const int ship : group_of(s, 1)) {
        settler = s.ships.u8(ship, kShipKind) != 0 ? ship : settler;
    }
    REQUIRE(settler >= 0);
    sim::TurnHooks hooks;
    hooks.battle_target = [battle](sim::TurnState&, sim::EconomyState&, int star, int) {
        return star == battle ? std::pair{1, -1} : std::pair{-1, -1};
    };
    hooks.replace[sim::kStepAiFleetPass] = [](sim::TurnState&) {};  // they stay where they are
    hooks.replace[sim::kStepAiColonisePass] = [](sim::TurnState&) {};
    hooks.replace[sim::kStepSupplyRecallPass] = [](sim::TurnState&) {};
    int caught = 0;
    hooks.noncombat_lost = [&caught](sim::TurnState&, sim::EconomyState&, int) { ++caught; };
    sim::EmpireRecord r;
    sim::begin_record(r, s, 0);
    const sim::TurnReport report = sim::run_turn(s, all_rules(), hooks);
    INFO(report.error);
    REQUIRE(report.ok);
    REQUIRE(caught == 1);  // the window that names no attacker
    REQUIRE(s.ships.u8(settler, kMode) == kFree);
    sim::note_turn(r, s, 0, 0);
    CHECK(row_about(r, 1).won == 1);
    CHECK(row_about(r, 1).ships_lost == 0);
    CHECK(row_about(r, sim::kFoeUnknown).ships_lost == 1);
}

TEST_CASE("empire records: whole turns with a refit, and with ships sold for a debt (#2416)",
          "[save][record][counts]") {
    auto game = new_game(303, 2, 0, false);
    sim::TurnState& s = *game;
    const sim::Mission m = map_with_ships();
    sim::MissionState state = sim::start_mission(m, {});
    const int home = home_colony(s, 0);
    for (int n = 0; n < 4; ++n) {
        REQUIRE(sim::apply_campaign_order(s, m, state, ships(0, star_of(s, home), 0, 1, false), nullptr, &all_rules())
                    .empty());
    }
    sim::EmpireRecord r;
    sim::begin_record(r, s, 0);
    const auto turn = [&] {
        SeenFromOutside outside;
        sim::TurnHooks hooks;
        hooks.before_step = [&outside](sim::TurnState& t, int) { outside.before(t); };
        hooks.after_step = [&outside](sim::TurnState& t, const sim::StepRun& run) { outside.after(t, run.step); };
        const sim::TurnReport report = sim::run_turn(s, all_rules(), hooks);
        INFO(report.error);
        REQUIRE(report.ok);
        sim::note_turn(r, s, 0, 0);
        s.effects.clear();
        return outside;
    };
    SECTION("a refit") {
        const int ship = group_of(s, 1).front();
        s.ships.w8(ship, kMode, SeenFromOutside::kRefit);
        s.colonies.w16(home, SeenFromOutside::kQueue, -(ship + 100));
        s.colonies.w16(home, SeenFromOutside::kQueue + 2, -1);
        s.colonies.w16(home, 0x125, 0x7000);  // enough production
        s.players.w32(0, kTreasury, 5000);
        const SeenFromOutside seen = turn();
        REQUIRE(seen.refits[0] == 1);
        REQUIRE(s.ships.u8(ship, kMode) == 0);
        CHECK(r.ships_built == 0);
    }
    SECTION("a debt") {
        const std::int64_t before = ships_of(s, 0);
        s.players.w32(0, kTreasury, -5000);
        for (int n = 0; n < 5; ++n) {
            (void)turn();
        }
        REQUIRE(ships_of(s, 0) < before);
        CHECK(r.ships_scrapped == before + r.ships_built - ships_of(s, 0));
    }
}

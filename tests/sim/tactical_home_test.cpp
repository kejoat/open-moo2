// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The battle at the extra star (docs/re/tactical-ai.md 17, issue #187): who defends it, what a lost ship does to the
// counters, and the rules found with it. Parity with the original: battles_played_test.cpp and
// tactical_setup_played_test.cpp (data-gated).
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/ai.hpp"
#include "openmoo2/sim/battles.hpp"
#include "openmoo2/sim/tactical_campaign.hpp"
#include "openmoo2/sim/turn.hpp"
#include "tactical_cases.inc"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr int kStars = 6;
constexpr int kFacingField = 0x23;

const TurnRules& rules() {
    static const TurnRules r = [] {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        auto t = TurnRules::from_rule_file(*file);
        REQUIRE(t.has_value());
        return *t;
    }();
    return r;
}

// Empire 0 with one small armed ship at the extra star.
EconomyState world() {
    EconomyState s;
    s.rng.set_seed(0x2468ACE1U);
    s.num_players = 2;
    for (int i = 0; i < kShipSlotCount; ++i) {
        s.ships.w8(i, 0x64, 5);
        s.ships.w16(i, 0x74, 0xFFFF);
    }
    for (int c = 0; c < kColonySlotCount; ++c) {
        s.colonies.w8(c, 0, 0xFF);
    }
    s.ships.w8(0, 0x10, 1);
    s.ships.w8(0, 0x13, 1);
    s.ships.w8(0, 0x16, 1);
    s.ships.w8(0, 0x60, 10);
    s.ships.w8(0, 0x63, 0);
    s.ships.w8(0, 0x64, 0);
    s.ships.w16(0, 0x65, kStars);
    s.ships.w16(0, 0x1C, 3);
    s.ships.w8(0, 0x1E, 1);
    s.ships.w8(0, 0x1F, 1);
    s.ships.w8(0, 0x20, 0xF);
    s.num_ships = 1;
    return s;
}

// The fight at the extra star.
BattleFight fight_there() {
    BattleFight f;
    f.attacker = 0;
    f.defender = 8;
    f.star = kStars;
    f.colony = -1;
    f.fa = {0};
    f.refuge = {true, false};
    return f;
}

// Sets up that battle with the given ships per side.
TacticalSetup set_up(int difficulty, const std::array<int, 9>& ships, const std::vector<std::string>& switches = {}) {
    TacticalCampaign tc;
    tc.combat = &rules().combat;
    tc.tactical = &rules().tactical;
    tc.design = &rules().design;
    tc.setup = &rules().tactical_setup;
    tc.num_stars = kStars;
    tc.num_players = 2;
    tc.home_ships = ships;
    tc.options = tactical_options_from(switches);
    EconomyState s = world();
    s.difficulty = difficulty;
    return tactical_setup(s, fight_there(), tc, TacticalCampaignEnv{});
}

// A record of the defenders by hull class; the fortress is the one without a drive.
int find(const TacticalSetup& t, int hull, bool fortress) {
    const CombatState& c = t.state.combat;
    for (int i = 1; i < c.count; ++i) {
        if (c.ships.u8(i, sf::owner) == 8 && c.ships.u8(i, sf::hull_class) == hull &&
            (c.ships.u8(i, sf::drive) == 0) == fortress) {
            return i;
        }
    }
    return 0;
}

// Number of specials a ship carries.
int specials(const TacticalSetup& t, int i) {
    int n = 0;
    for (int k = 0; k < 5 * 8; ++k) {
        n += (t.state.combat.ships.u8(i, sf::specials + k / 8) >> (k % 8)) & 1;
    }
    return n;
}

}  // namespace

TEST_CASE("extra star: the counted ships, one of the largest class and the fortress defend it", "[sim][tactical]") {
    const TacticalSetup t = set_up(0, {2, 0, 1});
    REQUIRE(t.unsupported.empty());
    CHECK(t.screen);
    const CombatState& c = t.state.combat;
    CHECK(c.defender_player == 8);
    CHECK(t.state.refuge == std::array<bool, 2>{true, false});  // what the battle search knows (#707)
    REQUIRE(c.count == 7);       // the planet slot, the attacker, 2 + 1 counted ships, the added one, the fortress
    std::array<int, 5> hulls{};  // the deployment orders the records: count them
    for (int i = 1; i < c.count; ++i) {
        if (c.ships.u8(i, sf::owner) == 8) {
            ++hulls.at(static_cast<std::size_t>(c.ships.u8(i, sf::hull_class)));
        }
    }
    CHECK(hulls == std::array<int, 5>{2, 0, 1, 0, 2});
    const int fortress = find(t, 4, true), largest = find(t, 4, false);
    REQUIRE(fortress > 0);
    REQUIRE(largest > 0);
    CHECK(c.ships.i16(fortress, sf::structure_max) > c.ships.i16(largest, sf::structure_max));
    CHECK(c.ships.u16(0, sf::weapon(0, sf::w_id)) == 0);  // the planet slot is unarmed
}

TEST_CASE("extra star: the film plays before the battle is set up (#229)", "[sim][tactical]") {
    EconomyState tables = world();
    TurnState ts;
    ts.num_stars = kStars;
    ts.num_players = tables.num_players;
    ts.players = tables.players;
    ts.ships = tables.ships;
    ts.colonies = tables.colonies;
    TurnHooks hooks;
    std::vector<std::string> seen;
    hooks.battle_film = [&seen](TurnState&, EconomyState& now, const BattleFilm& film) {
        seen.push_back(film.kind == BattleFilm::Kind::invaders_home && film.empire == 0 ? "film" : "another film");
        CHECK(now.ships.u16(0, 0x65) == kStars);  // the tables are whole: the map is drawn below the film
    };
    hooks.tactical_probe = [&seen](const TurnState&, const TacticalSetup&, int phase) {
        seen.push_back(phase == 0 ? "battle" : "end");
        return false;
    };
    CHECK_FALSE(run_tactical_battle(ts, rules(), hooks, fight_there()).has_value());
    CHECK(seen == std::vector<std::string>{"film", "battle"});
}

TEST_CASE("extra star: the defenders get a better special at the harder levels", "[sim][tactical]") {
    const TacticalSetup easy = set_up(0, {1});
    const TacticalSetup hard = set_up(3, {1});
    CHECK(specials(hard, find(hard, 4, false)) == specials(easy, find(easy, 4, false)));  // another one instead
    CHECK(specials(hard, find(hard, 0, false)) == specials(easy, find(easy, 0, false)) + 1);
    CHECK(specials(hard, find(hard, 4, true)) == specials(easy, find(easy, 4, true)));  // the fortress stays the same
}

// #739: in 1.31 the defenders have no fighters, although the middle class has them when it attacks.
TEST_CASE("extra star: with the repair the defenders carry the fighters of the attack ships (#739)",
          "[sim][tactical]") {
    constexpr int kFighterKind = 4;
    const auto fighters = [](const TacticalSetup& t, int i) {
        std::vector<std::array<int, 4>> out;  // slot, weapon, units, loaded
        for (int k = 0; k < 8; ++k) {
            const int w = t.state.combat.ships.i16(i, sf::weapon(k, sf::w_id));
            if (w > 0 && rules().combat.weapon(w).kind == kFighterKind) {
                out.push_back({k, w, t.state.combat.ships.u8(i, sf::weapon(k, sf::w_count)),
                               t.state.combat.ships.i16(i, sf::weapon(k, sf::w_ammo))});
            }
        }
        return out;
    };
    const std::array<int, 9> ships{1, 1, 1, 1, 1};
    const TacticalSetup off = set_up(2, ships);
    // The switch that saves the invaders' prices and limits works beside it.
    const TacticalSetup on = set_up(2, ships, {"fix.invaders.home_fighters", "fix.invaders.tables_in_save"});
    REQUIRE(on.state.combat.count == off.state.combat.count);
    for (int hull = 0; hull < 5; ++hull) {
        for (const bool fortress : {false, true}) {
            if (fortress && hull != 4) {
                continue;
            }
            CAPTURE(hull, fortress);
            const int i = find(on, hull, fortress);
            REQUIRE(i > 0);
            REQUIRE(find(off, hull, fortress) == i);
            CHECK(fighters(off, i).empty());
            CHECK(fighters(on, i) ==
                  (hull == 2 ? std::vector<std::array<int, 4>>{{4, 0x1F, 3, 1}} : std::vector<std::array<int, 4>>{}));
            for (int k = 0; k < 4; ++k) {  // what the ship had stays
                CHECK(on.state.combat.ships.i16(i, sf::weapon(k, sf::w_id)) ==
                      off.state.combat.ships.i16(i, sf::weapon(k, sf::w_id)));
            }
        }
    }
    // Any other choice of switches leaves the battle as it is, byte for byte.
    const TacticalSetup other = set_up(2, ships, {"fix.invaders.tables_in_save"});
    CHECK(other.state.combat.ships.bytes() == off.state.combat.ships.bytes());
    // The computer player launches them.
    TacticalSetup played = set_up(2, {0, 0, 2}, {"fix.invaders.home_fighters"});
    RecordTable& S = played.state.combat.ships;
    for (int i = 1; i < played.state.combat.count; ++i) {
        if (S.u8(i, sf::owner) == 0) {  // the attacker holds out for a while
            S.w16(i, sf::structure_max, 30000);
        }
    }
    int launched = 0;
    TacticalBattle battle(played.state, rules().combat, rules().tactical, {}, tactical_options_from({}));
    battle.on_event([&launched](const TacticalEvent& e, const TacticalState& now) {
        launched +=
            e.kind == TacticalEvent::Kind::launch && e.weapon == 0x1F && now.combat.ships.u8(e.ship, sf::owner) == 8;
    });
    (void)battle.play(10);
    CHECK(launched > 0);
}

TEST_CASE("extra star: the auto-resolve battle loads the fleet and the fortress", "[sim][battles]") {
    EconomyState s = world();
    CampaignCombatEnv hooks;
    int asked = 0;
    std::vector<int> lost;
    hooks.home_ships = [&asked] {
        ++asked;
        return std::array<int, 9>{1, 0, 0, 0, 1};
    };
    hooks.remove_ship = [&lost](int ship) { lost.push_back(ship); };
    const int r = campaign_strategic_combat(s, fight_there(), kStars, 1, rules().combat, rules().design, hooks);
    CHECK(asked == 1);
    CHECK(r == -3);  // one small ship against two ships and the fortress
    CHECK(lost == std::vector<int>{0});
}

TEST_CASE("extra star: weapon 0x22 turns its target only with the effects on", "[sim][tactical]") {
    const auto file = parse_tactical_state(tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    const auto fire = [&file](int effects) {
        CombatState c = file->state.combat;
        REQUIRE(c.count > 2);
        c.ships.w8(2, kFacingField, 5);
        c.ships.w16(1, sf::weapon(0, sf::w_id), 0x22);
        c.ships.w8(1, sf::weapon(0, sf::w_count), 1);
        c.ships.w8(1, sf::weapon(0, sf::w_shots), 1);
        Combat combat(c, rules().combat);
        combat.special_weapon(1, 0, 0, 2, 0, 0, effects);
        return std::pair<int, std::uint32_t>{c.ships.u8(2, kFacingField), c.rng.seed()};
    };
    const auto off = fire(0);
    const auto on = fire(1);
    const auto fast = fire(2);
    CHECK(off.first == 5);
    CHECK(on.second != off.second);
    CHECK(on.second == fast.second);  // the same draws, four facing steps less
    CHECK((on.first + 16 - fast.first) % 16 == 4);
    CHECK(on.first < 16);
}

TEST_CASE("extra star: ships there or on the way there do not count for an empire's strength", "[ai][turn]") {
    AiDesignEnv design;
    design.design = &rules().design;
    design.crew = &rules().combat.crew;
    design.tactical_off = 0;
    const auto strength = [&design](int mode, int trip) {
        EconomyState s = world();
        s.ships.w8(0, 0x1F, 50);
        s.ships.w8(0, 0x64, mode);
        s.ships.w16(0, 0x65, trip);
        Ai ai(s, rules().economy, rules().ai);
        ai.set_design_env(&design);
        ai.set_num_stars(kStars);
        return static_cast<int>(ai.strength_pass()[1]);
    };
    CHECK(strength(0, kStars - 1) > 0);
    CHECK(strength(0, kStars) == 0);
    CHECK(strength(1, 500 + kStars - 1) > 0);
    CHECK(strength(1, 500 + kStars) == 0);
}

namespace {

// A battle at a colony of empire 1 with an orbital base of kind 6 (#279): the screen's titles come from the texts.
TacticalSetup colony_battle(const TacticalCampaignEnv& hooks) {
    TacticalCampaign tc;
    tc.combat = &rules().combat;
    tc.tactical = &rules().tactical;
    tc.design = &rules().design;
    tc.setup = &rules().tactical_setup;
    tc.num_stars = kStars;
    tc.num_players = 2;
    EconomyState s = world();
    s.ships.w16(0, 0x65, 3);
    constexpr int kOwner = 0, kPlanet = 2, kBuildings = 0x136, kStation6 = 40;
    s.colonies.w8(0, kOwner, 1);
    s.colonies.w16(0, kPlanet, 7);
    s.colonies.w8(0, kBuildings + kStation6, 1);
    s.num_colonies = 1;
    BattleFight f;
    f.attacker = 0;
    f.defender = 1;
    f.star = 3;
    f.colony = 0;
    f.fa = {0};
    return tactical_setup(s, f, tc, hooks);
}

// The name stored in a ship record.
std::string record_name(const TacticalSetup& t, int i) {
    std::string name;
    for (int k = 0; k < 0x1E && t.state.combat.ships.u8(i, k) != 0; ++k) {
        name += static_cast<char>(t.state.combat.ships.u8(i, k));
    }
    return name;
}

}  // namespace

TEST_CASE("a battle at a colony names the planet and the orbital base from the given texts (#279)", "[sim][tactical]") {
    const std::vector<std::string> planets{"p0", "p1", "p2", "p3", "p4", "p5", "p6", "Planet Seven"};
    const std::vector<std::string> bases{"Base Six", "Base Seven", "Base Eight"};
    TacticalCampaignEnv hooks;
    set_screen_texts(hooks, planets, bases);
    const TacticalSetup t = colony_battle(hooks);
    REQUIRE(t.screen);
    CHECK(record_name(t, 0) == "Planet Seven");
    bool base = false;
    for (int i = 1; i < t.state.combat.count; ++i) {
        base = base || record_name(t, i) == "Base Six";
    }
    CHECK(base);
    // Without texts both stay empty, as before the fix.
    const TacticalSetup bare = colony_battle(TacticalCampaignEnv{});
    CHECK(record_name(bare, 0).empty());
}

TEST_CASE("a battle lies in a nebula by the pictures, with the repair by the mark of its star (#881)",
          "[sim][tactical]") {
    TacticalCampaignEnv hooks;
    hooks.in_nebula = [](int, int) { return true; };  // the pictures say yes, the star has no mark
    CHECK(colony_battle(hooks).state.combat.nebula == 1);
    hooks.nebula_by_star_mark = true;
    CHECK(colony_battle(hooks).state.combat.nebula == 0);
}

TEST_CASE("screen texts outside the lists are empty", "[sim][tactical]") {
    const std::vector<std::string> planets{"a"};
    const std::vector<std::string> bases{"x", "y", "z"};
    TacticalCampaignEnv hooks;
    set_screen_texts(hooks, planets, bases);
    CHECK(hooks.planet_name(0) == "a");
    CHECK(hooks.planet_name(1).empty());
    CHECK(hooks.planet_name(-1).empty());
    CHECK(hooks.base_name(8) == "z");
    CHECK(hooks.base_name(9).empty());
    CHECK(hooks.base_name(5).empty());
}

// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tests of the attack on a beaten colony and the colony routines of a battle (issue #187, docs/re/combat.md 7h) on
// small synthetic states. No game data; the parity with the original is in battles_played_test.cpp (data-gated).
#include "openmoo2/sim/colony_attack.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/campaign_marks.hpp"
#include "openmoo2/sim/colony_popup.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr int kStar = 2, kPlanet = 5, kColony = 0, kFar = 300;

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

// The rule groups the attack on a colony reads.
ColonyAttackRules attack_rules() {
    const TurnRules& r = rules();
    return ColonyAttackRules{&r.economy, &r.combat, &r.design, &r.ai, &r.leaders};
}

// Empire 1 owns colony 0 on planet 5 at star 2 (`pops` pops of its own race); empire 0 is the attacker.
EconomyState world(int pops) {
    EconomyState s;
    s.rng.set_seed(0x2468ACE1U);
    s.num_players = 2;
    s.difficulty = 2;
    for (int i = 0; i < kShipSlotCount; ++i) {
        s.ships.w8(i, 0x64, 5);
        s.ships.w16(i, 0x65, 0xFFFF);
    }
    for (int c = 0; c < kColonySlotCount; ++c) {
        s.colonies.w8(c, 0, 0xFF);
        s.colonies.w16(c, 2, 0xFFFF);
    }
    for (int st = 0; st < 6; ++st) {
        for (int k = 0; k < 5; ++k) {
            s.stars.w16(st, 0x4A + 2 * k, 0xFFFF);
        }
        for (int e = 0; e < 8; ++e) {
            s.stars.w8(st, 0x42 + e, 0xFF);
        }
    }
    for (int p = 0; p < 2; ++p) {
        s.players.w8(p, 0x28, 0);
        s.players.w16(p, 0x29, 0xFFFF);
    }
    s.stars.w16(kStar, 0x4A, kPlanet);
    s.planets.w16(kPlanet, 0, kColony);
    s.planets.w8(kPlanet, 2, kStar);
    s.planets.w8(kPlanet, 5, 2);  // medium
    s.planets.w8(kPlanet, 0xB, 2);
    s.colonies.w8(kColony, 0, 1);
    s.colonies.w16(kColony, 2, kPlanet);
    s.colonies.w8(kColony, 0xA, pops);
    for (int k = 0; k < pops; ++k) {
        s.colonies.w32(kColony, 0xC + 4 * k, 1U | (1U << 4));  // race 1, loyal to empire 1, farmer
    }
    for (int k = 0; k < 7; ++k) {
        s.colonies.w16(kColony, 0x115 + 2 * k, 0xFFFF);
    }
    s.players.w16(1, 0x29, kPlanet);
    s.num_colonies = 1;
    return s;
}

// The same world in a game with more colony records (#1382): colony 0 stands in record 300, and record 44, its number
// cut to a byte, holds a colony that nobody attacks.
EconomyState far_colony(const EconomyState& from) {
    constexpr int kRecords = 400;
    EconomyState s = from;
    s.colonies = RecordTable(from.colonies.record_size(), kRecords);
    for (int c = 0; c < kRecords; ++c) {
        s.colonies.w8(c, 0, 0xFF);
        s.colonies.w16(c, 2, 0xFFFF);
    }
    for (int k = 0; k < from.colonies.record_size(); ++k) {
        s.colonies.w8(kFar, k, from.colonies.u8(kColony, k));
        s.colonies.w8(kFar & 0xFF, k, from.colonies.u8(kColony, k));
    }
    s.colonies.w16(kFar & 0xFF, 2, kPlanet + 1);
    s.planets.w16(kPlanet, 0, kFar);
    s.planets.w16(kPlanet + 1, 0, kFar & 0xFF);
    s.planets.w8(kPlanet + 1, 2, kStar + 1);
    s.num_colonies = kFar + 1;
    return s;
}
bool same_record(const RecordTable& a, int i, const RecordTable& b, int k) {
    return std::ranges::equal(a.record(i), b.record(k));
}

// Puts a ship of an owner at the colony's star.
void ship(EconomyState& s, int i, int owner, int kind, int hull) {
    s.ships.w8(i, 0x63, owner);
    s.ships.w8(i, 0x64, 0);
    s.ships.w16(i, 0x65, kStar);
    s.ships.w8(i, 0x11, kind);
    s.ships.w8(i, 0x10, hull);
    s.ships.w16(i, 0x74, 0xFFFF);
    s.num_ships = std::max(s.num_ships, i + 1);
}

}  // namespace

TEST_CASE("colony loss: a destroyed colony frees its planet and moves the home planet", "[sim][colony]") {
    EconomyState s = world(3);
    ColonyAttackEnv env;
    std::vector<int> messages;
    env.message = [&messages](int planet, int cause, int, int, int owner) {
        messages.insert(messages.end(), {planet, cause, owner});
    };
    ColonyLoss loss(s, attack_rules(), env);
    loss.destroy_colony(kColony, 1);
    CHECK(s.colonies.i8(kColony, 0) == -1);
    CHECK(s.colonies.i16(kColony, 2) == -1);
    CHECK(s.colonies.u8(kColony, 0xA) == 0);
    CHECK(s.planets.i16(kPlanet, 0) == -1);
    CHECK(s.players.i16(1, 0x29) == -1);  // no other colony: no home planet
    CHECK(s.stars.u8(kStar, 0x38) == 0);
    CHECK(messages == std::vector<int>{kPlanet, 1, 1});
}

TEST_CASE("colony loss: building 15 recalculates the colony after the race limits (one draw per pop)",
          "[sim][colony]") {
    EconomyState s = world(4);
    s.colonies.w8(kColony, 0x136 + 15, 1);
    ColonyAttackEnv env;
    std::vector<int> recalculated;
    env.colony_calculation = [&recalculated](int c) { recalculated.push_back(c); };
    ColonyLoss loss(s, attack_rules(), env);
    std::vector<Draw> log;
    s.rng.set_log(&log);
    loss.remove_building(kColony, 15);
    s.rng.set_log(nullptr);
    CHECK(s.colonies.u8(kColony, 0x136 + 15) == 0);
    CHECK(recalculated == std::vector<int>{kColony});
    REQUIRE(log.size() == 4);  // the shuffle of the four pops: rnd(4), rnd(3), rnd(2), rnd(1)
    CHECK(log.front().n == 4);
    CHECK(log.back().n == 1);
}

TEST_CASE("colony loss: the last pop dies only when nothing else is left to hit", "[sim][colony]") {
    EconomyState s = world(1);
    s.colonies.w16(kColony, 0x130, 1);  // one infantry unit
    ColonyAttackEnv env;
    ColonyLoss loss(s, attack_rules(), env);
    BombRecord rec{};
    rec[0] = 0;
    rec[1] = kColony;
    CHECK(loss.bomb_hit(kColony, rec, 0) == 0);  // the infantry costs more hits than the budget
    CHECK(s.colonies.i16(kColony, 0x130) == 1);
    CHECK(loss.bomb_hit(kColony, rec, 5) == 1);
    CHECK(s.colonies.i16(kColony, 0x130) == 0);
    CHECK(s.colonies.u8(kColony, 0xA) == 1);
    CHECK(loss.bomb_hit(kColony, rec, 5) == 1);  // now the last pop
    CHECK(s.colonies.u8(kColony, 0xA) == 0);
    CHECK(rec[0x42] == 1);  // the colony is empty
    CHECK(s.players.i16(1, 0x6FF + 2 * 0) == 10);
}

TEST_CASE("colony attack: four troops per transport; a won invasion changes the owner", "[sim][colony]") {
    EconomyState s = world(2);
    ship(s, 0, 0, 2, 0);  // two transports of empire 0
    ship(s, 1, 0, 2, 0);
    ColonyAttackEnv env;
    std::vector<int> removed;
    env.remove_ship = [&removed](int i) { removed.push_back(i); };
    const CampaignCombatEnv combat;
    ColonyAttack attack(s, attack_rules(), env, combat, 6, 1);
    const std::vector<int> fleet{0, 1};
    ground::Block a{}, b{};
    attack.invasion_info(fleet, 2, kColony, a, b);
    CHECK(ground::word(a, 0xC) == 8);
    CHECK(ground::word(b, 0xC) == 0);  // no infantry, no tanks
    InvasionResult out;
    attack.invade(fleet, 2, kColony, out);
    CHECK(s.colonies.i8(kColony, 0) == 0);
    CHECK(s.colonies.i16(kColony, 0x130) > 0);  // the troops left landed
    CHECK(s.players.i16(0, 0x29) == kPlanet);   // the new owner had no home planet
}

TEST_CASE("colony attack: what the last owner had bought is lost with the colony (#2266)", "[sim][colony]") {
    constexpr int kProgress = 0x125, kBought = 0x12C;
    for (const bool fixed : {false, true}) {
        for (const bool by_mind : {false, true}) {
            INFO("switch " << fixed << ", mind control " << by_mind);
            TurnRules with = rules();
            apply_rule_fixes(
                with, fixed ? std::vector<std::string>{"fix.colony.conquered_purchase"} : std::vector<std::string>{});
            EconomyState s = world(2);
            s.players.w8(0, 0x28, 0x64);  // a human attacks
            s.players.w8(0, 0x8B8, by_mind ? 1 : 0);
            s.colonies.w16(kColony, kProgress, 50);
            s.colonies.w16(kColony, kBought, 200);
            ship(s, 0, 0, 2, 0);
            ship(s, 1, 0, 2, 0);
            ship(s, 2, 0, 0, 2);
            ColonyAttackEnv env;
            env.human_choice = [by_mind](const ColonyChoice&) { return by_mind ? 4 : 3; };
            const CampaignCombatEnv combat;
            const ColonyAttackRules attack{&with.economy, &with.combat, &with.design, &with.ai, &with.leaders};
            ColonyAttack raid(s, attack, env, combat, 6, 0);
            BattlePresence presence;
            presence.player.resize(6);
            presence.nonplayer.resize(6);
            presence.needs.resize(6);
            raid.run({0, 1, 2}, 3, kColony, presence, kStar);
            REQUIRE(s.colonies.i8(kColony, 0) == 0);
            CHECK(s.colonies.i16(kColony, kProgress) == 0);
            CHECK(s.colonies.i16(kColony, kBought) == (fixed ? 0 : 200));
        }
    }
}

TEST_CASE("colony attack: mind control needs the race pick and a ship of hull class 2", "[sim][colony]") {
    EconomyState s = world(2);
    ship(s, 0, 0, 0, 1);
    ColonyAttackEnv env;
    const CampaignCombatEnv combat;
    ColonyAttack attack(s, attack_rules(), env, combat, 6, 1);
    CHECK_FALSE(attack.mind_control_possible(0, kColony));
    s.players.w8(0, 0x8B8, 1);
    CHECK_FALSE(attack.mind_control_possible(0, kColony));  // hull class 1 only
    s.ships.w8(0, 0x10, 2);
    CHECK(attack.mind_control_possible(0, kColony));
    s.players.w8(1, 0x8B8, 1);  // the owner has the pick too
    CHECK_FALSE(attack.mind_control_possible(0, kColony));
}

// #1269: the original says nothing to the one who loses it; the program is told by a callback, whoever attacks.
TEST_CASE("colony attack: a colony taken by mind control is reported with both empires", "[sim][colony]") {
    for (const int control : {0, 0x64}) {  // a computer empire, a human who chooses it
        INFO("control byte of the attacker " << control);
        EconomyState s = world(2);
        s.players.w8(0, 0x28, static_cast<std::uint8_t>(control));
        s.players.w8(0, 0x8B8, 1);
        ship(s, 0, 0, 0, 2);
        ColonyAttackEnv env;
        env.human_choice = [](const ColonyChoice&) { return 4; };
        std::vector<int> taken;
        env.mind_taken = [&](int colony, int before, int after) {
            taken.insert(taken.end(), {colony, before, after});
            CHECK(s.colonies.i8(kColony, 0) == 0);  // it has changed hands already
        };
        const CampaignCombatEnv combat;
        ColonyAttack attack(s, attack_rules(), env, combat, 6, 1);
        BattlePresence presence;
        presence.player.resize(6);
        presence.nonplayer.resize(6);
        presence.needs.resize(6);
        attack.run({0}, 1, kColony, presence, kStar);
        CHECK(taken == std::vector<int>{kColony, 1, 0});
    }
}

// #2192: the leader of a star dies when its owner's last colony there goes to another empire; the original says
// nothing.
TEST_CASE("colony loss: the leader who dies when a colony changes hands is reported", "[sim][colony]") {
    constexpr int kLeader = 7, kGovernor = 0x42, kTimer = 0x37, kSecond = 1;
    enum class Case : std::uint8_t { dies, on_his_way, second_colony, nobody };
    for (const Case what : {Case::dies, Case::on_his_way, Case::second_colony, Case::nobody}) {
        INFO("case " << static_cast<int>(what));
        EconomyState s = world(2);
        if (what != Case::nobody) {
            s.stars.w8(kStar, kGovernor + 1, kLeader);
        }
        s.leaders.w8(kLeader, kTimer, what == Case::on_his_way ? 3 : 0);
        if (what == Case::second_colony) {
            s.stars.w16(kStar, 0x4C, kPlanet + 1);
            s.planets.w16(kPlanet + 1, 0, kSecond);
            s.planets.w8(kPlanet + 1, 2, kStar);
            s.colonies.w8(kSecond, 0, 1);
            s.colonies.w16(kSecond, 2, kPlanet + 1);
        }
        ColonyAttackEnv env;
        std::vector<int> told, removed, pool;
        env.leader_lost = [&told](int leader, int owner, int planet) {
            told.insert(told.end(), {leader, owner, planet});
        };
        env.officer_remove = [&removed](int leader) { removed.push_back(leader); };
        env.officer_pool = [&pool](int leader) { pool.push_back(leader); };
        ColonyLoss loss(s, attack_rules(), env);
        loss.change_owner(kColony, 0, nullptr);  // the way of an invasion, of mind control and of a rising
        CHECK(s.colonies.i8(kColony, 0) == 0);
        CHECK(told == (what == Case::dies ? std::vector<int>{kLeader, 1, kPlanet} : std::vector<int>{}));
        CHECK(removed.size() == (what == Case::dies ? 1U : 0U));
        CHECK(pool.size() == (what == Case::on_his_way ? 1U : 0U));
    }
}

TEST_CASE("colony popup: the hits fall one by one, with the draws of the explosions", "[sim][colony]") {
    EconomyState s = world(3);
    ColonyAttackEnv env;
    ColonyLoss loss(s, attack_rules(), env);
    BombRecord rec{};
    rec[1] = kColony;
    rec[3] = 9;
    std::vector<Draw> log;
    s.rng.set_log(&log);
    CHECK(loss.popup_bomb_hit(rec) == 8);
    s.rng.set_log(nullptr);
    REQUIRE(log.size() == 3);  // what is hit, then the place of one explosion
    CHECK(log[0].n == 3);
    CHECK(log[1].n == 44);  // a medium planet: 108 pixels wide
    CHECK(log[2].n == 44);
    CHECK(s.colonies.u8(kColony, 0xA) == 2);
    int left = 8;
    int hits = 1;
    while (left > 0) {
        left = loss.popup_bomb_hit(rec);
        ++hits;
    }
    CHECK(left == -1);  // the colony is gone before the bombs are
    CHECK(hits < 9);
    CHECK(rec[0x42] == 1);
    CHECK(loss.popup_bomb_hit(rec) == 0);  // the rest of the hits is lost
}

TEST_CASE("colony attack: the bombing a human watches starts from the state before the bombardment", "[sim][colony]") {
    EconomyState s = world(3);
    s.players.w8(0, 0x28, 0x64);  // the attacker is a human
    ship(s, 0, 0, 0, 1);
    ColonyAttackEnv env;
    env.tactical_bombardment = [&s](const std::vector<int>&, int, BombRecord& rec) {
        rec[3] = static_cast<std::uint8_t>(s.rng.rnd(1) + 3);
    };
    std::uint32_t asked = 0;
    std::vector<int> stages;
    env.human_choice = [&](const ColonyChoice& q) {
        stages.push_back(q.stage);
        asked = s.rng.seed();
        CHECK(q.bombs == 4);
        return 2;
    };
    env.human_bombing = [&](const ColonyChoice& q, const ColonyBombing& bombing) {
        stages.push_back(q.stage);
        CHECK(s.rng.seed() == asked);
        CHECK(q.bombs == 4);
        CHECK(bombing.hits == 4);
        CHECK(bombing.drop() == 3);
        const ColonyPopupView view = colony_popup_view(s, q, bombing.record);
        CHECK(view.population == 2);
        return -1;  // the other hits are lost
    };
    const CampaignCombatEnv combat;
    ColonyAttack attack(s, attack_rules(), env, combat, 6, 0);
    BattlePresence presence;
    presence.player.resize(6);
    presence.nonplayer.resize(6);
    presence.needs.resize(6);
    attack.run({0}, 1, kColony, presence, kStar);
    CHECK(stages == std::vector<int>{1, 2});
    CHECK(s.colonies.u8(kColony, 0xA) == 2);
}

TEST_CASE("colony attack: a star buys peace only when the campaign allows it (#2590)", "[sim][colony][campaign]") {
    for (const int until : {0, 35010, 35011}) {
        CAPTURE(until);
        EconomyState s = world(1);
        s.difficulty = 3;
        ship(s, 0, 0, 0, 1);
        s.players.w16(1, 0x29, 0xFFFF);
        s.players.w8_of(0, dip::kTreaty, 1, 6);
        s.players.w8_of(1, dip::kTreaty, 0, 6);
        for (const int star : {kStar, kStar + 1}) {
            s.stars.set_mask(star, 0x38, 1 << 1);
            s.stars.w8_of(star, 0x67, 0, -1);
            s.stars.w8_of(star, 0x67, 1, -1);
        }
        if (until != 0) {  // Classic has no marks.
            lock_treaty(s.players, 0, 1, static_cast<std::uint32_t>(until));
        }
        ColonyAttackEnv env;
        env.stardate = 35010;
        env.range_ok = [](int, int, int) { return true; };
        env.tactical_bombardment = [](const std::vector<int>&, int, BombRecord& rec) { rec[3] = 2; };
        int peace = 0;
        env.make_peace = [&](int, int) { ++peace; };
        const CampaignCombatEnv combat;
        ColonyAttack attack(s, attack_rules(), env, combat, 6, 0);
        BattlePresence presence;
        presence.player.resize(6);
        attack.run({0}, 1, kColony, presence, kStar);
        const bool locked = until > env.stardate;
        CHECK(peace == (locked ? 0 : 1));
        CHECK(s.stars.i8_of(kStar, 0x67, 1) == (locked ? -1 : layout_of(s.players).handed_over(0)));
        CHECK(s.colonies.i8(kColony, 0) == (locked ? -1 : 1));  // the bombs fall during the lock
    }
}

// The clips of #260: only a human who owns (monster) or chooses (destroy) the colony sees them.
namespace {
// Bombs the colony and returns the clips that would play.
std::vector<std::string> clips_of_bombing(EconomyState& s, int attacker_ship_owner, int defender_control) {
    s.players.w8(1, 0x28, static_cast<std::uint8_t>(defender_control));
    ship(s, 0, attacker_ship_owner, 0, 1);
    ColonyAttackEnv env;
    env.tactical_bombardment = [&s](const std::vector<int>&, int, BombRecord& rec) {
        rec[3] = static_cast<std::uint8_t>(s.rng.rnd(1) + 3);
    };
    env.human_choice = [](const ColonyChoice&) { return 1; };  // destroy
    std::vector<std::string> clips;
    env.screen = [&clips](const char* what, int, int) { clips.emplace_back(what); };
    const CampaignCombatEnv combat;
    ColonyAttack attack(s, attack_rules(), env, combat, 6, 0);
    BattlePresence presence;
    presence.player.resize(6);
    presence.nonplayer.resize(6);
    presence.needs.resize(6);
    attack.run({0}, 1, kColony, presence, kStar);
    return clips;
}
}  // namespace

TEST_CASE("colony attack: the destroy film is asked for only when a human destroys the planet", "[sim][colony]") {
    EconomyState human = world(3);
    human.players.w8(0, 0x28, 0x64);
    const auto yes = clips_of_bombing(human, 0, 0);
    CHECK(std::ranges::count(yes, "planet_destroyed_clip") == 1);
    EconomyState computer = world(3);  // both empires are computer-controlled: no choice, no film
    const auto no = clips_of_bombing(computer, 0, 0);
    CHECK(std::ranges::count(no, "planet_destroyed_clip") == 0);
}

TEST_CASE("colony attack: a computer player's weapon destroys the planet only with the rule (#1499)", "[sim][colony]") {
    constexpr int kSecond = 6, kConverter = 0x26, kSpecialOfPlanet = 0xF, kSpecialOfStar = 0x28, kStarMask = 0x38;
    struct Seen {
        EconomyState s{};
        std::vector<std::string> clips{};
        std::vector<std::array<int, 3>> told{};
        int seer = -1;
    };
    // Empire 0 (a computer player) with the weapon at the only star of empire 1, which owns two colonies there.
    const auto attack = [&](bool rule, int defender_control) {
        auto out = std::make_unique<Seen>();
        out->s = world(3);
        EconomyState& s = out->s;
        s.players.w8(1, 0x28, static_cast<std::uint8_t>(defender_control));
        s.planets.w8(kPlanet, 4, 3);
        s.planets.w8(kPlanet, kSpecialOfPlanet, 5);
        s.stars.w8(kStar, kSpecialOfStar, 5);
        s.stars.w8(kStar, kStarMask, 1 << 1);
        s.stars.w16(kStar, 0x4A + 2, kSecond);
        s.planets.w16(kSecond, 0, 1);
        s.planets.w8(kSecond, 2, kStar);
        s.planets.w8(kSecond, 4, 3);
        for (int k = 0; k < s.colonies.record_size(); ++k) {
            s.colonies.w8(1, k, s.colonies.u8(kColony, k));
        }
        s.colonies.w16(1, 2, kSecond);
        s.num_colonies = 2;
        ship(s, 0, 0, 0, 1);
        s.ships.w16(0, 0x1C, kConverter);
        CombatRules combat = rules().combat;
        combat.computer_destroys_planets = rule;
        ColonyAttackRules r = attack_rules();
        r.combat = &combat;
        ColonyAttackEnv env;
        env.screen = [&out](const char* what, int, int b) {
            out->clips.emplace_back(what);
            out->seer = b;
        };
        env.planet_destroyed = [&out](int planet, int owner, int attacker) {
            out->told.push_back({planet, owner, attacker});
        };
        const CampaignCombatEnv battle;
        ColonyAttack one(s, r, env, battle, 6, 0);
        BattlePresence presence;
        presence.player.resize(6);
        presence.nonplayer.resize(6);
        presence.needs.resize(6);
        one.run({0}, 1, kColony, presence, kStar);
        return out;
    };
    const auto off = attack(false, 0x64);
    const auto on = attack(true, 0x64);
    for (const Seen* one : {off.get(), on.get()}) {  // the colony is gone either way, its neighbour and the ship not
        CHECK(one->s.planets.u16(kPlanet, 0) == 0xFFFF);
        CHECK(one->s.colonies.i8(kColony, 0) == -1);
        CHECK(one->s.colonies.i8(1, 0) == 1);
        CHECK(one->s.planets.u8(kSecond, 4) == 3);
        CHECK(one->s.players.u16(1, 0x29) == kSecond);
        CHECK(one->s.ships.u8(0, 0x64) == 0);
    }
    CHECK(off->s.rng.seed() == on->s.rng.seed());
    CHECK(off->s.planets.u8(kPlanet, 4) == 3);  // the original: the planet stays with its find, nobody sees a film
    CHECK(off->s.planets.u8(kPlanet, kSpecialOfPlanet) == 5);
    CHECK(off->clips.empty());
    CHECK(off->told.empty());
    CHECK(on->s.planets.u8(kPlanet, 4) == 1);  // as when a human does it
    CHECK(on->s.planets.u8(kPlanet, kSpecialOfPlanet) == 0);
    CHECK(on->s.stars.u8(kStar, kSpecialOfStar) == 0);
    CHECK(on->clips == std::vector<std::string>{"planet_destroyed_clip"});
    CHECK(on->seer == 1);
    CHECK(on->told == std::vector<std::array<int, 3>>{{kPlanet, 1, 0}});
    const auto computers = attack(true, 0);  // between two computer players nobody looks on
    CHECK(computers->s.planets.u8(kPlanet, 4) == 1);
    CHECK(computers->clips.empty());
}

TEST_CASE("colony attack: the monster film is asked for only when it bombs a human colony", "[sim][colony]") {
    EconomyState human = world(3);
    const auto yes = clips_of_bombing(human, 10, 0x64);
    CHECK(std::ranges::count(yes, "monster_clip") == 1);
    CHECK(std::ranges::count(yes, "planet_destroyed_clip") == 0);
    EconomyState computer = world(3);
    const auto no = clips_of_bombing(computer, 10, 0);
    CHECK(std::ranges::count(no, "monster_clip") == 0);
}

TEST_CASE("colony attack: a human is told what he captured, after an invasion and after mind control (#1196)",
          "[sim][colony]") {
    // 3 = invade, 4 = mind control, 0 = the attacker is a computer player, who is told nothing.
    for (const int choice : {3, 4, 0}) {
        int told = 0;
        for (std::uint32_t seed = 1; seed < 40; ++seed) {
            INFO("choice " << choice << ", seed " << seed);
            EconomyState s = world(2);
            s.rng.set_seed(seed * 2654435761U);
            s.players.w8(0, 0x28, choice == 0 ? 0 : 0x64);
            s.players.w8(0, 0x8B8, choice == 4 ? 1 : 0);
            for (int b = 10; b < 40; ++b) {
                s.colonies.w8(kColony, 0x136 + b, 1);  // much to learn from
            }
            for (int i = 0; i < 8; ++i) {
                ship(s, i, 0, 2, 0);
            }
            ship(s, 8, 0, 0, 2);
            ColonyAttackEnv env;
            env.may_get_tech = [](int, int) { return true; };
            std::vector<int> gained;
            env.gain_tech = [&gained](int player, int app) {
                CHECK(player == 0);
                gained.push_back(app);
            };
            env.human_choice = [choice](const ColonyChoice&) { return choice; };
            std::vector<int> shown;
            int scenes = 0;
            env.techs_replay = [&](int colony, int attacker, const InvasionResult& r) {
                CHECK(colony == kColony);
                CHECK(attacker == 0);
                shown.assign(r.techs.begin(), r.techs.begin() + r.tech_count);
            };
            env.screen = [&scenes](const char* what, int, int) {
                scenes += std::string{what} == "captured_tech" ? 1 : 0;
            };
            const CampaignCombatEnv combat;
            ColonyAttack attack(s, attack_rules(), env, combat, 6, 0);
            BattlePresence presence;
            presence.player.resize(6);
            presence.nonplayer.resize(6);
            presence.needs.resize(6);
            attack.run({0, 1, 2, 3, 4, 5, 6, 7, 8}, 9, kColony, presence, kStar);
            const bool human = choice != 0;
            CHECK(scenes == (human && !gained.empty() ? 1 : 0));  // one scene for all of them
            CHECK(shown == (human ? gained : std::vector<int>{}));
            told += gained.empty() ? 0 : 1;
        }
        CHECK(told > 0);
    }
}

TEST_CASE("colony popup: its contents and buttons", "[sim][colony]") {
    EconomyState s = world(3);
    s.colonies.w8(kColony, 0x136 + 5, 1);
    s.colonies.w8(kColony, 0x136 + 0x1C, 1);
    s.colonies.w8(kColony, 0x136 + 0x18, 1);
    s.players.w8(1, 0x12F, 3);
    s.players.w8(1, 0x25, 6);
    ColonyChoice q;
    q.colony = kColony;
    q.attacker = 0;
    q.bombs = 12;
    q.defenders = {2, 3, 0, 0};
    ColonyPopupView v = colony_popup_view(s, q);
    CHECK(v.planet == kPlanet);
    CHECK(v.planet_size == 2);
    CHECK(v.place == 1);
    CHECK(v.buildings == 3);
    CHECK(v.shield == 0x18);  // the better one of the two
    CHECK(v.defender.race == 6);
    CHECK(v.defender.better_tanks);
    CHECK_FALSE(v.defender.better_infantry);
    BombRecord rec{};
    rec[8] = 1;
    rec[0xA] = 2;
    CHECK(colony_popup_view(s, q, &rec).defender.counts == std::array<int, 4>{0, 2, 0, 0});

    using B = ColonyPopupButton;
    const auto list = [](const ColonyPopupButtons& b) {
        return std::vector<B>(b.list.begin(), b.list.begin() + b.count);
    };
    CHECK(list(colony_popup_buttons(v, nullptr)) == std::vector<B>{B::cancel, B::bomb});
    v.attacker.counts[1] = 4;
    v.mind_pick = true;
    v.converter = true;
    CHECK(list(colony_popup_buttons(v, nullptr)) ==
          std::vector<B>{B::cancel, B::bomb, B::invade, B::mind_control, B::destroy});
    BombingState state = BombingState::falling;
    v.mind_pick = v.converter = false;
    CHECK(list(colony_popup_buttons(v, &state)) == std::vector<B>{B::cancel, B::halt, B::drop_all, B::invade});
    state = BombingState::halted;
    CHECK(list(colony_popup_buttons(v, &state)) == std::vector<B>{B::cancel, B::bomb, B::drop_all, B::invade});
    state = BombingState::finished;
    CHECK(list(colony_popup_buttons(v, &state)) == std::vector<B>{B::cancel, B::invade});
    v.population = 0;
    CHECK(list(colony_popup_buttons(v, &state)) == std::vector<B>{B::cancel});
}

TEST_CASE("colony loss: the count of captured people does not begin again in the Remake (#2183)",
          "[sim][colony][limits]") {
    constexpr int kCaptured = 0x202, kPopulation = 0x0A;
    for (const bool remake : {false, true}) {
        INFO("remake " << remake);
        CombatRules combat = rules().combat;
        combat.whole_numbers = remake;
        ColonyAttackRules r = attack_rules();
        r.combat = &combat;
        const ColonyAttackEnv env;
        for (const int before : {100, 65534}) {
            EconomyState s = world(8);
            s.players.w16(0, kCaptured, before);
            ColonyLoss(s, r, env).change_owner(kColony, 0, nullptr);
            const int people = s.colonies.u8(kColony, kPopulation);  // as many as find room under the new owner
            REQUIRE(people > 1);
            const int sum = before + people;
            CHECK(s.players.u16(0, kCaptured) == (sum <= 65535 ? sum : remake ? 65535 : sum - 65536));
        }
    }
}

TEST_CASE("colony loss: conquered pops rise for their own empire and can take the colony (#192)", "[sim][colony]") {
    constexpr std::uint32_t kConquered = 0x400;
    constexpr int kIntegration = 0x12F, kPops = 8;
    const auto captive = [] {
        EconomyState s = world(kPops);
        for (int k = 0; k < kPops; ++k) {
            s.colonies.w32(kColony, 0xC + 4 * k, kConquered);  // race 0, conquered by empire 1
        }
        return s;
    };
    int risings = 0;
    int won = 0;
    for (std::uint32_t seed = 1; seed < 400; ++seed) {
        EconomyState s = captive();
        s.rng.set_seed(seed * 2654435761U);
        ColonyAttackEnv env;
        bool rose = false;
        bool victory = false;
        env.rising = [&](int colony, int rebels, int fighters, bool w, int, int) {
            CHECK(colony == kColony);
            CHECK(rebels == 0);
            CHECK(fighters >= 1);
            CHECK(fighters <= kPops);
            rose = true;
            victory = w;
        };
        ColonyLoss loss(s, attack_rules(), env);
        loss.rising(kColony);
        risings += rose ? 1 : 0;
        won += victory ? 1 : 0;
        CHECK(s.colonies.i8(kColony, 0) == (victory ? 0 : 1));
        if (victory) {
            CHECK(s.colonies.u16(kColony, 0x123) == 0xFFD7);
        }
    }
    // 10 per mille and pop, doubled while the integration counter is 0: 160 of 1000.
    CHECK(risings > 35);
    CHECK(risings < 100);
    CHECK(won > 0);

    const auto draws = [](EconomyState& s) {
        std::vector<Draw> log;
        s.rng.set_log(&log);
        ColonyAttackEnv env;
        ColonyLoss loss(s, attack_rules(), env);
        loss.rising(kColony);
        s.rng.set_log(nullptr);
        return log.size();
    };
    EconomyState loyal = world(kPops);
    CHECK(draws(loyal) == 0);  // no conquered pops: no roll
    EconomyState settled = captive();
    settled.colonies.w8(kColony, kIntegration, 4);
    CHECK(draws(settled) == 0);
    EconomyState gone = captive();
    gone.players.w8(0, 0x24, 1);  // the old empire is gone
    CHECK(draws(gone) == 0);
}

TEST_CASE("colony loss: bombs on a colony above 255 hit that one, not the one with its low byte (#1382)",
          "[sim][colony]") {
    EconomyState near = world(8);
    near.colonies.w16(kColony, 0x130, 3);
    near.colonies.w8(kColony, 0x136 + 7, 1);
    EconomyState away = far_colony(near);
    const EconomyState before = away;
    const auto drop = [](EconomyState& s, int colony) {
        BombRecord rec{};
        set_bombed_colony(rec, colony);
        rec[2] = 1;
        rec[3] = 6;  // bombs
        ColonyAttackEnv env;
        ColonyLoss loss(s, attack_rules(), env);
        loss.apply_bomb_hits(rec);
        CHECK(bombed_colony(rec) == colony);
        return rec;
    };
    const BombRecord a = drop(near, kColony);
    const BombRecord b = drop(away, kFar);
    CHECK(std::equal(a.begin() + 2, a.begin() + kOldBombRecord, b.begin() + 2));
    CHECK_FALSE(same_record(before.colonies, kFar, away.colonies, kFar));
    CHECK(same_record(near.colonies, kColony, away.colonies, kFar));
    CHECK(same_record(before.colonies, kFar & 0xFF, away.colonies, kFar & 0xFF));
    CHECK(near.rng.seed() == away.rng.seed());
    CHECK(away.colonies.faults() == 0);
}

TEST_CASE("colony attack: a colony bombed away by a computer player or a monster counts no more (#1829)",
          "[sim][colony]") {
    constexpr int kConverter = 0x26, kCount = kBattlePresenceBytes + 7;  // empire 1's colonies at the star
    for (const int attacker : {0, 10}) {
        for (const bool repaired : {false, true}) {
            CAPTURE(attacker, repaired);
            EconomyState s = world(1);
            s.stars.w8(kStar, 0x38, 1 << 1);  // empire 1's only star: the weapon is used on it
            ship(s, 0, attacker, 0, 1);
            if (attacker == 0) {
                s.ships.w16(0, 0x1C, kConverter);
            }
            CombatRules combat = rules().combat;
            combat.fix_lost_colony_retreat = repaired;
            ColonyAttackRules r = attack_rules();
            r.combat = &combat;
            ColonyAttackEnv env;
            env.tactical_bombardment = [](const std::vector<int>&, int, BombRecord& rec) { rec[3] = 40; };
            const CampaignCombatEnv battle;
            ColonyAttack attack(s, r, env, battle, 6, 0);
            BattlePresence presence;
            presence.player.resize(6);
            presence.nonplayer.resize(6);
            presence.needs.resize(6);
            presence.player[kStar][kCount] = 2;
            attack.run({0}, 1, kColony, presence, kStar);
            REQUIRE(s.colonies.i8(kColony, 0) == -1);  // gone
            CHECK(presence.player[kStar][kCount] == (repaired ? 1 : 2));
        }
    }
}

// What the rules pages of the website say about bombs and ground battle (#2329).
TEST_CASE("rules pages: biological weapons can empty a colony that keeps its buildings", "[sim][colony]") {
    constexpr int kBuilding = 0x136 + 3;
    EconomyState s = world(1);
    s.colonies.w8(kColony, kBuilding, 1);
    ColonyAttackEnv env;
    ColonyLoss loss(s, attack_rules(), env);
    BombRecord rec{};
    rec[0] = 0;
    rec[1] = kColony;
    loss.biological_hit(kColony, rec);
    CHECK(s.colonies.u8(kColony, 0xA) == 0);
    CHECK(s.colonies.i8(kColony, 0) == 1);  // the empty colony stays with its owner
    CHECK(rec[0x42] == 0);

    // The buildings fall one by one; with the last one the colony is given up.
    Economy econ(s, rules().economy);
    bool given_up = false;
    for (int turn = 0; turn < 500 && !given_up; ++turn) {
        s.effects.clear();
        econ.apply_colony_changes(kColony, false);
        for (const auto& e : s.effects) {
            if (e.kind == EffectKind::remove_building) {
                s.colonies.w8(e.colony, 0x136 + e.value, 0);
            }
            given_up = given_up || e.kind == EffectKind::destroy_colony;
        }
        CHECK((given_up || s.colonies.i8(kColony, 0) == 1));
    }
    CHECK(given_up);
    CHECK(s.colonies.u8(kColony, kBuilding) == 0);
}

TEST_CASE("rules pages: a colony that changes hands loses both barracks and the building for new citizens",
          "[sim][colony]") {
    constexpr int kBuildings = 0x136;
    EconomyState s = world(3);
    for (const int b : {1, 2, 3, 22}) {
        s.colonies.w8(kColony, kBuildings + b, 1);
    }
    ColonyAttackEnv env;
    ColonyLoss loss(s, attack_rules(), env);
    loss.change_owner(kColony, 0, nullptr);
    CHECK(s.colonies.i8(kColony, 0) == 0);
    CHECK(s.colonies.u8(kColony, kBuildings + 1) == 0);
    CHECK(s.colonies.u8(kColony, kBuildings + 2) == 0);
    CHECK(s.colonies.u8(kColony, kBuildings + 22) == 0);
    CHECK(s.colonies.u8(kColony, kBuildings + 3) == 1);  // every other building stays
}

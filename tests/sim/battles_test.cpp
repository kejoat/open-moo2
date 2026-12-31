// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tests of the battle search of turn step 25 (issue #187 part 4) on synthetic states with stand-in estimates: who
// attacks whom, which battle routine runs, the withdrawal afterwards and the tech lookups of the auto-resolve loader.
// No game data; the parity with the original is in battles_played_test.cpp (data-gated).
#include "openmoo2/sim/battles.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

using namespace openmoo2::sim;

namespace {

constexpr int kStar = 3;

// Two empires (0 human or not, 1 a computer empire), star 3 with a colony of empire 1 on planet 7.
EconomyState two_empires(bool human0) {
    EconomyState s;
    s.rng.set_seed(0x13579BDFU);
    s.num_players = 2;
    for (int i = 0; i < kShipSlotCount; ++i) {
        s.ships.w8(i, 0x64, 5);
        s.ships.w16(i, 0x65, 0xFFFF);
    }
    for (int c = 0; c < kColonySlotCount; ++c) {
        s.colonies.w8(c, 0, 0xFF);
        s.colonies.w16(c, 2, 0xFFFF);
    }
    for (int st = 0; st < 8; ++st) {
        for (int k = 0; k < 5; ++k) {
            s.stars.w16(st, 0x4A + 2 * k, 0xFFFF);
        }
    }
    s.players.w8(0, 0x28, human0 ? 100 : 0);
    s.players.w8(1, 0x28, 0);
    s.players.w16(0, 0x7C7, 0xFFFF);
    s.players.w16(1, 0x7C7, 0xFFFF);
    s.players.w8(0, 0x627 + 1, 5);  // at war both ways
    s.players.w8(1, 0x627 + 0, 5);
    s.stars.w16(kStar, 0x4A, 7);
    s.planets.w16(7, 0, 0);  // colony 0
    s.planets.w8(7, 2, kStar);
    s.colonies.w8(0, 0, 1);
    s.colonies.w16(0, 2, 7);
    s.num_colonies = 1;
    return s;
}

// Puts a warship of an owner at a star.
void warship(EconomyState& s, int i, int owner, int star) {
    s.ships.w8(i, 0x63, owner);
    s.ships.w8(i, 0x64, 0);
    s.ships.w16(i, 0x65, star);
    s.ships.w8(i, 0x11, 0);
    s.num_ships = std::max(s.num_ships, i + 1);
}

}  // namespace

TEST_CASE("battles: a computer empire attacks a colony it can beat; the defenders withdraw", "[sim][battles]") {
    EconomyState s = two_empires(false);
    warship(s, 0, 0, kStar);  // empire 0 at the colony star of empire 1
    warship(s, 1, 0, kStar);
    warship(s, 2, 1, kStar);
    std::vector<BattleFight> fights;
    int beaten = 0;
    BattleEnv env;
    env.strength = [](int ship, int) { return ship < 2 ? 100 : 30; };
    env.bomb_strengths = [](int) { return std::array<int, 4>{50, 50, 50, 50}; };
    env.colony_value = [](int, int) { return 10; };
    env.strategic = [&fights](const BattleFight& f) {
        fights.push_back(f);
        return 1;  // the attacker wins
    };
    int tactical = 0;
    env.tactical = [&tactical](BattleFight&) {
        ++tactical;
        return 0;
    };
    env.colony_beaten = [&beaten](const std::vector<int>&, int colony, BattlePresence&, int) {
        CHECK(colony == 0);
        ++beaten;
    };
    BattleSearch bs(s, 8, 0, 0, env);  // Tactical Combat on: still the auto-resolve battle
    bs.run();
    REQUIRE(fights.size() == 1);
    CHECK(fights[0].attacker == 0);
    CHECK(fights[0].defender == 1);
    CHECK(fights[0].colony == 0);  // the colony's own side is no fleet target while it has a colony at the star
    CHECK(fights[0].fa == std::vector<int>{0, 1});
    CHECK(fights[0].fd == std::vector<int>{2});
    CHECK(s.ships.u8(2, 0x64) == 9);  // one colony there and it was the target: the defenders withdraw
    CHECK(s.ships.u8(0, 0x64) == 0);
    CHECK(beaten == 1);
    CHECK(tactical == 0);  // no tactical battle between computer empires
    CHECK(bs.battles == 1);
}

// What opt.combat.auto_may_retreat asks for: another colony than the one that is attacked (#707).
TEST_CASE("battles: a tactical battle knows which empire has another colony", "[sim][battles]") {
    for (const bool attacker_has : {false, true}) {
        for (const bool defender_has : {false, true}) {
            CAPTURE(attacker_has, defender_has);
            EconomyState s = two_empires(false);
            s.players.w8(1, 0x28, 100);  // a person's colony is attacked
            warship(s, 0, 0, kStar);
            warship(s, 1, 1, kStar);
            const auto colony = [&s](int owner) {
                s.colonies.w8(s.num_colonies, 0, owner);
                s.colonies.w16(s.num_colonies++, 2, 20 + owner);
            };
            if (attacker_has) {
                colony(0);
            }
            if (defender_has) {
                colony(1);
            }
            std::vector<BattleFight> fights;
            BattleEnv env;
            env.strength = [](int ship, int) { return ship == 0 ? 100 : 30; };
            env.bomb_strengths = [](int) { return std::array<int, 4>{50, 50, 50, 50}; };
            env.colony_value = [](int, int) { return 10; };
            env.tactical = [&fights](BattleFight& f) {
                fights.push_back(f);
                return 1;
            };
            BattleSearch bs(s, 8, 0, 0, env);
            bs.run();
            REQUIRE_FALSE(fights.empty());
            const BattleFight& f = fights.front();
            REQUIRE(f.colony == 0);
            REQUIRE(f.attacker == 0);
            CHECK(f.refuge == std::array<bool, 2>{attacker_has, defender_has});
        }
    }
}

// While a hyperspace flux runs a beaten side loses the ships that withdraw, so AUTO has nowhere to go (#1246).
TEST_CASE("battles: a hyperspace flux leaves the ships on AUTO no way out", "[sim][battles]") {
    for (const bool flux : {false, true}) {
        for (const bool fast : {false, true}) {
            for (const bool stays : {false, true}) {  // the defender has a second colony at the same star
                CAPTURE(flux, fast, stays);
                EconomyState s = two_empires(false);
                s.players.w8(1, 0x28, 100);
                warship(s, 0, 0, kStar);
                warship(s, 1, 1, kStar);
                for (const int owner : {0, 1}) {
                    s.players.w8(owner, 0x8BC, fast ? 1 : 0);
                    s.colonies.w8(s.num_colonies, 0, owner);
                    s.colonies.w16(s.num_colonies++, 2, 20 + owner);
                    s.planets.w8(20 + owner, 2, owner == 1 && stays ? kStar : 6);
                }
                if (stays) {
                    s.stars.w16(kStar, 0x4A + 2, 21);
                    s.planets.w16(21, 0, 2);
                }
                std::vector<BattleFight> fights;
                BattleEnv env;
                env.strength = [](int ship, int) { return ship == 0 ? 100 : 30; };
                env.bomb_strengths = [](int) { return std::array<int, 4>{50, 50, 50, 50}; };
                env.colony_value = [](int, int) { return 10; };
                env.flux_running = [flux] { return flux; };
                env.tactical = [&fights](BattleFight& f) {
                    fights.push_back(f);
                    return 1;
                };
                BattleSearch bs(s, 8, 0, 0, env);
                bs.run();
                REQUIRE_FALSE(fights.empty());
                CHECK(fights.front().refuge == std::array<bool, 2>{!flux || fast, !flux || fast || stays});
            }
        }
    }
}

TEST_CASE("battles: a beaten side without a colony at the star withdraws, transports are lost", "[sim][battles]") {
    EconomyState s = two_empires(false);
    s.players.w8(1, 0x627 + 0, 0);  // empire 1 has no treaty and a peaceful personality: it does not attack
    s.players.w8(1, 0x27, 4);
    s.players.w8(0, 0x27, 0);
    warship(s, 0, 0, 5);
    warship(s, 1, 1, 5);
    warship(s, 2, 1, 5);
    s.ships.w8(2, 0x11, 2);  // a transport
    std::vector<int> removed;
    BattleEnv env;
    env.strength = [](int ship, int) { return ship == 0 ? 50 : 10; };
    env.strategic = [](const BattleFight&) { return 2; };
    env.remove_ship = [&removed](int ship) { removed.push_back(ship); };
    BattleSearch bs(s, 8, 1, 0, env);
    bs.run();
    CHECK(bs.battles == 1);
    // Empire 1 had a warship: it withdraws (mode 9) with the transport, nothing is destroyed.
    CHECK(s.ships.u8(1, 0x64) == 9);
    CHECK(s.ships.u8(2, 0x64) == 9);
    CHECK(removed.empty());
}

TEST_CASE("battles: ships without a warship are lost when the battle destroys the colony they guard",
          "[sim][battles]") {
    for (const bool destroyed : {true, false}) {
        EconomyState s = two_empires(true);
        s.players.w8(0, 0x28, 0);  // the human is the defender
        s.players.w8(1, 0x28, 100);
        warship(s, 0, 0, kStar);
        warship(s, 1, 1, kStar);
        s.ships.w8(1, 0x11, 4);  // an outpost ship
        std::vector<int> removed, told;
        BattleEnv env;
        env.strength = [](int ship, int) { return ship == 0 ? 100 : 1; };
        env.bomb_strengths = [](int) { return std::array<int, 4>{50, 50, 50, 50}; };
        env.colony_value = [](int, int) { return 10; };
        env.strategic = [&s, destroyed](const BattleFight& f) {
            if (destroyed) {  // as ColonyLoss::destroy_colony leaves them
                s.planets.w16(s.colonies.i16(f.colony, 2), 0, 0xFFFF);
                s.colonies.w8(f.colony, 0, 0xFF);
            }
            return 1;
        };
        env.remove_ship = [&removed](int ship) { removed.push_back(ship); };
        env.noncombat_lost = [&told, &removed](int owner) {
            CHECK(removed.empty());
            told.push_back(owner);
        };
        BattleSearch bs(s, 8, 1, 0, env);
        bs.run();
        CHECK(bs.battles == 1);
        CHECK(removed == (destroyed ? std::vector<int>{1} : std::vector<int>{}));
        CHECK(told == (destroyed ? std::vector<int>{1} : std::vector<int>{}));
        CHECK(s.ships.u8(1, 0x64) == (destroyed ? 0 : 9));  // else it withdraws
    }
}

// The colony goes in the battle and its last warship gets away: 1.31 still counts the colony (#1629).
TEST_CASE("battles: ships leave the star when the battle has destroyed their last colony there", "[sim][battles]") {
    for (const bool fix : {false, true}) {
        for (const bool second : {false, true}) {    // the side has another colony at this star
            for (const bool flux : {false, true}) {  // the ways between the stars are closed
                for (const int result : {1, -1}) {
                    CAPTURE(fix, second, flux, result);
                    EconomyState s = two_empires(true);
                    s.players.w8(0, 0x28, 0);
                    s.players.w8(1, 0x28, 0);
                    warship(s, 0, 0, kStar);
                    warship(s, 1, 1, kStar);
                    int colony = -1;
                    for (int c = 0; c < s.num_colonies; ++c) {
                        colony = s.colonies.i8(c, 0) == 1 ? c : colony;
                    }
                    REQUIRE(colony >= 0);
                    const int planet = s.colonies.i16(colony, 2);
                    if (second) {
                        s.colonies.w8(s.num_colonies, 0, 1);
                        s.colonies.w16(s.num_colonies, 2, 30);
                        s.planets.w8(30, 2, kStar);
                        s.planets.w16(30, 0, s.num_colonies++);
                    }
                    std::vector<int> removed;
                    int fights = 0;
                    BattleEnv env;
                    env.strength = [](int, int) { return 100; };
                    env.bomb_strengths = [](int) { return std::array<int, 4>{50, 50, 50, 50}; };
                    env.colony_value = [](int, int) { return 10; };
                    env.flux_running = [flux] { return flux; };
                    env.strategic = [&](const BattleFight& f) {
                        ++fights;
                        CHECK(f.colony == colony);
                        s.planets.w16(planet, 0, 0xFFFF);  // as ColonyLoss::destroy_colony leaves them
                        s.colonies.w8(colony, 0, 0xFF);
                        return result;
                    };
                    env.remove_ship = [&](int ship) {
                        removed.push_back(ship);
                        s.ships.w8(ship, 0x64, 5);
                    };
                    BattleSearch bs(s, 8, 1, 0, env);
                    bs.fix_lost_colony_retreat = fix;
                    bs.build_presence();
                    const int before = bs.presence.at(kStar, 1, 7);
                    REQUIRE(before == (second ? 2 : 1));
                    bs.one_battle(kStar, 0, -1, planet, 0);
                    CHECK(fights == 1);
                    CHECK(bs.presence.at(kStar, 1, 7) == before - (fix ? 1 : 0));
                    // The loser of a star without a colony there leaves it, or is lost in the flux.
                    const bool leaves = result > 0 && fix && !second;
                    CHECK((s.ships.u8(1, 0x64) == 9) == (leaves && !flux));
                    CHECK((std::ranges::count(removed, 1) == 1) == (leaves && flux));
                    CHECK((bs.presence.at(kStar, 1, 6) == 0) == leaves);
                }
            }
        }
    }
}

TEST_CASE("battles: a human attacker chooses through the hook; declining marks the star", "[sim][battles]") {
    EconomyState s = two_empires(true);
    warship(s, 0, 0, 5);
    warship(s, 1, 1, 5);
    int asked = 0;
    BattleEnv env;
    env.human_target = [&asked](int star, int human) {
        ++asked;
        CHECK(star == 5);
        CHECK(human == 0);
        return std::pair<int, int>{-1, -1};
    };
    env.strength = [](int, int) { return 0; };  // the computer empire does not attack (equal strengths, no coin)
    s.players.w8(1, 0x27, 4);
    PerEmpire<std::uint8_t> interesting{};
    BattleSearch bs(s, 8, 1, 0, env);
    bs.interesting = &interesting;
    bs.run();
    CHECK(asked == 1);
    CHECK(((s.stars.u8(5, 0x36) >> 0) & 1) == 1);  // declined: not asked again until a battle there
    CHECK(((s.stars.u8(5, 0x33) >> 0) & 1) == 1);
    CHECK(interesting[0] == 1);
    CHECK(bs.battles == 0);
}

TEST_CASE("battles: a human fleet at the extra star attacks without a question", "[sim][battles]") {
    EconomyState s = two_empires(true);
    warship(s, 0, 0, 8);
    std::vector<BattleFight> fights;
    int asked = 0;
    BattleEnv hooks;
    hooks.human_target = [&asked](int, int) {
        ++asked;
        return std::pair<int, int>{-1, -1};
    };
    hooks.strategic = [&fights](const BattleFight& f) {
        fights.push_back(f);
        return -1;
    };
    BattleSearch bs(s, 8, 1, 0, hooks);
    bs.run();
    CHECK(asked == 0);
    REQUIRE(fights.size() == 1);
    CHECK(fights[0].defender == 8);
    CHECK(fights[0].star == 8);
    CHECK(fights[0].colony == -1);
}

TEST_CASE("battles: empires without a colony are eliminated, the last attacker byte is reset", "[sim][battles]") {
    EconomyState s = two_empires(false);
    s.players.w8(0, 0x204, 1);
    s.players.w8(1, 0x204, 0);
    std::vector<int> gone;
    BattleEnv env;
    env.eliminate = [&gone](int e) { gone.push_back(e); };
    BattleSearch bs(s, 8, 1, 0, env);
    bs.eliminated_players();
    CHECK(gone == std::vector<int>{0});  // empire 0 has no colony
    CHECK(s.players.u8(0, 0x204) == 0xFF);
    CHECK(s.players.u8(1, 0x204) == 0xFF);
}

TEST_CASE("battles: a paid monster leaves the human's colony; without money or another star it attacks",
          "[sim][battles]") {
    struct Try {
        int treasury, answer;
        bool paid;
    };
    for (const Try t : {Try{500, 5, true}, Try{499, 5, false}, Try{900, kStar, false}, Try{900, -1, false}}) {
        EconomyState s = two_empires(false);
        s.players.w8(1, 0x28, 100);  // the owner of the colony is the human
        s.players.w32(1, 0x32, static_cast<std::uint32_t>(t.treasury));
        warship(s, 0, kLayout8.code(kPayingMonster), kStar);
        warship(s, 1, kLayout8.code(kPayingMonster), kStar);
        std::vector<std::pair<int, int>> sent;
        int asked = 0, fights = 0;
        BattleEnv env;
        env.monster_popup = [&](int human, int star) {
            ++asked;
            CHECK(human == 1);
            CHECK(star == kStar);
            return t.answer;
        };
        env.send_ship = [&](int ship, int star) { sent.emplace_back(ship, star); };
        const auto fight = [&fights](const BattleFight&) {
            ++fights;
            return -1;
        };
        env.strategic = fight;
        env.tactical = fight;
        BattleSearch bs(s, 8, 1, 0, env);
        bs.run();
        INFO("treasury " << t.treasury << ", answer " << t.answer);
        CHECK(asked == 1);
        CHECK(fights == (t.paid ? 0 : 1));
        CHECK(sent == (t.paid ? std::vector<std::pair<int, int>>{{0, t.answer}} : std::vector<std::pair<int, int>>{}));
        CHECK(s.players.u32(1, 0x32) == static_cast<std::uint32_t>(t.paid ? t.treasury - 500 : t.treasury));
    }
}

TEST_CASE("battles: a computer empire that attacks as planned says why, before the popup (#870)", "[sim][battles]") {
    constexpr int kPlanet = 0x7C7, kReason = 0x7C9, kAgainst = 0x7CA, kHumanControl = 100;
    // The calls of the human's side, and the generator after the search with this answer of the scene.
    struct Seen {
        std::vector<std::string> calls{};
        std::uint32_t seed = 0;
        bool operator==(const Seen&) const = default;
    };
    const auto run = [](int against, int wordings, std::uint32_t* drawn) {
        EconomyState s = two_empires(false);
        s.players.w8(1, 0x28, kHumanControl);
        s.players.w16(0, kPlanet, 7);
        s.players.w8(0, kReason, 0x70);
        s.players.w8(0, kAgainst, against);
        warship(s, 0, 0, kStar);
        warship(s, 1, 0, kStar);
        Seen out;
        BattleEnv env;
        env.strength = [](int, int) { return 100; };
        env.bomb_strengths = [](int) { return std::array<int, 4>{50, 50, 50, 50}; };
        env.colony_value = [](int, int) { return 10; };
        env.speech = [&](int attacker, int defender, int message) {
            CHECK(attacker == 0);
            CHECK(defender == 1);
            CHECK(message == 0x70);
            out.calls.emplace_back("speech");
            if (drawn != nullptr) {
                Rng rng = s.rng;  // the tune, the text prepared, the text shown
                (void)rng.rnd(3);
                (void)rng.rnd(static_cast<std::uint32_t>(wordings));
                (void)rng.rnd(static_cast<std::uint32_t>(wordings));
                *drawn = rng.seed();
            }
            return wordings;
        };
        env.attacked = [&](int, int, int, int) {
            out.calls.emplace_back("popup");
            out.seed = s.rng.seed();
        };
        env.strategic = [&](const BattleFight&) {
            out.calls.emplace_back("battle");
            return -1;
        };
        BattleSearch bs(s, 8, 1, 0, env);
        bs.run();
        CHECK(s.players.i16(0, kPlanet) == -1);  // the plan is used up
        CHECK(s.players.i8(0, kAgainst) == -1);
        return out;
    };
    std::uint32_t drawn = 0;
    const Seen planned = run(1, 3, &drawn);
    CHECK(planned.calls == std::vector<std::string>{"speech", "popup", "battle"});
    CHECK(planned.seed == drawn);
    const Seen silent = run(1, 0, nullptr);  // nobody shows the scene: nothing is drawn
    CHECK(silent.calls == planned.calls);
    CHECK(silent.seed != planned.seed);
    // A second plan carries nobody's number: the original clears it with the first one and never writes it again.
    const Seen other = run(0xFF, 3, nullptr);
    CHECK(other.calls == std::vector<std::string>{"popup", "battle"});
    CHECK(other.seed == silent.seed);
}

// 1.31 gives the prize for every battle the guardian did not win, also when the rounds ran out and it still stands
// (#2111). Whoever attacks: the search lets the guardian do it, a test does it the other way round as well.
TEST_CASE("battles: the guardian's prize needs a beaten guardian with the repair", "[sim][battles][fixes]") {
    constexpr int kOrionMark = 0x1EF;
    for (const bool wide : {false, true}) {
        const int guardian = (wide ? kLayout13 : kLayout8).code(SpecialOwner::guardian);
        for (const bool fix : {false, true}) {
            for (const bool guardian_attacks : {true, false}) {
                for (const int result : {-1, 0, 1}) {
                    for (const bool falls : {false, true}) {
                        CAPTURE(wide, fix, guardian_attacks, result, falls);
                        EconomyState s = two_empires(true);
                        if (wide) {
                            s.players = RecordTable(wide::kPlayer, wide::kSlots);
                            s.num_players = 13;
                            s.players.w8(0, 0x28, 100);
                        }
                        warship(s, 0, 0, 0);
                        warship(s, 1, guardian, 0);
                        std::vector<int> prizes;
                        BattleEnv env;
                        env.strategic = [&](const BattleFight&) {
                            if (falls) {
                                s.ships.w8(1, 0x64, 5);
                            }
                            return result;
                        };
                        env.orion_leader = [&prizes](int empire) { prizes.push_back(empire); };
                        BattleSearch bs(s, 8, 1, 0, env);
                        bs.fix_guardian_must_fall = fix;
                        bs.build_presence();
                        bs.one_battle(0, guardian_attacks ? guardian : 0, guardian_attacks ? 0 : guardian, -1, 0);
                        // Undecided and the guardian gone: it fell in the last round of a battle worked out at once.
                        const bool last_round = !guardian_attacks && result == 0 && falls && fix;
                        const bool lost = guardian_attacks ? result <= 0 : result > 0 || last_round;
                        const bool prize = lost && (falls || !fix);
                        CHECK(prizes == (prize ? std::vector<int>{0} : std::vector<int>{}));
                        CHECK(s.players.u8(0, kOrionMark) == (prize ? 1 : 0));
                        if (last_round) {
                            CHECK(s.ships.u8(0, 0x64) == 0);  // it stays, as after every victory
                        }
                    }
                }
            }
        }
    }
}

TEST_CASE("battles: who falls together with the guardian gets no prize with the repair (#2111)",
          "[sim][battles][fixes]") {
    EconomyState s = two_empires(true);
    const int guardian = kLayout8.code(SpecialOwner::guardian);
    warship(s, 0, 0, 0);
    warship(s, 1, guardian, 0);
    int prizes = 0;
    BattleEnv env;
    env.strategic = [&s](const BattleFight&) {
        s.ships.w8(0, 0x64, 5);
        s.ships.w8(1, 0x64, 5);
        return 0;
    };
    env.orion_leader = [&prizes](int) { ++prizes; };
    BattleSearch bs(s, 8, 1, 0, env);
    bs.fix_guardian_must_fall = true;
    bs.build_presence();
    CHECK(bs.one_battle(0, 0, guardian, -1, 0) == 0);
    CHECK(prizes == 0);
}

TEST_CASE("battles: a planet lost before the fleet's own battle ends its secret plan with the repair (#2668)",
          "[sim][battles][fixes]") {
    constexpr int kPlan = 0x7C7, kAgainst = 0x7CA, kWait = 0x816;
    for (const bool fix : {false, true}) {
        for (const int holder : {1, 2, -1}) {  // the victim still, somebody else, nobody any more
            CAPTURE(fix, holder);
            EconomyState s = two_empires(false);
            s.num_players = 3;
            s.players.w16(2, kPlan, 0xFFFF);
            s.stars.w16(kStar, 0x4A + 2, 8);  // a second colony of empire 1 at the star
            s.planets.w16(8, 0, 1);
            s.planets.w8(8, 2, kStar);
            s.colonies.w8(1, 0, 1);
            s.colonies.w16(1, 2, 8);
            s.num_colonies = 2;
            if (holder == -1) {
                s.planets.w16(7, 0, 0xFFFF);
                s.colonies.w8(0, 0, 0xFF);
            } else {
                s.colonies.w8(0, 0, holder);
            }
            s.players.w16(0, kPlan, 7);
            s.players.w8(0, kAgainst, 1);
            s.players.w8(0, kWait, 9);
            warship(s, 0, 0, kStar);
            BattleEnv env;
            env.strength = [](int, int) { return 100; };
            env.bomb_strengths = [](int) { return std::array<int, 4>{50, 50, 50, 50}; };
            env.colony_value = [](int, int) { return 10; };
            BattleSearch bs(s, 8, 0, 0, env);
            bs.fix_plan_owner = fix;
            bs.build_presence();
            bs.collect_targets(kStar, 0);
            const auto choice = bs.ai_target(kStar, 0);
            const bool dropped = fix && holder != 1;
            CHECK(choice[2] == (dropped ? 0 : 1));  // whether its ruler appears and says why
            CHECK(choice[1] >= 0);                  // it attacks a colony of its enemy either way
            CHECK(s.players.i16(0, kPlan) == -1);
            CHECK(s.players.i8(0, kAgainst) == (dropped ? 1 : -1));
            CHECK(s.players.u8(0, kWait) == (dropped ? 9 : 0));
        }
    }
}

TEST_CASE("battles: a colony of great worth is not cut at 32 bits with the repair (#2586)", "[sim][battles][fixes]") {
    for (const bool fix : {false, true}) {
        CAPTURE(fix);
        EconomyState s = two_empires(false);
        s.stars.w16(kStar, 0x4A + 2, 8);  // a second colony of empire 1 at the star
        s.planets.w16(8, 0, 1);
        s.planets.w8(8, 2, kStar);
        s.colonies.w8(1, 0, 1);
        s.colonies.w16(1, 2, 8);
        s.num_colonies = 2;
        for (int i = 0; i < 3; ++i) {
            warship(s, i, 0, kStar);
        }
        BattleEnv env;
        env.strength = [](int, int) { return 50000; };  // 150,000 together
        env.orbital_base = [](int, int) { return 60000; };
        env.bomb_strengths = [](int) { return std::array<int, 4>{500, 500, 500, 500}; };
        env.ground_defence = [](int, int) { return 100; };
        int better = 40000;
        env.colony_value = [&better](int colony, int) { return colony == 0 ? better : 15000; };
        BattleSearch bs(s, 8, 0, 0, env);
        bs.fix_strong_ships = fix;
        bs.build_presence();
        const auto seed = s.rng.seed();
        bs.collect_targets(kStar, 0);
        CHECK(bs.ai_target(kStar, 0) == std::array<int, 3>{-1, fix ? 0 : 1, 0});
        better = 20000;  // below the limit both ways choose the better one
        CHECK(bs.ai_target(kStar, 0) == std::array<int, 3>{-1, 0, 0});
        CHECK(s.rng.seed() == seed);
    }
}

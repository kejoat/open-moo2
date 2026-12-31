// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Two things that happen to one empire or colony in the same turn (#1994): the last colony lost after the battles
// (#2004), an event at a colony whose star explodes (#2005), and what is counted and warned of when the money is booked
// first (#2006, #2007), and what a beaten empire leaves behind (#2213, #2214). A breakthrough and a lucky event
// (#2003): leader_event_fixes_test.cpp. Hand-made states.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/empire_fields.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/events.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_reports.hpp"
#include "openmoo2/sim/turn_small.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr int kPlayer = 0, kOther = 1, kThird = 2, kNobody = 0xFF;
constexpr int kShipOwner = 0x63, kShipMode = 0x64, kShipStar = 0x65, kShipLeader = 0x74, kFreeShip = 5;
constexpr int kEliminated = 0x24, kTreasury = 0x32, kKnownWorth = 0x224;
constexpr int kNova = 24, kBeatenSlot = 29, kState = 1, kTimer = 2, kTarget = 3, kValue = 5, kRest = 7;

// The classic rules with these switches on, on the heap like every table set of a test.
std::unique_ptr<TurnRules> rules_with(const std::vector<std::string>& ids) {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    auto out = std::make_unique<TurnRules>(std::move(*rules));
    apply_rule_fixes(*out, ids);
    return out;
}

// Two stars with one planet each: colony 0 of the player with eight people at star 0, colony 1 of the other empire at
// star 1. A third empire has nothing.
std::unique_ptr<TurnState> two_stars() {
    auto out = std::make_unique<TurnState>();
    TurnState& s = *out;
    for (int c = 0; c < s.colonies.count(); ++c) {
        s.colonies.w8(c, 0, kNobody);
        s.colonies.w8(c, 1, kNobody);
        s.colonies.w16(c, 2, 0xFFFF);
    }
    for (int star = 0; star < s.stars.count(); ++star) {
        for (int k = 0; k < 8; ++k) {
            s.stars.w8(star, 0x42 + k, kNobody);
        }
        for (int k = 0; k < 5; ++k) {
            s.stars.w16(star, 0x4A + 2 * k, 0xFFFF);
        }
    }
    for (int l = 0; l < s.leaders.count(); ++l) {
        s.leaders.w8(l, 0x3A, kNobody);
        s.leaders.w16(l, 0x35, 0xFFFF);
    }
    for (int ship = 0; ship < s.ships.count(); ++ship) {
        s.ships.w8(ship, kShipOwner, kNobody);
        s.ships.w8(ship, kShipMode, kFreeShip);
        s.ships.w16(ship, kShipLeader, 0xFFFF);
    }
    for (int p = 0; p < s.players.count(); ++p) {
        s.players.w8(p, 0xE72, kNobody);  // nobody's vassal
        s.players.w8(p, 0x5A1, kNobody);  // no leader offers himself
        s.players.w16(p, 0x29, 0xFFFF);
    }
    s.stardate = 35010;
    s.num_players = 3;
    s.num_stars = s.num_planets = s.num_colonies = 2;
    s.players.w8(kPlayer, 0x28, 100);
    for (int k = 0; k < 2; ++k) {
        s.stars.w16(k, 0x4A, k);
        s.planets.w16(k, 0, k);
        s.planets.w8(k, 2, k);
        s.planets.w8(k, 4, 3);
        s.planets.w8(k, 5, 2);
        s.planets.w8(k, 6, 1);
        s.planets.w8(k, 8, 8);
        s.colonies.w8(k, 0, k);
        s.colonies.w16(k, 2, k);
        s.colonies.w8(k, 0x0A, 8);
        for (int pop = 0; pop < 8; ++pop) {
            s.colonies.w32(k, 0x0C + 4 * pop, 0x200 | k);
        }
        for (int item = 0; item < 7; ++item) {
            s.colonies.w16(k, 0x115 + 2 * item, 0xFFFF);
        }
    }
    return out;
}

// Only these steps of the turn run.
TurnHooks only(std::initializer_list<int> steps) {
    TurnHooks hooks;
    for (int step = 1; step <= kTurnStepCount; ++step) {
        if (std::ranges::find(steps, step) == steps.end()) {
            hooks.replace[static_cast<std::size_t>(step)] = [](TurnState&) {};
        }
    }
    return hooks;
}

// The star explodes at the end of this turn.
void explode(TurnState& s, int star) {
    s.events.w8(kNova, 0, kPlayer);
    s.events.w8(kNova, kState, ev_running);
    s.events.w8(kNova, kTimer, 1);
    s.events.w16(kNova, kTarget, star);
    s.events.w16(kNova, kValue, 30000);
    s.events.w16(kNova, kRest, 30000);
}

bool is_out(const TurnState& s, int empire) {
    return s.players.u8(empire, kEliminated) != 0;
}

}  // namespace

TEST_CASE("same turn: without a home world a capitol can be built beside another empire's (#2666)", "[sim][commands]") {
    constexpr int kCapitol = 9, kTech = 0x117, kBuildings = 0x136;
    for (const bool remake : {false, true}) {
        CAPTURE(remake);
        const auto rules = rules_with({});
        if (remake) {
            use_whole_numbers(*rules);
        }
        const auto s = two_stars();  // nobody has a home world here
        s->players.w8(kOther, kTech + rules->ai.building_tech[kCapitol], 3);
        s->colonies.w8(0, kBuildings + kCapitol, 1);  // the colony whose record the original reads instead
        const Command order{.player = kOther,
                            .order = SetBuildQueue{.colony = 1, .items = {kCapitol, -1, -1, -1, -1, -1, -1}}};
        const CommandResult r = apply_command(*s, *rules, order);
        INFO(r.message);
        CHECK(r.ok() == remake);
        CHECK(s->colonies.i16(1, 0x115) == (remake ? kCapitol : -1));
    }
}

TEST_CASE("same turn: who loses the last colony to an exploding star is out at once (#2004)", "[sim][turn][fixes]") {
    constexpr int kLeader = 5;
    for (const bool at_once : {false, true}) {
        CAPTURE(at_once);
        const auto rules =
            rules_with(at_once ? std::vector<std::string>{"opt.turn.beaten_at_once"} : std::vector<std::string>{});
        const auto s = two_stars();
        explode(*s, 0);
        // His last ship with its officer at the other star.
        s->num_ships = 1;
        s->ships.w8(0, kShipOwner, kPlayer);
        s->ships.w8(0, kShipMode, 0);
        s->ships.w16(0, kShipStar, 1);
        s->ships.w16(0, kShipLeader, kLeader);
        s->leaders.w8(kLeader, 0x23, 0);
        s->leaders.w8(kLeader, 0x39, 1);
        s->leaders.w8(kLeader, 0x3A, kPlayer);
        s->leaders.w16(kLeader, 0x35, 0);
        const TurnHooks hooks = only({kStepTurnBattleSearch, kStepEventTurnEffects, kStepStarControllerPass});
        REQUIRE(run_turn(*s, *rules, hooks).ok);
        REQUIRE(s->colonies.i8(0, 0) == -1);
        CHECK(is_out(*s, kThird));  // had nothing when the battles were over, in both ways
        CHECK_FALSE(is_out(*s, kOther));
        CHECK(is_out(*s, kPlayer) == at_once);
        CHECK((s->ships.u8(0, kShipMode) == kFreeShip) == at_once);
        CHECK((s->leaders.u8(kLeader, 0x3A) == kNobody) == at_once);
        // The news: the slot keeps the first one, the effects name both, each once.
        CHECK(s->events.u8(kBeatenSlot, 0) == kThird);
        CHECK(s->events.u8(kBeatenSlot, kState) == ev_done_news);
        std::vector<EmpireEnd> expected{{.empire = kThird}};
        if (at_once) {
            expected.push_back({.empire = kPlayer});
        }
        CHECK(empires_ended(*s) == expected);
        // The next turn: in the original's order he is out now, and nobody is told of twice.
        s->effects.clear();
        REQUIRE(run_turn(*s, *rules, hooks).ok);
        CHECK(is_out(*s, kPlayer));
        CHECK(empires_ended(*s).size() == (at_once ? 0U : 1U));
        CHECK(s->events.u8(kBeatenSlot, kState) == (at_once ? ev_done : ev_done_news));
    }
}

TEST_CASE("same turn: who loses the last colony to a rising is out at once (#2004)", "[sim][turn][fixes]") {
    const auto original = rules_with({});
    const auto at_once = rules_with({"opt.turn.beaten_at_once"});
    const TurnHooks hooks = only({kStepColonyGroundPass, kStepStarControllerPass});
    int risen = 0;
    for (std::uint32_t seed = 1; seed <= 400 && risen < 3; ++seed) {
        CAPTURE(seed);
        // Conquered people of the other empire live in the player's only colony.
        const auto start = [seed] {
            auto s = two_stars();
            s->rng.set_seed(seed * 2654435761U);
            s->num_players = 2;
            for (int pop = 0; pop < 8; ++pop) {
                s->colonies.w32(0, 0x0C + 4 * pop, 0x401);
            }
            return s;
        };
        const auto before = start();
        REQUIRE(run_turn(*before, *original, hooks).ok);
        CHECK_FALSE(is_out(*before, kPlayer));
        if (before->colonies.i8(0, 0) != kOther) {
            continue;
        }
        ++risen;
        const auto now = start();
        REQUIRE(run_turn(*now, *at_once, hooks).ok);
        CHECK(now->colonies.i8(0, 0) == kOther);
        CHECK(is_out(*now, kPlayer));
        CHECK_FALSE(is_out(*now, kOther));
        CHECK(now->events.u8(kBeatenSlot, 0) == kPlayer);
        CHECK(now->events.u8(kBeatenSlot, kState) == ev_done_news);
        CHECK(now->rng.seed() == before->rng.seed());
    }
    CHECK(risen > 0);
}

TEST_CASE("same turn: the plague of a colony that a rising takes is that of its new owner (#2125)",
          "[sim][turn][fixes]") {
    constexpr int kPlague = 16;
    const auto original = rules_with({});
    const auto repaired = rules_with({"fix.events.new_owner"});
    const TurnHooks hooks = only({kStepEventTurnEffects, kStepColonyGroundPass});
    int risen = 0;
    for (std::uint32_t seed = 1; seed <= 400 && risen < 3; ++seed) {
        CAPTURE(seed);
        const auto after = [&](const TurnRules& rules) {
            auto s = two_stars();
            s->rng.set_seed(seed * 2654435761U);
            s->num_players = 2;
            for (int pop = 0; pop < 8; ++pop) {
                s->colonies.w32(0, 0x0C + 4 * pop, 0x401);  // conquered people of the other empire
            }
            s->events.w8(kPlague, 0, kPlayer);
            s->events.w8(kPlague, kState, ev_running);
            s->events.w16(kPlague, kTarget, 0);
            s->events.w16(kPlague, kValue, 5000);
            s->events.w16(kPlague, kRest, 5000);
            REQUIRE(run_turn(*s, rules, hooks).ok);
            return s;
        };
        const auto before = after(*original);
        CHECK(before->events.u8(kPlague, 0) == kPlayer);
        const auto now = after(*repaired);
        CHECK(now->events.u8(kPlague, 0) == now->colonies.u8(0, 0));
        CHECK(now->rng.seed() == before->rng.seed());
        risen += now->colonies.i8(0, 0) == kOther ? 1 : 0;
    }
    CHECK(risen > 0);
}

namespace {

constexpr int kFreePlanet = 2;

// The player's only colony goes with its star or in a rising; a colony ship waits at star 1, whose second planet is
// free (`place`) or takes no colony.
std::unique_ptr<TurnState> last_hope(bool person, bool place, bool rising, std::uint32_t seed) {
    constexpr int kKind = 0x11, kColonyShip = 1;
    auto out = two_stars();
    TurnState& t = *out;
    t.rng.set_seed(seed * 2654435761U);
    t.num_players = 2;
    t.num_planets = 3;
    t.players.w8(kPlayer, 0x28, person ? 100 : 1);
    t.stars.w16(1, 0x4A + 2, kFreePlanet);
    t.planets.w16(kFreePlanet, 0, 0xFFFF);
    t.planets.w8(kFreePlanet, 2, 1);
    t.planets.w8(kFreePlanet, 4, place ? 3 : 1);  // asteroids take no colony
    t.planets.w8(kFreePlanet, 5, 2);
    t.planets.w8(kFreePlanet, 6, 1);
    t.planets.w8(kFreePlanet, 8, 8);
    t.planets.w8(kFreePlanet, 0x0B, 2);
    t.num_ships = 1;
    t.ships.w8(0, kKind, kColonyShip);
    t.ships.w8(0, kShipOwner, kPlayer);
    t.ships.w8(0, kShipMode, 0);
    t.ships.w16(0, kShipStar, 1);
    if (rising) {
        for (int pop = 0; pop < 8; ++pop) {
            t.colonies.w32(0, 0x0C + 4 * pop, 0x401);
        }
    } else {
        explode(t, 0);
    }
    return out;
}

// The player's answer to the question of star 1: a planet, or -1 for NO.
Command settle(int planet) {
    return {.player = kPlayer, .order = SettleStar{.star = 1, .planet = static_cast<std::int16_t>(planet)}};
}

}  // namespace

TEST_CASE("same turn: a colony ship that can settle keeps its empire in the game (#2004)", "[sim][turn][fixes]") {
    const TurnHooks hooks = only({kStepAiColonisePass, kStepTurnBattleSearch, kStepEventTurnEffects,
                                  kStepColonyGroundPass, kStepStarControllerPass});
    for (const bool together : {false, true}) {
        std::vector<std::string> ids{"opt.turn.beaten_at_once"};
        if (together) {
            ids.emplace_back("fix.fleets.settlers_together");
        }
        const auto rules = rules_with(ids);
        for (const bool rising : {false, true}) {
            for (const bool person : {false, true}) {
                CAPTURE(together, rising, person);
                // A rising that wins comes with some beginnings only.
                std::uint32_t seed = 0;
                std::unique_ptr<TurnState> now;
                do {
                    ++seed;
                    now = last_hope(person, true, rising, seed);
                    REQUIRE(run_turn(*now, *rules, hooks).ok);
                } while (now->colonies.i8(0, 0) == kPlayer && seed < 400);
                REQUIRE(now->colonies.i8(0, 0) != kPlayer);
                CHECK_FALSE(is_out(*now, kPlayer));
                CHECK(empires_ended(*now).empty());
                CHECK(now->ships.u8(0, kShipMode) == 0);
                if (person) {
                    const auto question = next_colonise_question(*now, kPlayer, together);
                    REQUIRE(question.has_value());
                    CHECK(question->star == 1);
                    // NO: out after the battles of the next turn.
                    const auto no = std::make_unique<TurnState>(*now);
                    REQUIRE(apply_command(*no, *rules, settle(-1)).ok());
                    REQUIRE(run_turn(*no, *rules, hooks).ok);
                    CHECK(is_out(*no, kPlayer));
                    // YES: still in the game.
                    REQUIRE(apply_command(*now, *rules, settle(kFreePlanet)).ok());
                }
                REQUIRE(run_turn(*now, *rules, hooks).ok);  // a computer player settles at its beginning
                CHECK_FALSE(is_out(*now, kPlayer));
                CHECK(now->planets.i16(kFreePlanet, 0) >= 0);
                // The same without a place for the ship: out at once.
                const auto none = last_hope(person, false, rising, seed);
                REQUIRE(run_turn(*none, *rules, hooks).ok);
                REQUIRE(none->colonies.i8(0, 0) != kPlayer);
                CHECK(is_out(*none, kPlayer));
            }
        }
    }
}

namespace {

constexpr int kBlockaded = 0x2A, kHasColony = 0x38, kTreaty = 0x627, kTrade = 0x62F, kTradeValue = 0x5A4;
constexpr int kIncome = 0xB2, kThirdColony = 2, kAtWar = 5;

// A warship in orbit.
void add_warship(TurnState& s, int owner, int star) {
    const int ship = s.num_ships++;
    s.ships.w8(ship, kShipOwner, owner);
    s.ships.w8(ship, kShipMode, 0);
    s.ships.w16(ship, kShipStar, star);
}

void set_treaty(TurnState& s, int a, int b, int treaty) {
    s.players.w8_of(a, kTreaty, b, treaty);
    s.players.w8_of(b, kTreaty, a, treaty);
}

// two_stars() with a colony of the third empire at star 2. The other empire is at war with the player, blockades the
// player's colony, trades with the third one and is about to lose its only colony, with its star or in a rising of
// people of the player.
std::unique_ptr<TurnState> blockader_falls(bool rising, std::uint32_t seed) {
    constexpr int kTradeIncome = 50;
    auto out = two_stars();
    TurnState& s = *out;
    s.rng.set_seed(seed * 2654435761U);
    s.num_stars = s.num_planets = s.num_colonies = 3;
    for (int k = 0; k < s.planets.record_size(); ++k) {  // planet and colony as those of the other empire
        s.planets.w8(2, k, s.planets.u8(1, k));
    }
    for (int k = 0; k < s.colonies.record_size(); ++k) {
        s.colonies.w8(kThirdColony, k, s.colonies.u8(1, k));
    }
    s.stars.w16(2, 0x4A, 2);
    s.planets.w16(2, 0, kThirdColony);
    s.planets.w8(2, 2, 2);
    s.colonies.w8(kThirdColony, 0, kThird);
    s.colonies.w16(kThirdColony, 2, 2);
    for (int pop = 0; pop < 8; ++pop) {
        s.colonies.w32(0, 0x0C + 4 * pop, 0x280 | kPlayer);  // workers: a blockade costs a part of their output
        s.colonies.w32(1, 0x0C + 4 * pop, rising ? 0x400 | kPlayer : 0x200 | kOther);
        s.colonies.w32(kThirdColony, 0x0C + 4 * pop, 0x200 | kThird);
    }
    for (int k = 0; k < 3; ++k) {
        s.stars.set_mask(k, kHasColony, 1 << k);
    }
    set_treaty(s, kPlayer, kOther, kAtWar);
    s.players.w8_of(kThird, kTrade, kOther, 1);
    s.players.w8_of(kOther, kTrade, kThird, 1);
    s.players.w16_of(kThird, kTradeValue, kOther, kTradeIncome);
    s.players.w16_of(kOther, kTradeValue, kThird, kTradeIncome);
    s.players.w16_of(kThird, 0x63F, kPlayer, 10);  // the third one pays the player half of its income
    add_warship(s, kOther, 0);
    if (!rising) {
        explode(s, 1);
    }
    return out;
}

// The free ship slots an empire may build into.
int free_slots_of(const TurnState& s, int empire) {
    int n = 0;
    for (int ship = 0; ship < s.ships.count(); ++ship) {
        const bool is_free = ship >= s.num_ships || s.ships.i8(ship, kShipMode) == kFreeShip;
        n += is_free && s.ships.i8(ship, kShipOwner) == empire ? 1 : 0;
    }
    return n;
}

// The colonies and the incomes are those that a new calculation gives.
void check_sums_are_new(const TurnState& s, const TurnRules& rules) {
    const auto again = std::make_unique<TurnState>(s);
    REQUIRE(run_turn(*again, rules, only({kStepEconColonyPassSecond})).ok);
    for (int p = 0; p < s.num_players; ++p) {
        CAPTURE(p);
        CHECK(s.players.i16(p, kIncome) == again->players.i16(p, kIncome));
    }
    int differ = 0;
    for (int c = 0; c < s.num_colonies; ++c) {
        for (int k = 0; k < s.colonies.record_size(); ++k) {
            differ += s.colonies.u8(c, k) != again->colonies.u8(c, k) ? 1 : 0;
        }
    }
    CHECK(differ == 0);
}

}  // namespace

TEST_CASE("same turn: the blockade and the treaties of a beaten empire end with it (#2213)", "[sim][turn][fixes]") {
    const TurnHooks hooks = only({kStepEventTurnEffects, kStepStarBlockadePass, kStepEconColonyPassSecond,
                                  kStepShipSlotsReserve, kStepColonyGroundPass, kStepStarControllerPass});
    const auto original = rules_with({});
    const auto at_once = rules_with({"opt.turn.beaten_at_once"});
    // Who else is at the player's star: nobody, a monster, the third empire at war with the player.
    enum class Guest : std::uint8_t { none, monster, enemy };
    for (const bool rising : {false, true}) {
        for (const Guest guest : {Guest::none, Guest::monster, Guest::enemy}) {
            CAPTURE(rising, static_cast<int>(guest));
            const auto start = [rising, guest](std::uint32_t seed) {
                auto s = blockader_falls(rising, seed);
                if (guest == Guest::monster) {
                    add_warship(*s, 10, 0);
                } else if (guest == Guest::enemy) {
                    set_treaty(*s, kPlayer, kThird, kAtWar);
                    add_warship(*s, kThird, 0);
                }
                add_warship(*s, kThird, 1);  // blockades the one that falls
                set_treaty(*s, kThird, kOther, kAtWar);
                return s;
            };
            // Without the rule the empire is still there, and so is everything of it. A rising wins with some seeds.
            std::uint32_t seed = 0;
            std::unique_ptr<TurnState> before;
            do {
                before = start(++seed);
                REQUIRE(run_turn(*before, *original, hooks).ok);
            } while (before->colonies.i8(1, 0) == kOther && seed < 400);
            REQUIRE(before->colonies.i8(1, 0) != kOther);
            CHECK_FALSE(is_out(*before, kOther));
            CHECK(before->stars.mask_has(0, kBlockaded, kPlayer));
            CHECK(((before->stars.star_mask_of(0, kPlayer) >> kOther) & 1) == 1);
            CHECK(free_slots_of(*before, kOther) > 0);

            const auto now = start(seed);
            REQUIRE(run_turn(*now, *at_once, hooks).ok);
            REQUIRE(is_out(*now, kOther));
            CHECK(now->stars.mask_has(0, kBlockaded, kPlayer) == (guest != Guest::none));
            CHECK(now->stars.star_mask_of(0, kPlayer) == (guest == Guest::enemy ? 1 << kThird : 0));
            CHECK_FALSE(now->stars.mask_has(1, kBlockaded, kOther));
            CHECK(now->stars.star_mask_of(1, kOther) == 0);
            CHECK(free_slots_of(*now, kOther) == 0);
            CHECK(now->players.i16(kThird, kIncome) < before->players.i16(kThird, kIncome));  // the trade is over
            check_sums_are_new(*now, *at_once);
            CHECK(now->rng.seed() == before->rng.seed());
        }
    }
}

TEST_CASE("same turn: a colony ship saves its empire when its only rival falls as well (#2219)", "[sim][turn][fixes]") {
    constexpr int kKind = 0x11, kColonyShip = 1, kOutpostShip = 4, kEmptyStar = 2;
    const TurnHooks hooks = only({kStepEventTurnEffects, kStepColonyGroundPass, kStepStarControllerPass});
    const auto rules = rules_with({"opt.turn.beaten_at_once"});
    // What the third empire, which has no colony either, has at the star of the player's colony ship.
    enum class Rival : std::uint8_t { outpost_ship, warship, colony_ship };
    for (const bool person : {false, true}) {
        for (const Rival rival : {Rival::outpost_ship, Rival::warship, Rival::colony_ship}) {
            for (const bool useless_ship : {false, true}) {  // and a colony ship of it at a star without planets
                CAPTURE(person, static_cast<int>(rival), useless_ship);
                const auto s = last_hope(person, true, false, 1);
                s->num_players = 3;
                s->num_stars = 3;
                add_warship(*s, kThird, 1);
                if (rival == Rival::warship) {
                    set_treaty(*s, kPlayer, kThird, kAtWar);
                } else {
                    s->ships.w8(1, kKind, rival == Rival::colony_ship ? kColonyShip : kOutpostShip);
                }
                if (useless_ship) {
                    add_warship(*s, kThird, kEmptyStar);
                    s->ships.w8(2, kKind, kColonyShip);
                }
                REQUIRE(run_turn(*s, *rules, hooks).ok);
                REQUIRE(s->colonies.i8(0, 0) == -1);
                CHECK(is_out(*s, kThird));
                const bool stays = rival != Rival::colony_ship;  // two who both could settle there are both out
                CHECK(is_out(*s, kPlayer) != stays);
                CHECK(empires_ended(*s).size() == (stays ? 1U : 2U));
                if (person && stays) {
                    const auto question = next_colonise_question(*s, kPlayer);
                    REQUIRE(question.has_value());
                    CHECK(question->star == 1);
                }
            }
        }
    }
}

TEST_CASE("same turn: the blockades of beaten empires are lifted among 13 empires (#2213)",
          "[sim][turn][fixes][empires]") {
    constexpr int kFallen = 12, kFallenToo = 9, kLocked = 10, kLiving = 11, kLockedToo = 2;
    const auto s = std::make_unique<TurnState>();
    s->players = RecordTable(wide::kPlayer, 13);
    s->stars = RecordTable(wide::kStar, 4);
    s->num_players = 13;
    s->num_stars = 4;
    s->num_ships = 0;
    s->players.w8(kFallen, kEliminated, 1);
    s->players.w8(kFallenToo, kEliminated, 1);
    const auto lock = [&s](int star, int who, int by) {
        s->stars.add_to_mask(star, kBlockaded, 1 << who);
        s->stars.set_star_mask_of(star, who, by);
    };
    lock(0, kLocked, (1 << kFallen) | (1 << kFallenToo));
    lock(1, kLocked, (1 << kFallen) | (1 << kLiving));
    lock(1, kLockedToo, 1 << kLiving);
    lock(2, kLocked, 1 << kFallen);
    add_warship(*s, layout_of(s->players).code(SpecialOwner::monster_1), 2);
    lock(3, kFallen, 1 << kLiving);
    lift_blockades_of_beaten(*s);
    CHECK(s->stars.mask(0, kBlockaded) == 0);
    CHECK(s->stars.star_mask_of(0, kLocked) == 0);
    CHECK(s->stars.mask(1, kBlockaded) == ((1 << kLocked) | (1 << kLockedToo)));
    CHECK(s->stars.star_mask_of(1, kLocked) == 1 << kLiving);
    CHECK(s->stars.star_mask_of(1, kLockedToo) == 1 << kLiving);
    CHECK(s->stars.mask(2, kBlockaded) == 1 << kLocked);  // the monster is still there
    CHECK(s->stars.star_mask_of(2, kLocked) == 0);
    CHECK(s->stars.mask(3, kBlockaded) == 0);
    CHECK(s->stars.star_mask_of(3, kFallen) == 0);
}

TEST_CASE("same turn: a finished base stays when its rival at the star falls (#2214)", "[sim][turn][fixes]") {
    constexpr int kKind = 0x11, kOutpostShip = 4, kBase = 0x136 + 11, kNewPlanet = 3, kMoney = 500;
    // The player's finished base at star 0 with a free planet, where a ship of the other empire stands.
    const auto play = [](const TurnRules& rules, bool warship, bool second_colony) {
        auto s = blockader_falls(false, 1);
        s->num_planets = 4;
        s->stars.w16(0, 0x4A + 2, kNewPlanet);
        for (int k = 0; k < s->planets.record_size(); ++k) {
            s->planets.w8(kNewPlanet, k, s->planets.u8(0, k));
        }
        s->planets.w16(kNewPlanet, 0, 0xFFFF);
        s->colonies.w8(0, kBase, 1);
        s->players.w32(kPlayer, kTreasury, kMoney);
        if (!warship) {
            s->ships.w8(0, kKind, kOutpostShip);
        }
        if (second_colony) {
            s->colonies.w8(kThirdColony, 0, kOther);
        }
        REQUIRE(run_turn(*s, rules, only({kStepEventTurnEffects, kStepStarControllerPass})).ok);
        return s;
    };
    const auto original = rules_with({});
    const auto at_once = rules_with({"opt.turn.beaten_at_once"});
    const int refund = at_once->economy.base_refund();
    REQUIRE(refund > 0);
    const auto scrapped = [](const TurnState& s) {
        return std::ranges::count_if(s.effects,
                                     [](const TurnEffect& e) { return e.source == "turn" && e.v.front() == 1; });
    };
    for (const bool warship : {false, true}) {
        CAPTURE(warship);
        const auto stays = play(*at_once, warship, false);
        REQUIRE(is_out(*stays, kOther));
        CHECK(stays->colonies.u8(0, kBase) == 1);
        CHECK(static_cast<int>(stays->players.u32(kPlayer, kTreasury)) == kMoney);
        CHECK(scrapped(*stays) == 0);
        const auto question = next_colonise_question(*stays, kPlayer);
        REQUIRE(question.has_value());
        CHECK(question->star == 0);
        // The rival has another colony, or the rule is off: gone once and paid once.
        for (const bool rule : {true, false}) {
            CAPTURE(rule);
            const auto gone = play(rule ? *at_once : *original, warship, rule);
            CHECK_FALSE(is_out(*gone, kOther));
            CHECK(gone->colonies.u8(0, kBase) == 0);
            CHECK(static_cast<int>(gone->players.u32(kPlayer, kTreasury)) == kMoney + refund);
            CHECK(scrapped(*gone) == 1);
            CHECK_FALSE(next_colonise_question(*gone, kPlayer).has_value());
        }
    }
}

TEST_CASE("same turn: the place of a colony that went with its star is kept for the news (#2005)",
          "[sim][turn][reports]") {
    const auto s = two_stars();
    explode(*s, 1);
    REQUIRE(run_turn(*s, *rules_with({}), only({kStepEventTurnEffects})).ok);
    REQUIRE(s->colonies.i16(1, 2) == -1);
    const auto gone = colonies_gone(*s);
    REQUIRE(gone == std::vector<GoneColony>{{.colony = 1, .planet = 1}});
    const auto item = [&s](int kind, int target) {
        NewsItem it;
        it.kind = kind;
        it.target = target;
        it.args = story_args(kind, ev_done_news, 0, 0, target, 1, 1, s->planets);
        return it;
    };
    CHECK(gone_planet(item(7, 1), gone, s->planets) == 1);
    CHECK_FALSE(gone_planet(item(7, 0), gone, s->planets).has_value());  // still there
    CHECK(gone_planet(item(1, 1), {}, s->planets) == 1);                 // this story counts by planets
    CHECK_FALSE(gone_planet(item(1, 0), gone, s->planets).has_value());
    CHECK_FALSE(gone_planet(item(6, 1), gone, s->planets).has_value());  // tells of no colony
    // Somebody settles elsewhere in the free record before the next person reads the news.
    s->colonies.w8(1, 0, kPlayer);
    s->colonies.w16(1, 2, 0);
    CHECK(gone_planet(item(7, 1), gone, s->planets) == 1);
}

TEST_CASE("same turn: technologies gained after the early booking count in the same turn (#2006)",
          "[sim][turn][fixes]") {
    constexpr int kTechnology = 5;
    const auto worth = [](const TurnRules& rules, bool gift) {
        const auto s = two_stars();
        if (gift) {
            s->events.w8(0, 0, kPlayer);
            s->events.w8(0, kState, ev_new);
            s->events.w16(0, kTarget, kTechnology);
            s->events.w16(0, kValue, 0);
        }
        REQUIRE(run_turn(*s, rules, only({kStepEventTurnEffects, kStepEconColonyPass, kStepTurnPlayerEconomyStep})).ok);
        return s->players.u32(kPlayer, kKnownWorth);
    };
    const auto original = rules_with({});
    const auto first = rules_with({"fix.turn.economy_step_first"});
    REQUIRE(worth(*original, true) > worth(*original, false));
    CHECK(worth(*first, true) == worth(*original, true));
    CHECK(worth(*first, false) == worth(*original, false));
}

TEST_CASE("same turn: with the money booked first the warnings go by the end of the turn (#2007)",
          "[sim][turn][fixes]") {
    // After the booking twenty ships more want their upkeep and nobody makes food any more.
    const auto rules = rules_with({"fix.turn.economy_step_first"});
    for (const bool changed : {false, true}) {
        CAPTURE(changed);
        const auto s = two_stars();
        s->players.w32(kPlayer, kTreasury, 30);
        TurnHooks hooks = only({kStepEconColonyPass, kStepTurnPlayerEconomyStep});
        int early = 0;
        hooks.before_step = [changed, &early](TurnState& t, int step) {
            if (step == kStepTurnColonyStep) {
                early = t.interesting[kPlayer];
            }
            if (step != kStepSupplyRecallPass || !changed) {  // the last one before the colonies are calculated
                return;
            }
            t.num_ships = 20;
            for (int ship = 0; ship < t.num_ships; ++ship) {
                t.ships.w8(ship, kShipOwner, kPlayer);
                t.ships.w8(ship, kShipMode, 0);
                t.ships.w8(ship, 0x10, 3);
                t.ships.w16(ship, kShipStar, 0);
            }
            for (int pop = 0; pop < 8; ++pop) {
                t.colonies.w32(0, 0x0C + 4 * pop, 0x280);
            }
        };
        REQUIRE(run_turn(*s, *rules, hooks).ok);
        CHECK(early == 0);
        int warnings = 0;
        for (const TurnEffect& e : s->effects) {
            const auto m = message_of(e);
            if (m && m->first == kPlayer && m->second.kind == static_cast<int>(MessageKind::treasury)) {
                ++warnings;
            }
        }
        CHECK(warnings == (changed ? 1 : 0));
        if (changed) {
            CHECK(s->interesting[kPlayer] == 1);
        }
    }
}

TEST_CASE("same turn: a find of two technologies of which one was left is reported (#2279)", "[sim][turn][fixes]") {
    constexpr int kFieldState = 0xC4, kAppState = 0x117, kLastTechnology = 203;
    constexpr int kCurrentField = 2, kSelectable = 1, kKnownTechnology = 3;
    constexpr int kStarSpecial = 0x28, kArtifacts = 10;
    const std::vector<int> missing{20, 44};  // of two fields
    const auto original = rules_with({}), repaired = rules_with({"fix.ui.artifact_technologies"});
    struct Find {
        std::vector<int> gained{};
        std::vector<std::pair<int, int>> reports{};  // the two technologies each report names
        std::vector<std::uint8_t> players{};
        std::uint32_t draws = 0;
    };
    // A ship of the player comes to the artifacts; the player knows everything but the first `left` of `missing`.
    const auto find = [&](const TurnRules& rules, std::size_t left, std::uint32_t seed) {
        const auto s = two_stars();
        s->rng.set_seed(seed);
        s->stars.w8(1, kStarSpecial, kArtifacts);
        s->num_ships = 1;
        s->ships.w8(0, kShipOwner, kPlayer);
        s->ships.w8(0, kShipMode, 0);
        s->ships.w16(0, kShipStar, 1);
        for (int app = 1; app <= kLastTechnology; ++app) {
            s->players.w8(kPlayer, kAppState + app, kKnownTechnology);
        }
        for (std::size_t k = 0; k < left; ++k) {
            const int field = rules.research.app_field[static_cast<std::size_t>(missing[k])];
            s->players.w8(kPlayer, kFieldState + field, kCurrentField);
            s->players.w8(kPlayer, kAppState + missing[k], kSelectable);
        }
        REQUIRE(run_turn(*s, rules, only({kStepTurnBattleSearch})).ok);
        REQUIRE(s->stars.u8(1, kStarSpecial) != kArtifacts);  // found
        Find out;
        for (std::size_t k = 0; k < left; ++k) {
            if (s->players.u8(kPlayer, kAppState + missing[k]) == kKnownTechnology) {
                out.gained.push_back(missing[k]);
            }
        }
        for (const TurnEffect& e : s->effects) {
            const auto m = message_of(e);
            if (m && m->second.kind == static_cast<int>(MessageKind::artifacts)) {
                CHECK(m->first == kPlayer);
                out.reports.emplace_back(m->second.u8(3), m->second.u8(4));
            }
        }
        out.players = s->players.bytes();
        out.draws = s->rng.seed();
        return out;
    };
    int silent = 0;
    for (std::uint32_t seed = 1; seed <= 60; ++seed) {
        for (const std::size_t left : {std::size_t{0}, std::size_t{1}, std::size_t{2}}) {
            CAPTURE(seed, left);
            const Find classic = find(*original, left, seed * 2654435761U);
            const Find now = find(*repaired, left, seed * 2654435761U);
            CHECK(now.players == classic.players);  // only the report is new
            CHECK(now.draws == classic.draws);
            REQUIRE(now.reports.size() == (now.gained.empty() ? 0U : 1U));
            if (left == 0) {
                CHECK(now.gained.empty());
                continue;
            }
            const auto [first, second] = now.reports.front();
            std::vector<int> named{first};
            if (second != 0) {
                named.push_back(second);
            }
            std::ranges::sort(named);
            CHECK(named == now.gained);
            if (classic.reports.empty()) {
                CHECK(left == 1);
                ++silent;
            } else {
                CHECK(classic.reports == now.reports);
            }
        }
    }
    CHECK(silent > 5);  // 1.31 says nothing in about one of four
    CHECK(silent < 30);
}

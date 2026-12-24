// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The turn at stars and planets above the original's tables (72 stars, 360 planets) in the larger galaxies of the
// Remake (#475 to #477): battles, blockades, repairs, hold marks, leaders of computer empires, colonists on their way
// and the messages about colonies. With the original's tables the records stay the original's.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <vector>

#include "openmoo2/content/rule_set.hpp"
#include "openmoo2/sim/battles.hpp"
#include "openmoo2/sim/leaders.hpp"
#include "openmoo2/sim/summary_messages.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_reports.hpp"
#include "openmoo2/sim/turn_small.hpp"
#include "openmoo2/sim/turn_windows.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;

namespace {

constexpr int kStars = 213, kFarStar = 150, kFarPlanet = 700;
constexpr int kShOwner = 0x63, kShMode = 0x64, kShTrip = 0x65, kShDamage = 0x7D;

// The leader rules of data/rules.
LeaderRules classic_leader_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = LeaderRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return *rules;
}

// Tables of the largest galaxy, every ship and colony slot free. `State` is a TurnState or an EconomyState.
template <class State>
void enlarge(State& s) {
    s.stars = RecordTable(kStarRecord, kStars + 1);
    s.planets = RecordTable(kPlanetRecord, 5 * (kStars + 1));
    for (int i = 0; i < kShipSlotCount; ++i) {
        s.ships.w8(i, kShMode, 5);
        s.ships.w16(i, kShTrip, 0xFFFF);
    }
    for (int c = 0; c < kColonySlotCount; ++c) {
        s.colonies.w8(c, 0, 0xFF);
        s.colonies.w16(c, 2, 0xFFFF);
    }
    for (int star = 0; star <= kStars; ++star) {
        for (int k = 0; k < 5; ++k) {
            s.stars.w16(star, 0x4A + 2 * k, 0xFFFF);
        }
    }
    s.num_players = 2;
}

// A ship of an empire in orbit.
template <class State>
void ship_at(State& s, int slot, int owner, int star) {
    s.ships.w8(slot, kShOwner, owner);
    s.ships.w8(slot, kShMode, 0);
    s.ships.w16(slot, kShTrip, star);
    s.num_ships = std::max(s.num_ships, slot + 1);
}

// A colony with some people.
template <class State>
void colony_at(State& s, int slot, int owner, int planet, int star, int people) {
    s.colonies.w8(slot, 0, owner);
    s.colonies.w16(slot, 2, planet);
    s.colonies.w8(slot, 0x0A, people);
    s.planets.w16(planet, 0, slot);
    s.planets.w8(planet, 2, star);
    s.stars.w16(star, 0x4A, planet);
    s.stars.w8(star, 0x38, s.stars.u8(star, 0x38) | 1 << owner);
    s.num_colonies = std::max(s.num_colonies, slot + 1);
}

}  // namespace

TEST_CASE("star limits: fleets at war fight at every star of a larger galaxy (#475)", "[sim][battles][large]") {
    for (const int star : {5, 71, 72, 75, 76, kFarStar, kStars - 1}) {
        INFO("star " << star);
        EconomyState s;
        enlarge(s);
        for (const int p : {0, 1}) {
            s.players.w16(p, 0x7C7, 0xFFFF);
            s.players.w8(p, 0x627 + (1 - p), 5);  // at war
        }
        ship_at(s, 0, 0, star);
        ship_at(s, 1, 1, star);
        std::vector<BattleFight> fights;
        BattleEnv env;
        env.strength = [](int ship, int) { return ship == 0 ? 100 : 30; };
        env.bomb_strengths = [](int) { return std::array<int, 4>{}; };
        env.colony_value = [](int, int) { return 0; };
        env.strategic = [&fights](const BattleFight& f) {
            fights.push_back(f);
            return f.attacker == 0 ? 1 : -1;  // empire 0 wins
        };
        BattleSearch bs(s, kStars, 0, 0, env);
        bs.run();
        REQUIRE(fights.size() == 1);
        CHECK(fights[0].star == star);
        CHECK(s.ships.u8(1, kShMode) != 0);  // the loser leaves
        CHECK(s.stars.faults() == 0);
    }
}

TEST_CASE("star limits: a warship blockades a colony at a high star (#476)", "[sim][turn][large]") {
    TurnState t;
    enlarge(t);
    t.num_stars = kStars;
    colony_at(t, 0, 1, kFarPlanet, kFarStar, 3);
    t.players.w8(0, 0x627 + 1, 5);
    ship_at(t, 0, 0, kFarStar);
    int asked = -1;
    star_blockade_pass(t, [&asked](int, int, int, int star) { asked = star; });
    CHECK(t.stars.u8(kFarStar, 0x2A) == 0b10);
    CHECK(asked == kFarStar);
}

TEST_CASE("star limits: ships are repaired and hold marks end at a high star", "[sim][turn][large]") {
    TurnState t;
    enlarge(t);
    t.num_stars = kStars;
    colony_at(t, 0, 0, kFarPlanet, kFarStar, 3);
    ship_at(t, 0, 0, kFarStar);
    t.ships.w16(0, kShDamage, 30);
    ships_refresh(t, {}, [](int, int) { return 0; });
    CHECK(t.ships.u16(0, kShDamage) == 0);

    t.stars.w8(kFarStar, 0x36, 0b01);
    t.stars.w8(kFarStar + 1, 0x36, 0b01);
    ship_at(t, 1, 1, kFarStar + 1);  // an enemy is there: the mark stays
    star_hold_marks(t);
    CHECK(t.stars.u8(kFarStar, 0x36) == 0);
    CHECK(t.stars.u8(kFarStar + 1, 0x36) == 1);
}

TEST_CASE("star limits: a computer empire sends its colony leader to a high star (#477)", "[leaders][large]") {
    const LeaderRules rules = classic_leader_rules();
    LeaderState s;
    s.stars = RecordTable(kStarRecord, kStars + 1);
    s.num_players = 2;
    s.num_stars = kStars;
    for (int star = 0; star < kStars; ++star) {
        for (int p = 0; p < 8; ++p) {
            s.stars.w8(star, 0x42 + p, 0xFF);
        }
    }
    for (int l = 0; l < kLeaderSlotCount; ++l) {
        s.leaders.w8(l, 0x3A, 0xFF);
        s.leaders.w16(l, 0x35, 0xFFFF);
    }
    s.leaders.w8(7, 0x3A, 1);
    s.leaders.w8(7, 0x39, 0);
    s.leaders.w8(7, 0x23, 1);
    s.leaders.w32(7, 0x2A, 0x10);  // the skill that counts the people
    EconomyState e;
    enlarge(e);
    colony_at(e, 0, 1, 2, 3, 4);
    colony_at(e, 1, 1, kFarPlanet, kFarStar, 7);
    s.players.w16(1, 0x29, 2);
    LeaderAssignTables t;
    t.colonies = &e.colonies;
    t.planets = &e.planets;
    t.num_colonies = 2;
    Leaders(s, rules).ai_assign(1, t);
    CHECK(s.leaders.i16(7, 0x35) == kFarStar);
    CHECK(s.stars.u8(kFarStar, 0x42 + 1) == 7);
}

TEST_CASE("star limits: colonists reach a planet above 255 and the message names it", "[sim][turn][large]") {
    constexpr int kCount = 0x40, kList = 0x42, kPops = 0x0A;
    TurnState t;
    enlarge(t);
    t.num_stars = kStars;
    colony_at(t, 0, 0, kFarPlanet, kFarStar, 1);
    colony_at(t, 1, 0, kFarPlanet & 0xFF, 40, 1);  // the planet a byte would name
    // planet 700 = 2 * 256 + 188: the byte in bits 8 to 15, the rest from bit 26 on; arrives now
    t.players.w16(0, kCount, 1);
    t.players.w32(0, kList, (static_cast<std::uint32_t>(kFarPlanet & 0xFF) << 8) | (1U << 20) | (2U << 26));
    int told = -1;
    pop_transports_step(t, [](int, int) { return 9; }, [&told](int, int planet, int, int, bool) { told = planet; });
    CHECK(t.colonies.u8(0, kPops) == 2);
    CHECK(t.colonies.u8(1, kPops) == 1);
    CHECK(told == kFarPlanet);

    push_message(t, 0, settlers_message(told, 1, 0, false));
    const auto sent = message_of(t.effects.back());
    REQUIRE(sent.has_value());
    CHECK(summary_message(t, 0, message_bytes(sent->second), false).colony == 0);  // the click opens the right colony

    // With the original's tables the record has the byte only, as the original writes it.
    TurnState original;
    push_message(original, 0, settlers_message(300, 1, 0, false));
    const auto kept = message_of(original.effects.back());
    REQUIRE(kept.has_value());
    CHECK(kept->second.u8(2) == (300 & 0xFF));
    CHECK(kept->second.u8(8) == 0);
}

TEST_CASE("star limits: a finished refit is told as one, a new ship on a planet above 255 is not (#933)",
          "[sim][turn][large]") {
    constexpr int kRefitText = 84, kNewShipText = 83;
    const auto done = [](int planet, bool refit) {
        Message m = colony_message(ColonyNote::produced, planet).w(4, -100).w(6, -1);
        return refit ? m.b(kColonyPlanetHigh, m.u8(kColonyPlanetHigh) | kColonyRefitMark) : m;
    };
    TurnState large;
    enlarge(large);
    large.num_stars = kStars;
    colony_at(large, 0, 0, kFarPlanet, kFarStar, 1);
    TurnState original;
    for (const bool refit : {false, true}) {
        INFO("refit " << refit);
        const int text = refit ? kRefitText : kNewShipText;
        push_message(large, 0, done(kFarPlanet, refit));
        const auto far_away = message_of(large.effects.back());
        REQUIRE(far_away.has_value());
        const SummaryMessage shown = summary_message(large, 0, message_bytes(far_away->second), false);
        REQUIRE_FALSE(shown.parts.empty());
        CHECK(shown.parts.front().r_string == text);
        CHECK(shown.colony == 0);
        // The original's record: byte 8 is 1 for a refit and 0 for a new ship, whatever the planet.
        for (const int planet : {5, 300}) {
            push_message(original, 0, done(planet, refit));
            const auto sent = message_of(original.effects.back());
            REQUIRE(sent.has_value());
            CHECK(sent->second.u8(8) == (refit ? 1 : 0));
            const SummaryMessage told = summary_message(original, 0, message_bytes(sent->second), false);
            REQUIRE_FALSE(told.parts.empty());
            CHECK(told.parts.front().r_string == text);
        }
    }
}

TEST_CASE("star limits: an offer and the messages name a star above 127", "[sim][diplomacy][large]") {
    DiplomacyState s;
    s.core.num_players = 2;
    s.hooks.star_offer = [](int, int, int) { return kFarStar; };
    s.hooks.star_offer_ok = [](int star, int, int) { return star == kFarStar; };
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    Diplomacy d(s, rules->diplomacy, rules->research);
    CHECK(d.offer_assembly(0, 1, 6, 0, 0, 0, 1) == 1);  // level 6, only a star may be offered
    CHECK(s.offer_star == kFarStar);

    TurnState t;
    enlarge(t);
    for (int k = 0; k < 3; ++k) {
        t.stars.w8(kFarStar, k, "Far"[k]);
    }
    const Message lost = make_message(MessageKind::warp_beast).w(2, 0).b(4, kFarStar).b(5, 0xFF).b(7, 1);
    const SummaryMessage shown = summary_message(t, 0, message_bytes(lost), false);
    REQUIRE(shown.parts.size() == 1);
    REQUIRE(shown.parts[0].values.size() == 2);
    CHECK(shown.parts[0].values[1].name == "Far");
}

TEST_CASE("star limits: a deserted colony waits for colonists on their way to a planet above 255", "[economy][large]") {
    constexpr int kCount = 0x40, kList = 0x42;
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = EconomyRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    const auto given_up = [&rules](int planet) {
        EconomyState s;
        enlarge(s);
        colony_at(s, 0, 0, planet, 40, 0);  // nobody lives there and no building stands
        s.players.w16(0, kCount, 1);
        // a colonist for planet 700: the byte in bits 8 to 15, the rest from bit 26 on
        s.players.w32(0, kList, (static_cast<std::uint32_t>(kFarPlanet & 0xFF) << 8) | (3U << 20) | (2U << 26));
        bool gone = false;
        Economy e(s, *rules);
        e.set_abandoned_colony([](int, int) {}, [&gone](int) { gone = true; });
        e.apply_all_colony_changes();
        return gone;
    };
    CHECK_FALSE(given_up(kFarPlanet));
    CHECK(given_up(kFarPlanet & 0xFF));  // the planet the byte alone would name: nobody comes
}

TEST_CASE("star limits: the spies' report names the colony on a planet above 255", "[espionage][large]") {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    TurnState t;
    enlarge(t);
    t.stardate = 35010;
    t.num_stars = kStars;
    for (int l = 0; l < kLeaderSlotCount; ++l) {
        t.leaders.w8(l, 0x3A, 0xFF);
    }
    colony_at(t, 0, 1, kFarPlanet, kFarStar, 3);
    t.colonies.w8(0, 0x136 + 20, 1);
    t.players.w8(0, 0x28, 100);
    t.players.w8(1, 0x28, 100);
    t.players.w8(0, 0x8A8, 127);              // the best spies there can be
    t.players.w8(0, 0xE57 + 1, 63 | 1 << 6);  // sabotage
    TurnHooks hooks;
    for (int s = 1; s <= kTurnStepCount; ++s) {
        if (s != kStepSpyTurn) {
            hooks.replace[static_cast<std::size_t>(s)] = [](TurnState&) {};
        }
    }
    REQUIRE(run_turn(t, *rules, hooks).ok);
    for (const PlayerId told : {PlayerId{0}, PlayerId{1}}) {
        const auto deed = next_spy_deed(t, told);
        REQUIRE(deed.has_value());
        CHECK(deed->sabotage);
        CHECK(deed->building == 20);
        CHECK(int{deed->planet} == kFarPlanet);
    }
}

TEST_CASE("star limits: the message of a building sold for want of money names a planet above 255 (#715)",
          "[sim][turn][large]") {
    constexpr int kTreasury = 0x32, kNet = 0xB2, kBuildings = 0x136, kSold = 22, kEconomyStep = 31;
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    TurnState t;
    enlarge(t);
    t.num_stars = kStars;
    t.num_planets = t.planets.count();
    t.stardate = 35010;
    for (int l = 0; l < kLeaderSlotCount; ++l) {
        t.leaders.w8(l, 0x3A, 0xFF);
        t.leaders.w16(l, 0x35, 0xFFFF);
    }
    t.players.w8(0, 0x28, 100);
    t.players.w16(0, 0x29, 0xFFFF);
    t.players.w16(1, 0x29, 0xFFFF);
    colony_at(t, 0, 0, kFarPlanet, kFarStar, 1);
    colony_at(t, 1, 0, kFarPlanet & 0xFF, 40, 1);  // the planet a byte would name
    t.colonies.w8(0, kBuildings + kSold, 1);
    t.players.w32(0, kTreasury, -20);
    t.players.w16(0, kNet, -5);
    TurnHooks hooks;
    for (int s = 1; s <= kTurnStepCount; ++s) {
        if (s != kEconomyStep) {
            hooks.replace[static_cast<std::size_t>(s)] = [](TurnState&) {};
        }
    }
    REQUIRE(run_turn(t, *rules, hooks).ok);
    CHECK(t.colonies.u8(0, kBuildings + kSold) == 0);
    int sold = 0;
    for (const auto& e : t.effects) {
        const auto sent = message_of(e);
        if (sent && sent->second.kind == static_cast<int>(MessageKind::colony) && sent->second.u8(3) == 0) {
            ++sold;
            CHECK(sent->second.i16(4) == kSold);
            CHECK(summary_message(t, 0, message_bytes(sent->second), false).colony == 0);
        }
    }
    CHECK(sold == 1);
}

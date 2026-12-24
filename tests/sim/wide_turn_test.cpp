// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The arrays and masks per empire that live only while the program runs, in a game with 13 empires (#434, #565): the
// small turn steps and the battle search give the same in records for 8 and for 13 empires, whatever numbers the
// empires have, with the same random numbers. The generated games are those of the computer players' tests.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "ai_support.hpp"
#include "openmoo2/sim/battles.hpp"
#include "openmoo2/sim/combat.hpp"
#include "openmoo2/sim/commands.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/sim/turn.hpp"
#include "openmoo2/sim/turn_small.hpp"
#include "wide_support.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

namespace {

bool has(const std::string& text, const char* part) {
    return text.find(part) != std::string::npos;
}

TurnRules classic_turn_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    auto rules = TurnRules::from_rule_file(*file);
    REQUIRE(rules.has_value());
    return std::move(*rules);
}

// The empires of a case keep their order and the last one is number 12; the empty records take the numbers left.
Places up_to_12(int players) {
    Places to{};
    std::set<int> used;
    const int step = players <= 6 ? 2 : 1;
    for (int e = 0; e < players; ++e) {
        to[static_cast<std::size_t>(e)] = 12 - (players - 1 - e) * step;
        used.insert(to[static_cast<std::size_t>(e)]);
    }
    for (int e = players, free = 0; e < 8; ++e) {
        while (used.contains(free)) {
            ++free;
        }
        to[static_cast<std::size_t>(e)] = free;
        used.insert(free);
    }
    return to;
}

// The state with records for 13 empires; the numbers without an empire of the case are out of the game.
EconomyState moved_state(const EconomyState& s, const Places& to, int players) {
    EconomyState w = wide_state(s, to, 13);
    for (int p = 0; p < 13; ++p) {
        if (std::find(to.begin(), to.begin() + players, p) == to.begin() + players) {
            w.players.w8(p, 0x24, 1);
        }
    }
    return w;
}

TurnState turn_of(const EconomyState& s, int stars) {
    TurnState t;
    t.players = s.players;
    t.colonies = s.colonies;
    t.planets = s.planets;
    t.stars = s.stars;
    t.leaders = s.leaders;
    t.ships = s.ships;
    t.events = s.events;
    t.num_players = s.num_players;
    t.num_colonies = s.num_colonies;
    t.num_ships = s.num_ships;
    t.num_stars = stars;
    t.rng = s.rng;
    t.stardate = 35013;
    return t;
}

EconomyState economy_of(const TurnState& t, const EconomyState& start) {
    EconomyState s = start;
    s.players = t.players;
    s.colonies = t.colonies;
    s.planets = t.planets;
    s.stars = t.stars;
    s.leaders = t.leaders;
    s.ships = t.ships;
    s.rng = t.rng;
    return s;
}

// Finds on every third star, so that the discoveries have something to give.
void add_finds(EconomyState& s, int stars) {
    constexpr std::array<int, 5> kFinds{2, 3, 7, 8, 10};
    for (int star = 0; star < stars; star += 3) {
        s.stars.w8(star, 0x28, kFinds[static_cast<std::size_t>(star / 3) % kFinds.size()]);
    }
}

// The ships of the narrow game at their owners' places equal those of the wide one.
void same_ships(const EconomyState& narrow, const EconomyState& wide, const Places& to) {
    const RecordTable want = wide_state(narrow, to, wide.num_players).ships;
    int bad = 0;
    for (int i = 0; i < want.count(); ++i) {
        for (int b = 0; b < want.record_size(); ++b) {
            if (want.u8(i, b) != wide.ships.u8(i, b) && ++bad <= 3) {
                FAIL_CHECK("ship " << i << " byte " << b << ": " << want.u8(i, b) << " expected, got "
                                   << wide.ships.u8(i, b));
            }
        }
    }
    CHECK(bad == 0);
}

// The steps that count per empire, one after the other. `rotating` = also those that start with the empire whose turn
// it is by the date: they depend on how many empires there are.
void small_steps(TurnState& t, const TurnRules& r, bool rotating) {
    crew_training(t, r.small, r.leaders);
    star_discoveries(t, r.small, star_presence(t));
    star_blockade_pass(t, [&t](int amount, int blocker, int blocked, int star) {
        t.effects.push_back({0, "test", {amount, blocker, blocked, star}});
    });
    PerEmpire<int> drive{};
    for (int p = 0; p < layout_of(t.players).slots; ++p) {
        drive[static_cast<std::size_t>(p)] = 1 + t.players.u8(p, 0x26) % 5;
    }
    ships_refresh(t, drive, [](int type, int hull) { return 3 * type + hull; });
    star_hold_marks(t);
    record_history(t, r.economy);
    if (rotating) {
        star_controller_pass(t, 100);
        ship_slots_reserve(t, r.small, 0);
    }
}

// The battle search with battles that the side with more ships wins.
int fight(EconomyState& s, int stars, PerEmpire<std::uint8_t>& interesting) {
    BattleEnv env;
    env.strength = [&s](int ship, int) { return 10 + s.ships.u8(ship, 0x10) * 7; };
    env.bomb_strengths = [](int) { return std::array<int, 4>{4, 3, 2, 1}; };
    env.colony_value = [](int colony, int) { return 5 + colony % 7; };
    env.remove_ship = [&s](int ship) { s.ships.w8(ship, 0x64, 5); };
    env.strategic = [](const BattleFight& f) {
        return f.fa.size() > f.fd.size() ? 1 : f.fa.size() < f.fd.size() ? -1 : 0;
    };
    env.human_target = [](int, int) { return std::pair<int, int>{-1, -1}; };
    BattleSearch search(s, stars, 1, 0, env);
    search.interesting = &interesting;
    search.run();
    search.eliminated_players();
    return search.battles;
}

}  // namespace

TEST_CASE("turn with 13 empires: the small steps give what they give in records for eight", "[sim][turn][empires]") {
    const TurnRules r = classic_turn_rules();
    int finds = 0;
    for (const auto& c : ai_cases::all()) {
        EconomyState start = make_ai_state(c);
        add_finds(start, c.stars);
        for (const bool last_is_12 : {false, true}) {
            const Places to = last_is_12 ? up_to_12(c.players) : kSame;
            EconomyState there = last_is_12 ? moved_state(start, to, c.players) : wide_state(start, to, c.players);
            TurnState narrow = turn_of(start, c.stars);
            TurnState wide = turn_of(there, c.stars);
            small_steps(narrow, r, !last_is_12);
            small_steps(wide, r, !last_is_12);
            const std::string tag = std::string{c.name} + (last_is_12 ? " as 12" : " same numbers");
            INFO(tag);
            const EconomyState a = economy_of(narrow, start);
            const EconomyState b = economy_of(wide, there);
            expect_same(a, b, to, c.players, tag);
            same_ships(a, b, to);
            CHECK(narrow.effects.size() == wide.effects.size());
            for (int star = 0; star < c.stars; ++star) {
                finds += EmpireLayout::is_find(narrow.stars.u8(star, 0x28)) ? 1 : 0;
            }
        }
    }
    CHECK(finds > 20);
}

TEST_CASE("battles with 13 empires: the search finds the battles it finds with eight", "[sim][battles][empires]") {
    int battles = 0;
    for (const auto& c : ai_cases::all()) {
        EconomyState start = make_ai_state(c);
        for (int p = 0; p < c.players; ++p) {  // everybody at war with everybody
            for (int q = 0; q < c.players; ++q) {
                start.players.w8(p, 0x627 + q, p == q ? 0 : 4);
            }
        }
        for (int i = 0; i < start.num_ships; ++i) {  // the fleets meet at a few stars
            const int owner = start.ships.u8(i, 0x63);
            const bool nobody = (owner >= c.players && owner < 8) || owner == 0xFF;  // a free slot
            start.ships.w8(i, 0x64, nobody ? 5 : 0);
            start.ships.w16(i, 0x65, i % std::min(4, c.stars));
        }
        for (const bool last_is_12 : {false, true}) {
            const Places to = last_is_12 ? up_to_12(c.players) : kSame;
            EconomyState narrow = start;
            EconomyState wide = last_is_12 ? moved_state(start, to, c.players) : wide_state(start, to, c.players);
            PerEmpire<std::uint8_t> told{};
            PerEmpire<std::uint8_t> told_wide{};
            const std::string tag = std::string{c.name} + (last_is_12 ? " as 12" : " same numbers");
            INFO(tag);
            const int n = fight(narrow, c.stars, told);
            CHECK(fight(wide, c.stars, told_wide) == n);
            expect_same(narrow, wide, to, c.players, tag);
            same_ships(narrow, wide, to);
            for (int e = 0; e < c.players; ++e) {
                CHECK(told[static_cast<std::size_t>(e)] ==
                      told_wide[static_cast<std::size_t>(to[static_cast<std::size_t>(e)])]);
            }
            battles += n;
        }
    }
    INFO(battles << " battles");
    CHECK(battles > 60);
}

TEST_CASE("battles with 13 empires: presence has a row for each empire", "[sim][battles][empires]") {
    EconomyState s;
    s.players = RecordTable(wide::kPlayer, wide::kSlots);
    s.num_players = 13;
    s.num_ships = 14;
    for (int i = 0; i < 14; ++i) {
        s.ships.w8(i, 0x63, i < 13 ? i : kLayout13.code(SpecialOwner::monster_2));
        s.ships.w8(i, 0x64, 0);
        s.ships.w16(i, 0x65, i % 3);
    }
    BattleSearch b(s, 4, 1, 0, BattleEnv{});
    b.build_presence();
    for (int star = 0; star < 4; ++star) {
        for (int e = 0; e < 13; ++e) {
            INFO("star " << star << ", empire " << e);
            CHECK(b.presence.at(star, e, 6) == (star == e % 3 ? 1 : 0));
            CHECK(b.presence.at(star, e, 7) == 0);
        }
        CHECK(b.presence.nonplayer.at(static_cast<std::size_t>(star)) ==
              (star == 1   ? 1U << kLayout13.special_index(kLayout13.code(SpecialOwner::monster_2))
               : star == 4 ? 1U
                           : 0U));
    }
}

TEST_CASE("battles with 13 empires: every side has its own values", "[sim][combat][empires]") {
    // Places: with 8 empires the original's, with 13 one for each side.
    for (int code = 0; code < 32; ++code) {
        CHECK(kLayout8.side_place(code) == code);
        CHECK(kLayout8.side_slot(code) == (code & 15));
    }
    std::set<int> slots;
    for (int k = 0; k < kLayout13.sides(); ++k) {
        CHECK(kLayout13.side_place(kLayout13.side_at(k)) == k);
        slots.insert(kLayout13.side_slot(kLayout13.side_at(k)));
    }
    CHECK(slots.size() == static_cast<std::size_t>(kLayout13.sides()));

    const TurnRules r = classic_turn_rules();
    CombatState narrow(2, 1, 8, 1);
    CombatState wide(2, 1, 1, 1);
    wide.players = RecordTable(wide::kPlayer, wide::kSlots);
    for (int e = 0; e < 9; ++e) {  // 8 = the invaders
        narrow.fighter_beam_weapon[static_cast<std::size_t>(e)] = 10 + e;
        narrow.fighter_bomb_weapon[static_cast<std::size_t>(e)] = 30 + e;
        const auto there = static_cast<std::size_t>(e < 8 ? e : kLayout13.side_place(24));
        wide.fighter_beam_weapon[there] = 10 + e;
        wide.fighter_bomb_weapon[there] = 30 + e;
    }
    wide.fighter_beam_weapon[12] = 77;
    const Combat a(narrow, r.combat);
    const Combat b(wide, r.combat);
    for (int code = 0; code < 15; ++code) {  // the guardian and the monsters read the entries of the first empires
        const int there = code < 8 ? code : code - 8 + 24;
        INFO("side " << code);
        CHECK(a.fighter_beam_weapon(code) == b.fighter_beam_weapon(there));
        CHECK(a.fighter_bomb_weapon(code) == b.fighter_bomb_weapon(there));
    }
    CHECK(b.fighter_beam_weapon(12) == 77);
    wide.reset_ordnance();
    for (int k = 0; k < kLayout13.sides(); ++k) {
        wide.set_ordnance(kLayout13.side_at(k), 100 + k);
    }
    for (int k = 0; k < kLayout13.sides(); ++k) {
        CHECK(wide.ordnance_of(kLayout13.side_at(k)) == 100 + k);
    }
}

TEST_CASE("battles with 13 empires: the text of a state keeps the values of every side", "[sim][tactical][empires]") {
    TacticalState narrow;
    narrow.side_mode[14] = 2;
    const std::string old = format_tactical_state(narrow, {});
    CHECK(has(old, "\narray side_mode 0 0 0 0 0 0 0 0 0 0 0 0 0 0 2\n"));  // 15 values, as before
    CHECK(has(old, "\narray fighter_beam 0 0 0 0 0 0 0 0 0\n"));
    const auto read = parse_tactical_state(old);
    REQUIRE(read.has_value());
    CHECK(compare_tactical_states(read->state, narrow).empty());

    TacticalState wide;
    wide.side_mode[19] = 3;
    wide.end_flags[12] = 1;
    wide.combat.fighter_beam_weapon[13] = 9;
    // The values alone: the player table of the text has the original's record size until the save has wide records.
    const std::string with_8 = format_tactical_state(wide, {});
    CHECK_FALSE(has(with_8, " 3\n"));
    wide.combat.players = RecordTable(wide::kPlayer, wide::kSlots);
    const std::string text = format_tactical_state(wide, {});
    CHECK(has(text, "\narray side_mode 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 3\n"));
    CHECK(has(text, "\narray fighter_beam 0 0 0 0 0 0 0 0 0 0 0 0 0 9\n"));
}

TEST_CASE("orders with 13 empires: the text takes empire 12, a game with eight refuses it", "[sim][command][empires]") {
    const TurnRules r = classic_turn_rules();
    for (const std::string text : {"tax 12 20", "ignore 12 3", "break 12 3 1", "scrap 12 5", "rename-ship 12 5 Abc"}) {
        const auto command = parse_command(text);
        INFO(text);
        REQUIRE(command.has_value());
        CHECK(command->player == 12);
        TurnState t;
        t.num_players = 8;
        CHECK(apply_command(t, r, *command).refusal == CommandRefusal::unknown_player);
    }
    CHECK_FALSE(parse_command("tax 13 20").has_value());
}

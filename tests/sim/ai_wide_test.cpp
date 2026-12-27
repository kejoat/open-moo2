// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The tables of the computer players in a game with 13 empires (#434, #551): eight empires fill rows of 13 with the
// values they fill rows of 8 with, whatever their numbers are, and draw the same random numbers.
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
#include "openmoo2/sim/ai_fleets.hpp"
#include "openmoo2/sim/battles.hpp"
#include "wide_support.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

namespace {

// The rule groups of the computer players.
struct Rules {
    EconomyRules economy = classic_economy_rules();
    AiRules ai = classic_ai_rules();
    MovementRules movement{};
    LeaderRules leaders{};
    DesignRules design{};
    CombatRules combat{};
    ResearchRules research{};
    Rules() {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        movement = MovementRules::from_rule_file(*file).value();
        leaders = LeaderRules::from_rule_file(*file).value();
        design = DesignRules::from_rule_file(*file).value();
        combat = CombatRules::from_rule_file(*file).value();
        research = ResearchRules::from_rule_file(*file).value();
    }
};

// One game with everything its computer players work on.
struct Game {
    EconomyState s;
    Ai ai;
    MovementState ms{};
    AiFleetData fd{};
    AiFleetEnv globals{};
    AiDesignEnv designs{};
    Game(const EconomyState& start, const Rules& r, int stars) : s(start), ai(s, r.economy, r.ai) {
        designs.design = &r.design;
        designs.crew = &r.combat.crew;
        designs.refit_list = &fd.refit_list;
        designs.tactical_off = 1;
        ai.set_design_env(&designs);
        ai.set_num_stars(stars);
        ai.set_num_planets(5 * stars);
        globals.num_stars = stars;
        globals.num_planets = 5 * stars;
        globals.difficulty = s.difficulty;
        globals.design = &r.design;
        globals.combat = &r.combat;
        globals.research = &r.research;
    }
    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;
    ~Game() = default;
    // Turn step 5: every table.
    void data(const Rules& r) {
        ai.data_pass(globals.num_stars, r.movement.black_hole_radius);
        ai.strengths() = ai.strength_pass();
        AiFleets(ai, ms, r.movement, r.leaders, fd, globals).data_tables();
    }
    // Turn steps 12 to 14: the needs, the colony planners, the fleet planners.
    void needs() { ai.needs() = ai.compute_empire_needs(ai.strengths()); }
    void colonies() { ai.planner_pass(true); }
    void fleets(const Rules& r) { AiFleets(ai, ms, r.movement, r.leaders, fd, globals).fleet_pass(); }
};

// Counts the compared values and names the first that differ.
struct Compare {
    std::string tag;
    int values = 0;
    int filled = 0;  // values that are not 0
    int bad = 0;
    void operator()(const char* table, int row, int e, int other, std::int64_t a, std::int64_t b) {
        ++values;
        filled += a != 0 ? 1 : 0;
        if (a != b && ++bad <= 5) {
            FAIL_CHECK(tag << ": " << table << " row " << row << " empire " << e << " / " << other << ": " << a
                           << " with 8, " << b << " with 13");
        }
    }
};

// A little-endian value in a table kept as bytes.
std::uint32_t word(const ByteTable& t, std::size_t at, int bytes) {
    std::uint32_t v = 0;
    for (int k = bytes - 1; k >= 0; --k) {
        v = (v << 8) | t.values().at(at + static_cast<std::size_t>(k));
    }
    return v;
}

// Every value of every table; empire e of `a` is empire to[e] of `b`. `ratings`: also the ratings (they count empires
// that are out as well).
void compare_tables(Compare& same, const Game& a, const Game& b, const Places& to, bool ratings) {
    const AiData& da = a.ai.data();
    const AiData& db = b.ai.data();
    const AiRows ra = da.rows;
    const AiRows rb = db.rows;
    REQUIRE(ra.slots == 8);
    REQUIRE(rb.slots == 13);
    REQUIRE(a.fd.rows == ra);
    REQUIRE(b.fd.rows == rb);
    const int stars = a.globals.num_stars;
    const int players = a.s.num_players;
    const auto at = [&to](int e) { return to[static_cast<std::size_t>(e)]; };
    const auto moved = [&at](int mask) {
        int bits = 0;
        for (int e = 0; e < 8; ++e) {
            bits |= ((mask >> e) & 1) != 0 ? 1 << at(e) : 0;
        }
        return bits;
    };
    for (int k = 0; k < a.s.num_colonies * kAiColonyInfo; ++k) {
        const int v = da.colony[static_cast<std::size_t>(k)];
        const bool race = k % kAiColonyInfo == 0 && a.s.colonies.i8(k / kAiColonyInfo, 0) != -1 && v < 8;
        same("colony", k, 0, 0, race ? at(v) : v, db.colony[static_cast<std::size_t>(k)]);
    }
    CHECK(da.enroute_human == db.enroute_human);
    for (int i = 0; i < a.s.num_ships; ++i) {
        for (int s = 0; s < stars; ++s) {
            same("ship_turns", i, a.s.ships.i8(i, 0x63), s,
                 a.fd.ship_turns[static_cast<std::size_t>(i * a.fd.ship_row() + s)],
                 b.fd.ship_turns[static_cast<std::size_t>(i * b.fd.ship_row() + s)]);
        }
    }
    CHECK(a.fd.ship_turns2 == b.fd.ship_turns2);
    CHECK(a.fd.ship_list_count == b.fd.ship_list_count);
    CHECK(a.fd.ship_list == b.fd.ship_list);
    CHECK(a.fd.bomb == b.fd.bomb);
    CHECK(a.fd.refit_gain == b.fd.refit_gain);
    for (int s = 0; s < stars; ++s) {
        const auto n = static_cast<std::size_t>(s);
        same("range", s, 0, 0, moved(da.range[n]), db.range[n]);
        same("range_ext", s, 0, 0, moved(da.range_ext[n]), db.range_ext[n]);
        same("star", s, 0, 0, da.star[ra.star(s)], db.star[rb.star(s)]);
    }
    for (int e = 0; e < players; ++e) {
        const int w = at(e);
        for (int off = 0; off < AiRows::kInfoKnown; ++off) {
            same("info", off, e, 0, da.empire_u8(e, off), db.empire_u8(w, off));
        }
        for (int foe = 0; foe < players; ++foe) {
            same("known", 0, e, foe, da.knows(e, foe) ? 1 : 0, db.knows(w, at(foe)) ? 1 : 0);
            same("info strength", 0, e, foe, word(da.empire, ra.info(e, AiRows::strength(foe)), 4),
                 word(db.empire, rb.info(w, AiRows::strength(at(foe))), 4));
        }
        for (int i = 0; i < a.s.num_ships; ++i) {
            same("strength_neb", i, e, 0, word(a.fd.strength_neb, 2 * ra.at(i, e), 2),
                 word(b.fd.strength_neb, 2 * rb.at(i, w), 2));
        }
        for (int k = 0; k < da.planet_slots; ++k) {
            const auto pa = static_cast<std::size_t>(e * da.planet_slots + k);
            const auto pb = static_cast<std::size_t>(w * da.planet_slots + k);
            same("planet_worth", k, e, 0, da.planet_worth[pa], db.planet_worth[pb]);
            same("base_worth", k, e, 0, word(a.fd.base_worth, 2 * pa, 2), word(b.fd.base_worth, 2 * pb, 2));
            same("colony_worth", k, e, 0, word(a.fd.colony_worth, 2 * ra.at(k, e), 2),
                 word(b.fd.colony_worth, 2 * rb.at(k, w), 2));
        }
        for (int s = 0; s <= stars; ++s) {
            same("fleet", s, e, 0, word(a.fd.fleet, static_cast<std::size_t>(e * a.fd.fleet_row() + 2 * s), 2),
                 word(b.fd.fleet, static_cast<std::size_t>(w * b.fd.fleet_row() + 2 * s), 2));
        }
        for (std::size_t k = 0; k < refit_block(a.fd.ships); ++k) {
            same("refit_list", static_cast<int>(k), e, 0,
                 a.fd.refit_list[static_cast<std::size_t>(e) * refit_block(a.fd.ships) + k],
                 b.fd.refit_list[static_cast<std::size_t>(w) * refit_block(a.fd.ships) + k]);
        }
        for (std::size_t k = 0; ratings && k < kRatingRecord; ++k) {
            same("tech", static_cast<int>(k), e, 0, a.fd.tech[static_cast<std::size_t>(e) * kRatingRecord + k],
                 b.fd.tech[static_cast<std::size_t>(w) * kRatingRecord + k]);
        }
        for (int s = 0; s < stars; ++s) {
            for (int k = 0; k < AiRows::kCounters; ++k) {
                same("star counter", s, e, k, da.counts(s, e)[k], db.counts(s, w)[k]);
            }
            same("star_value", s, e, 0, word(a.fd.star_value, 4 * ra.at(s, e), 4),
                 word(b.fd.star_value, 4 * rb.at(s, w), 4));
            same("star_threat", s, e, 0, word(a.fd.star_threat, 4 * ra.at(s, e), 4),
                 word(b.fd.star_threat, 4 * rb.at(s, w), 4));
            same("visible", s, e, 0, a.fd.visible[ra.at(s, e)], b.fd.visible[rb.at(s, w)]);
            for (int t = 0; t < kAiTurns; ++t) {
                same("enroute", s, e, t, da.enroute[ra.turn(s, e, t)], db.enroute[rb.turn(s, w, t)]);
                for (int foe = 0; foe < players; ++foe) {
                    same("at_star", s, e, foe, word(a.fd.at_star, 4 * ra.foe_turn(s, e, foe, t), 4),
                         word(b.fd.at_star, 4 * rb.foe_turn(s, w, at(foe), t), 4));
                    same("reach", s, e, foe, word(a.fd.reach, 4 * ra.foe_turn(s, e, foe, t), 4),
                         word(b.fd.reach, 4 * rb.foe_turn(s, w, at(foe), t), 4));
                }
            }
            for (int d = 0; d < stars; ++d) {
                same("turns", s, e, d, a.fd.turns[a.fd.turns_at(s, d, e)], b.fd.turns[b.fd.turns_at(s, d, w)]);
                same("stop_cache", s, e, d, word(a.fd.stop_cache, a.fd.stop_at(s, d, e), 4),
                     word(b.fd.stop_cache, b.fd.stop_at(s, d, w), 4));
            }
        }
    }
}

// The parts of the needs table and their bytes per empire.
using NeedsPlace = int (*)(int);
constexpr std::array<std::pair<NeedsPlace, int>, 6> kNeeds{{{&AiNeeds::ships, 0x38},
                                                            {&AiNeeds::strength, 12},
                                                            {&AiNeeds::transports, 2},
                                                            {&AiNeeds::spies, 2},
                                                            {&AiNeeds::colony_ships, 3},
                                                            {&AiNeeds::wanted_freight, 1}}};

}  // namespace

TEST_CASE("ai tables with 13 empires: eight used rows hold what the tables for eight hold", "[ai][fleets][empires]") {
    const Rules r;
    Compare same;
    for (const auto& c : ai_cases::all()) {
        const EconomyState start = make_ai_state(c);
        Game narrow(start, r, c.stars);
        Game wide(wide_state(start, kSame, start.num_players), r, c.stars);
        same.tag = c.name;
        narrow.data(r);
        wide.data(r);
        compare_tables(same, narrow, wide, kSame, true);
        for (int i = 0; i < c.ships; ++i) {
            for (int e = 0; e < c.players; ++e) {
                same("strength", i, e, 0, narrow.ai.strengths().values().at(AiRows{8}.at(i, e)),
                     wide.ai.strengths().values().at(AiRows{13}.at(i, e)));
            }
        }
        expect_same(narrow.s, wide.s, kSame, 8, same.tag + " data pass");
        // The needs, the colonies and the fleets of a turn, on these tables.
        narrow.needs();
        wide.needs();
        for (int e = 0; e < c.players; ++e) {
            for (const auto& [place, size] : kNeeds) {
                for (int k = 0; k < size; ++k) {
                    same("needs", size, e, k, narrow.ai.needs().u8(place(e) + k), wide.ai.needs().u8(place(e) + k));
                }
            }
        }
        narrow.colonies();
        wide.colonies();
        expect_same(narrow.s, wide.s, kSame, 8, same.tag + " colony planners");
        narrow.fleets(r);
        wide.fleets(r);
        expect_same(narrow.s, wide.s, kSame, 8, same.tag + " fleet pass");
        CHECK(wide_state(narrow.s, kSame, c.players).ships.bytes() == wide.s.ships.bytes());
    }
    INFO(same.values << " values, " << same.filled << " not 0");
    CHECK(same.bad == 0);
    CHECK(same.filled > 10000);
}

TEST_CASE("ai tables with 13 empires: the last empire is number 12 and has entries of its own",
          "[ai][fleets][empires]") {
    const Rules r;
    Compare same;
    for (const auto& c : ai_cases::all()) {
        // The empires keep their order and the last one is 12; the numbers between them are empires that are out.
        const int step = c.players <= 6 ? 2 : 1;
        Places to{};
        std::set<int> used;
        for (int e = 0; e < c.players; ++e) {
            to[static_cast<std::size_t>(e)] = 12 - (c.players - 1 - e) * step;
            used.insert(to[static_cast<std::size_t>(e)]);
        }
        const std::set<int> playing = used;
        for (int e = c.players; e < 8; ++e) {  // the empty records go to free numbers
            int free = 0;
            while (used.contains(free)) {
                ++free;
            }
            to[static_cast<std::size_t>(e)] = free;
            used.insert(free);
        }
        const EconomyState start = make_ai_state(c);
        EconomyState moved = wide_state(start, to, 13);
        for (int p = 0; p < 13; ++p) {
            if (!playing.contains(p)) {
                moved.players.w8(p, 0x24, 1);  // out
                for (int q = 0; q < 13; ++q) {
                    moved.players.w8_of(q, 0x584, p, 0);  // the empty records of the case hold contact bytes
                }
            }
        }
        Game narrow(start, r, c.stars);
        Game wide(moved, r, c.stars);
        same.tag = c.name;
        narrow.data(r);
        wide.data(r);
        compare_tables(same, narrow, wide, to, false);
        CHECK(narrow.s.rng.seed() == wide.s.rng.seed());
        CHECK(wide.s.faults() == narrow.s.faults());
    }
    INFO(same.values << " values, " << same.filled << " not 0");
    CHECK(same.bad == 0);
    CHECK(same.filled > 10000);
}

TEST_CASE("ai tables with 13 empires: no two entries share a place", "[ai][fleets][empires]") {
    for (const int slots : {8, 13}) {
        const AiRows rows{slots};
        std::set<std::size_t> stars;
        std::set<std::size_t> infos;
        std::set<std::size_t> foes;
        for (int s = 0; s < 3; ++s) {
            stars.insert(rows.star(s));
            for (int e = 0; e < slots; ++e) {
                for (int k = 0; k < AiRows::kCounters; ++k) {
                    stars.insert(rows.counter(s, e, k));
                }
                for (int foe = 0; foe < slots; ++foe) {
                    for (int t = 0; t < kAiTurns; ++t) {
                        foes.insert(rows.foe_turn(s, e, foe, t));
                    }
                }
            }
        }
        CHECK(stars.size() == rows.star(3));
        CHECK(foes.size() == rows.foe_turn(3, 0, 0, 0));
        for (int e = 0; e < slots; ++e) {
            for (int off = 0; off < AiRows::kInfoKnown; ++off) {
                infos.insert(rows.info(e, off));
            }
            for (int other = 0; other < slots; ++other) {
                infos.insert(rows.info(e, AiRows::known(other)));
                for (int b = 0; b < 4; ++b) {
                    infos.insert(rows.info(e, AiRows::strength(other) + b));
                }
            }
        }
        CHECK(infos.size() == static_cast<std::size_t>(slots * (AiRows::kInfoKnown + 5 * slots)));
        CHECK(*infos.rbegin() < rows.info(slots, 0));
    }
    // The original's sizes and places.
    CHECK(AiRows{}.star_record() == 0x31);
    CHECK(AiRows{}.info_record() == 0x3A);
    CHECK(AiRows{}.foe_turn(2, 3, 4, 5) * 4 == std::size_t{2 * 0xA00 + 3 * 0x140 + 4 * 0x28 + 5 * 4});
    // The needs: 76 bytes for each of 13 empires, the last one at the end of the table.
    std::set<int> needs;
    for (int e = 0; e < 13; ++e) {
        for (const auto& [place, size] : kNeeds) {
            for (int k = 0; k < size; ++k) {
                needs.insert(place(e) + k);
            }
        }
    }
    CHECK(needs.size() == 13 * 76);
    AiNeeds nm;
    nm.w8(*needs.rbegin(), 7);
    CHECK(nm.m.back() == 7);
}

TEST_CASE("battles with 13 empires: empire 12 and a monster are told apart in the mask of the sides",
          "[sim][battles][empires]") {
    EconomyState s;
    s.players = RecordTable(wide::kPlayer, wide::kSlots);
    s.num_players = 13;
    BattleSearch b(s, 4, 1, 0, BattleEnv{});
    const int monster = kLayout13.code(SpecialOwner::monster_3);
    b.presence.needs.assign(8, 0);
    b.presence.needs[2] = kLayout13.side_bit(12);
    b.presence.needs[3] = kLayout13.side_bit(12) | kLayout13.side_bit(monster);
    CHECK(b.pick_attacker(1) == -1);
    CHECK(b.pick_attacker(2) == 12);
    CHECK(b.pick_attacker(3) == monster);  // the sides that are no empires decide first
}

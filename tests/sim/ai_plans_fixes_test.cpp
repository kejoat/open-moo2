// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The faults in the plans of the computer players (#1735 to #1743): each with its switch off as in the original and
// with it on, on small worlds.
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "ai_support.hpp"
#include "diplomacy_support.hpp"
#include "openmoo2/sim/ai_fleets.hpp"
#include "openmoo2/sim/combat_rules.hpp"
#include "openmoo2/sim/espionage.hpp"
#include "openmoo2/sim/invaders.hpp"
#include "openmoo2/sim/rule_fixes.hpp"
#include "openmoo2/sim/ship_design.hpp"
#include "openmoo2/sim/turn.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::test;

namespace {

// Places in the records.
constexpr int kKind = 0x28, kGone = 0x24, kTech = 0x117, kContact = 0x584, kTreaty = 0x627, kSpies = 0xE57;
constexpr int kIndustry = 0xE9, kPops = 0x0A, kQueue = 0x115, kHuman = 100;

// The rules with one switch on or off.
struct Rules {
    EconomyRules economy = classic_economy_rules();
    MovementRules movement{};
    LeaderRules leaders{};
    TurnRules turn{};
    explicit Rules(bool fix, const std::string& id) {
        const auto file = content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules",
                                                 content::kClassicRuleSet);
        REQUIRE(file.has_value());
        movement = MovementRules::from_rule_file(*file).value();
        leaders = LeaderRules::from_rule_file(*file).value();
        turn.ai = AiRules::from_rule_file(*file).value();
        turn.design = DesignRules::from_rule_file(*file).value();
        turn.combat = CombatRules::from_rule_file(*file).value();
        turn.espionage = EspionageRules::from_rule_file(*file).value();
        apply_rule_fixes(turn, fix ? std::vector<std::string>{id} : std::vector<std::string>{});
    }
};

// The same, read from the files once only.
std::shared_ptr<const Rules> rules_with(bool fix, const std::string& id) {
    static std::map<std::pair<bool, std::string>, std::shared_ptr<const Rules>> known;
    auto& rules = known[{fix, id}];
    if (!rules) {
        rules = std::make_shared<const Rules>(fix, id);
    }
    return rules;
}

// Empire 0 is a person, the others are computer players who know everybody.
struct World {
    std::shared_ptr<const Rules> rules;
    EconomyState s{};
    AiDesignEnv designs{};
    Ai ai;
    World(bool fix, const std::string& id, int empires = 2)
        : rules(rules_with(fix, id)), ai(s, rules->economy, rules->turn.ai) {
        init_base(s);
        if (empires > 8) {
            s.players = RecordTable(wide::kPlayer, wide::kSlots);
        }
        s.num_players = empires;
        s.difficulty = 2;
        for (int p = 0; p < empires; ++p) {
            s.players.w8(p, kKind, p == 0 ? kHuman : 3);
        }
        designs.design = &rules->turn.design;
        designs.crew = &rules->turn.combat.crew;
        designs.tactical_off = 0;
        ai.set_design_env(&designs);
        ai.data().size_for(kAiStarSlots, kAiPlanetSlots, layout_of(s.players).slots, s.colonies.count());
        for (int p = 0; p < empires; ++p) {
            for (int q = 0; q < empires; ++q) {
                if (p != q) {
                    ai.data().empire[ai.data().rows.info(p, AiRows::known(q))] = 1;
                    s.players.w8_of(p, kContact, q, 1);
                }
            }
            put_info(p, 0xC, empires - 1);
            put_info(p, 0xA, empires - 1);
        }
    }
    void put_info(int p, int off, int v) {
        const std::size_t at = ai.data().rows.info(p, off);
        ai.data().empire[at] = static_cast<std::uint8_t>(v & 0xFF);
        ai.data().empire[at + 1] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
    }
    // Free ship records of empire 1: only then it can order a ship (Economy::create_ship).
    void free_records() {
        for (int i = s.num_ships; i < 50; ++i) {
            s.ships.w8(i, 0x63, 1);
            s.ships.w8(i, 0x64, 5);
        }
    }
    // A warship in orbit (mode 0) or in the yard (mode 6).
    int ship(int owner, int mode) {
        const int i = s.num_ships++;
        for (int k = 0; k < kShipRecord; ++k) {
            s.ships.w8(i, k, 0);
        }
        s.ships.w8(i, 0x63, owner);
        s.ships.w8(i, 0x64, mode);
        s.ships.w16(i, 0x74, -1);
        return i;
    }
};

}  // namespace

// ---- #1735 ---------------------------------------------------------------------------------------------------------

TEST_CASE("computer plans: a fleet above 32,767 makes them arm, not stop (#1735)", "[ai][fixes]") {
    for (const bool fix : {false, true}) {
        for (const int strength : {32767, 32768, 34020, 64000}) {
            INFO("strength " << strength << ", repaired " << fix);
            World w(fix, "fix.ai.strong_ships");
            w.s.players.w32(1, 0x32, 5000);  // rich enough to want warships
            w.s.players.w16(1, 0xB2, 2000);
            const int i = w.ship(0, 0);
            w.ai.strengths().assign(w.ai.data().rows.at(i + 1, 0), 0);
            w.ai.strengths()[w.ai.data().rows.at(i, 1)] = static_cast<std::uint16_t>(strength);
            const AiNeeds n = w.ai.compute_empire_needs(w.ai.strengths());
            const bool counts = fix || strength <= 32767;
            CHECK(n.i32(AiNeeds::strength(0)) == (counts ? strength : strength - 65536));
            // The same with the strong ship in the hands of empire 12.
            World wide(fix, "fix.ai.strong_ships", 13);
            const int last = wide.ship(12, 0);
            wide.ai.strengths().assign(wide.ai.data().rows.at(last + 1, 0), 0);
            for (int k = 0; k < 12; ++k) {
                wide.ai.strengths()[wide.ai.data().rows.at(last, k)] = static_cast<std::uint16_t>(strength);
            }
            CHECK(wide.ai.compute_empire_needs(wide.ai.strengths()).i32(AiNeeds::strength(12)) ==
                  (counts ? strength : strength - 65536));
            // What is wanted: the whole of the only rival, or nothing but the small wish of one turn in ten.
            CHECK((n.i32(AiNeeds::strength(1) + 8) >= 32767) == counts);
        }
    }
}

TEST_CASE("computer plans: an escort of 34,020 does not face 50,000 (#1735)", "[ai][fleets][fixes]") {
    constexpr int kStar = 1, kStaging = 2;
    for (const bool fix : {false, true}) {
        for (const int strength : {30000, 34020, 51000}) {
            INFO("strength " << strength << ", repaired " << fix);
            World w(fix, "fix.ai.strong_ships");
            auto& s = w.s;
            s.players.w8(1, 0x172, 3);  // its ships take orders on the way
            const int settlers = w.ship(1, 1);
            const int escort = w.ship(1, 1);
            const int guard = w.ship(0, 0);
            s.ships.w8(settlers, 0x11, 1);
            for (const int i : {settlers, escort}) {
                s.ships.w16(i, 0x65, 500 + kStar);
                s.ships.w8(i, 0x6D, 2);
            }
            s.ships.w16(guard, 0x65, kStar);
            for (int k = 0; k < 5; ++k) {
                s.stars.w8(k, 0x29, 0xFF);
                s.stars.w16(k, 0xF, 100 + 60 * k);
                s.stars.w16(k, 0x11, 100);
            }
            s.stars.w8(kStaging, 0x41, 1 << 1);
            s.planets.w8(0, 2, kStar);
            auto& d = w.ai.data();
            d.range_ext[kStar] = d.range[kStar] = 0b11;
            w.ai.strengths().assign(d.rows.at(s.num_ships, 0), 0);
            w.ai.strengths()[d.rows.at(escort, 0)] = static_cast<std::uint16_t>(strength);
            w.ai.strengths()[d.rows.at(guard, 1)] = 50000;
            MovementState ms{};
            AiFleetData fd{};
            AiFleetEnv env{};
            env.num_stars = 5;
            env.num_planets = 1;
            env.difficulty = 2;
            env.design = &w.rules->turn.design;
            AiFleets f(w.ai, ms, w.rules->movement, w.rules->leaders, fd, env);
            f.set_empire(1);
            f.colonisable() = {{0, 100}};
            const auto before = s.rng.seed();
            f.colony_ships();
            // A ship that stays on its way needs nothing more; one that may not go on is dealt out anew, with a draw.
            const bool goes_on = s.rng.seed() == before;
            CHECK(goes_on == (strength > 50000 || (!fix && strength > 32767)));
        }
    }
}

// A strong ship on its way to the star that is threatened most: 1.31 counts it as next to endless strength, so the free
// ship goes to the other star, which has enough.
TEST_CASE("computer plans: a very strong ship does not guard a star for all time (#1735)", "[ai][fleets][fixes]") {
    for (const bool fix : {false, true}) {
        for (const int strength : {30000, 40000}) {
            INFO("repaired " << fix << ", strength " << strength);
            World w(fix, "fix.ai.strong_ships");
            auto& s = w.s;
            auto& d = w.ai.data();
            AiFleetData fd{};
            std::fill(fd.stop_cache.begin(), fd.stop_cache.end(), std::uint8_t{0xFF});  // nothing worked out yet
            s.players.w8(1, 0x5A0, 3);
            s.players.w16(1, 0x324, 20);
            for (int k = 0; k < 3; ++k) {
                s.stars.w8(k, 0x29, 0xFF);
                s.stars.w16(k, 0xF, 100 + 60 * k);
                s.stars.w16(k, 0x11, 100);
                d.range_ext[static_cast<std::size_t>(k)] = d.range[static_cast<std::size_t>(k)] = 0b11;
                fd.turns[fd.turns_at(0, k, 1)] = static_cast<std::uint8_t>(k);
                const int i = w.ship(1, k == 0 ? 0 : 1);  // the ships 1 and 2 are under way, nobody calls them back
                s.ships.w16(i, 0x65, k == 0 ? 0 : 500 + k);
                s.ships.w16(i, 0x67, 100);
                s.ships.w16(i, 0x69, 100);
                s.ships.w8(i, 0x6D, k == 0 ? 0 : 3);
                if (k > 0) {
                    s.stars.w8(k, 0x41, 1 << 1);
                    const std::size_t threat = 4 * fd.rows.at(k, 1);
                    fd.star_threat[threat + 1] = 40;              // 10,240 at star 2
                    fd.star_threat[threat + 2] = k == 1 ? 2 : 0;  // 141,312 at star 1
                }
            }
            w.ai.strengths().assign(d.rows.at(3, 0), 0);
            w.ai.strengths()[d.rows.at(0, 0)] = 100;
            w.ai.strengths()[d.rows.at(1, 0)] = static_cast<std::uint16_t>(strength);
            w.ai.strengths()[d.rows.at(2, 0)] = 20000;
            MovementState ms{};
            AiFleetEnv globals{};
            globals.num_stars = 3;
            globals.difficulty = 2;
            globals.design = &w.rules->turn.design;
            AiFleets f(w.ai, ms, w.rules->movement, w.rules->leaders, fd, globals);
            f.set_planner_state(1, {}, {});
            f.idle_fleets();
            CHECK(s.ships.u16(0, 0x65) % 500 == (fix || strength < 32768 ? 1 : 2));
        }
    }
}

// One ship of empire 1 waits beside a star of its own that a fleet of 50,000 comes to.
TEST_CASE("computer plans: a ship of 64,000 defends against 50,000 (#1735)", "[ai][fleets][fixes]") {
    constexpr int kDefend = 5;
    for (const bool fix : {false, true}) {
        for (const int strength : {30000, 32767, 40000, 64000}) {
            for (const int threat : {20000, 32767, 50000}) {
                INFO("repaired " << fix << ", strength " << strength << " against " << threat);
                World w(fix, "fix.ai.strong_ships");
                auto& s = w.s;
                auto& d = w.ai.data();
                AiFleetData fd{};
                MovementState ms{};
                for (int p = 0; p < 2; ++p) {
                    s.players.w8(p, 0x5A0, 2);
                    s.players.w16(p, 0x324, 6);
                }
                w.put_info(1, 6, 4);  // more than three stars: it leaves a star it cannot hold
                for (int k = 0; k < 2; ++k) {
                    s.stars.w16(k, 0xF, 300 + 30 * k);
                    s.stars.w16(k, 0x11, 300);
                    s.stars.w8(k, 0x29, 0xFF);
                    s.stars.w8(k, 0x38, 1 << 1);
                }
                const int i = w.ship(1, 0);
                s.ships.w16(i, 0x65, 1);
                s.ships.w16(i, 0x67, 330);
                s.ships.w16(i, 0x69, 300);
                fd.ship_list_count = 1;
                fd.ship_list[0] = fd.ship_list[1] = 0;
                const std::size_t way = fd.stop_at(1, 0, 1);  // one turn, straight on
                fd.stop_cache[way] = fd.stop_cache[way + 2] = 1;
                fd.stop_cache[way + 1] = fd.stop_cache[way + 3] = 0;
                fd.visible[fd.rows.at(0, 0)] = 1;
                const auto put = [](ByteTable& t, std::size_t at, std::uint32_t v) {
                    for (std::size_t k = 0; k < 4; ++k) {
                        t[at + k] = static_cast<std::uint8_t>(v >> (8 * k));
                    }
                };
                for (int t = 0; t < 10; ++t) {
                    if (t > 0) {
                        d.enroute[d.rows.turn(0, 0, t)] = 1;
                        put(fd.at_star, 4 * fd.rows.foe_turn(0, 0, 1, t), static_cast<std::uint32_t>(threat));
                    }
                    put(fd.reach, 4 * fd.rows.foe_turn(0, 1, 0, t), 0xFFFFFFFFU);
                }
                w.ai.strengths().assign(d.rows.at(1, 0), 0);
                w.ai.strengths()[d.rows.at(i, 0)] = static_cast<std::uint16_t>(strength);
                AiFleetEnv globals{};
                globals.num_stars = 2;
                AiFleets f(w.ai, ms, w.rules->movement, w.rules->leaders, fd, globals);
                f.set_empire(1);
                f.defence();
                const int counted = fix ? strength : std::min(strength, 32767);
                CHECK((s.ships.u8(i, 0x7F) == kDefend) == (counted >= threat));
            }
        }
    }
}

// Two colonies in reach of three strong ships: the rich one's worth times the fleet runs over 32 bits in 1.31, so the
// poor one looks better.
TEST_CASE("computer plans: the richest target does not run over (#1735)", "[ai][fleets][fixes]") {
    constexpr int kRich = 0, kPoor = 1, kShips = 3;
    for (const bool fix : {false, true}) {
        for (const int worth : {20000, 60000}) {
            INFO("repaired " << fix << ", worth " << worth);
            World w(fix, "fix.ai.strong_ships");
            auto& s = w.s;
            auto& d = w.ai.data();
            AiFleetData fd{};
            MovementState ms{};
            s.players.w8(1, 0x5A0, 3);
            s.players.w16(1, 0x324, 20);
            s.players.w8_of(1, kTreaty, 0, 6);
            s.num_colonies = 2;
            const auto put16 = [](ByteTable& t, std::size_t at, int v) {
                t[at] = static_cast<std::uint8_t>(v & 0xFF);
                t[at + 1] = static_cast<std::uint8_t>(v >> 8);
            };
            for (int k = 0; k < 3; ++k) {
                s.stars.w8(k, 0x29, 0xFF);
                s.stars.w16(k, 0xF, 100 + 60 * k);
                s.stars.w16(k, 0x11, 100);
                d.range_ext[static_cast<std::size_t>(k)] = d.range[static_cast<std::size_t>(k)] = 0b11;
                put16(fd.fleet, static_cast<std::size_t>(1 * fd.fleet_row() + 2 * k), k == 0 ? 0 : -1);
            }
            for (int c = 0; c < 2; ++c) {  // colony c on planet c of star c + 1
                s.colonies.w8(c, 0, 0);
                s.colonies.w16(c, 2, c);
                s.colonies.w8(c, kPops, 5);
                for (int q = 0; q < 7; ++q) {
                    s.colonies.w16(c, kQueue + 2 * q, -1);
                }
                s.planets.w16(c, 0, c);
                s.planets.w8(c, 2, c + 1);
                s.stars.w8(c + 1, 0x38, 1 << 0);
                for (int p = 0; p < 2; ++p) {
                    put16(fd.base_worth, static_cast<std::size_t>(p * fd.worth_row() + 2 * c),
                          c == kRich ? worth : 5000);
                }
                for (int t = 0; t < 10; ++t) {  // 60,000 can be there
                    const std::size_t at = 4 * fd.rows.foe_turn(c + 1, 0, 1, t);
                    put16(fd.reach, at, 60000);
                }
            }
            s.stars.w8(0, 0x38, 1 << 1);  // the attacker's own colony, from where its ships reach the others
            s.num_colonies = 3;
            s.colonies.w8(2, 0, 1);
            s.colonies.w16(2, 2, 2);
            s.planets.w16(2, 0, 2);
            s.planets.w8(2, 2, 0);
            fd.ship_list_count = kShips;
            for (int i = 0; i < kShips; ++i) {
                const int ship = w.ship(1, 0);
                s.ships.w16(ship, 0x67, 100);
                s.ships.w16(ship, 0x69, 100);
                put16(fd.ship_list, static_cast<std::size_t>(2 * i), ship);
                put16(fd.bomb, static_cast<std::size_t>(8 * ship), 30000);
            }
            w.ai.strengths().assign(d.rows.at(kShips, 0), 0);
            for (int i = 0; i < kShips; ++i) {
                w.ai.strengths()[d.rows.at(i, 0)] = 50000;
            }
            AiFleetEnv globals{};
            globals.num_stars = 3;
            globals.difficulty = 2;
            globals.design = &w.rules->turn.design;
            AiFleets f(w.ai, ms, w.rules->movement, w.rules->leaders, fd, globals);
            f.set_planner_state(1, {}, {});
            f.attack_from(0, nullptr, 1, 0);
            const int chosen = s.ships.u16(0, 0x65) % 500 - 1;
            CHECK(chosen == (fix || worth == 20000 ? kRich : kPoor));
        }
    }
}

// ---- #1736 ---------------------------------------------------------------------------------------------------------

namespace {

// How many of `tries` turns bring an order for a settler ship, with one yard and `lead` colonies behind the largest.
int settler_orders(bool fix, int lead, int character, int tries) {
    int orders = 0;
    for (int t = 1; t <= tries; ++t) {
        World w(fix, "fix.ai.settlers_when_behind", 3);
        auto& s = w.s;
        w.free_records();
        s.rng.set_seed(static_cast<std::uint32_t>(t * 7919));
        s.num_colonies = 1;
        s.colonies.w8(0, 0, 1);
        s.colonies.w16(0, 2, 0);
        s.colonies.w8(0, kPops, 8);
        s.colonies.w16(0, kIndustry, 40);
        s.colonies.w16(0, kQueue, -1);
        s.planets.w16(0, 0, 0);
        s.planets.w8(0, 2, 0);
        s.planets.w8(0, 4, 3);
        s.planets.w16(1, 0, -1);  // the free planet, in another system
        s.planets.w8(1, 2, 1);
        s.planets.w8(1, 4, 3);
        s.players.w8(1, kKind, character);
        s.players.w32(1, 0x32, 1000);
        s.players.w16(1, 0xB2, 100);
        s.players.w16(1, 0x324, 5);
        s.players.w8(1, 0x5A0, 3);
        s.players.w8(1, 0x140, 3);
        w.ai.set_num_planets(2);
        w.ai.set_num_stars(2);
        w.ai.data().range_ext[1] = 1 << 1;
        w.ai.data().planet_worth[static_cast<std::size_t>(1 * w.ai.data().planet_slots + 1)] = 5000;
        w.put_info(1, 2, lead);
        w.ai.plan_empire(1);
        const int q = s.colonies.i16(0, kQueue);
        orders += q <= -100 && s.ships.u8(-(q + 100), 0x11) == 1 ? 1 : 0;
    }
    return orders;
}

}  // namespace

TEST_CASE("computer plans: an empire far behind still orders a settler ship (#1736)", "[ai][fixes]") {
    constexpr int kTries = 400;
    for (const int character : {2, 3}) {
        INFO("character " << character);
        for (const int lead : {0, 25, 44}) {  // here the switch changes nothing
            INFO("lead " << lead);
            const int as_before = settler_orders(false, lead, character, kTries);
            CHECK(as_before > 0);
            CHECK(settler_orders(true, lead, character, kTries) == as_before);
        }
        for (const int lead : {50, 51, 250, 1200}) {
            INFO("lead " << lead);
            CHECK(settler_orders(false, lead, character, kTries) == 0);
            const int now = settler_orders(true, lead, character, kTries);
            CHECK(now >= 5);  // 20 are expected
            CHECK(now <= 45);
        }
    }
}

// ---- #1737 ---------------------------------------------------------------------------------------------------------

namespace {

// Arms a ship with 10 torpedoes (weapon 20) on the third hull: a strength of 50 to 100.
void arm(RecordTable& t, int record, int at) {
    t.w8(record, at + 0x10, 2);
    t.w8(record, at + 0x13, 1);
    t.w16(record, at + 0x1C, 20);
    t.w8(record, at + 0x1E, 10);
    t.w8(record, at + 0x1F, 10);
    t.w8(record, at + 0x20, 1);
}

// Eight full weapon slots with every modification on the largest hull, of the first weapon that makes a ship stronger
// than 32,767.
void arm_to_the_teeth(World& w, RecordTable& t, int record, int at) {
    const int probe = w.ship(1, 6);
    int weapon = 0;
    for (int id = 1; id < 40 && weapon == 0; ++id) {
        for (const auto& [table, row, base] : {std::tuple{&w.s.ships, probe, 0}, std::tuple{&t, record, at}}) {
            table->w8(row, base + 0x10, 5);
            table->w8(row, base + 0x13, 1);
            for (int slot = 0; slot < 8; ++slot) {
                table->w16(row, base + 0x1C + 8 * slot, id);
                table->w8(row, base + 0x1E + 8 * slot, 99);
                table->w8(row, base + 0x1F + 8 * slot, 99);
                table->w8(row, base + 0x20 + 8 * slot, 1);
                table->w16(row, base + 0x21 + 8 * slot, 0xFFFF);
            }
        }
        weapon = w.ai.ordered_ship_strength(probe) > 32767 ? id : 0;
    }
    REQUIRE(weapon != 0);
    w.s.ships.w8(probe, 0x64, 5);  // the probe is gone again
    w.s.num_ships = probe;
}

}  // namespace

TEST_CASE("computer plans: ordered ships above 32,767 count without the other switch, too (#1737)", "[ai][fixes]") {
    World w(true, "fix.ai.ships_on_order", 2);
    w.s.players.w32(1, 0x32, 5000);
    w.s.players.w16(1, 0xB2, 2000);
    const int i = w.ship(1, 6);
    arm_to_the_teeth(w, w.s.ships, i, 0);
    const AiNeeds n = w.ai.compute_empire_needs(w.ai.strengths());
    CHECK(n.i32(AiNeeds::strength(1)) > 32767);
}

TEST_CASE("computer plans: a ship on order counts, but for its owner only (#1737)", "[ai][fixes]") {
    for (const bool fix : {false, true}) {
        INFO("repaired " << fix);
        World w(fix, "fix.ai.ships_on_order", 3);
        for (int p = 1; p < 3; ++p) {
            w.s.players.w32(p, 0x32, 5000);
            w.s.players.w16(p, 0xB2, 2000);
        }
        arm(w.s.ships, w.ship(0, 0), 0);  // the person's ship in orbit
        arm(w.s.ships, w.ship(1, 6), 0);  // the same in the yard of empire 1
        w.ai.strengths() = w.ai.strength_pass();
        const auto ships = w.s.ships.bytes();
        const auto table = w.ai.strengths();
        const AiNeeds n = w.ai.compute_empire_needs(w.ai.strengths());
        CHECK(w.s.ships.bytes() == ships);
        CHECK(w.ai.strengths() == table);  // whoever plans a battle does not see it
        const int person = n.i32(AiNeeds::strength(0));
        REQUIRE(person > 50);
        const int on_order = n.i32(AiNeeds::strength(1));
        CHECK(on_order == (fix ? person : 0));
        CHECK(n.i32(AiNeeds::strength(1) + 4) == 0);  // nothing in service
        CHECK((n.i32(AiNeeds::strength(1) + 8) < 10) == fix);
        // Empire 2 wants the same as if nothing were built anywhere: half way between the mean and the strongest.
        CHECK(n.i32(AiNeeds::strength(2) + 8) == (person / 2 + person + 1) / 2);
    }
}

namespace {

// Orders of warships at six free yards in 40 games, without and with the switch; `strong` = ships above 32,767.
std::array<int, 2> yard_orders(bool strong) {
    constexpr int kYards = 6;
    std::array<int, 2> orders{};
    for (const bool fix : {false, true}) {
        for (std::uint32_t seed = 1; seed <= 40; ++seed) {
            World w(fix, "fix.ai.ships_on_order");
            auto& s = w.s;
            w.free_records();
            s.rng.set_seed(seed * 7919);
            s.num_colonies = kYards;
            for (int c = 0; c < kYards; ++c) {
                s.colonies.w8(c, 0, 1);
                s.colonies.w16(c, 2, c);
                s.colonies.w8(c, kPops, 8);
                s.colonies.w16(c, kIndustry, 40);
                s.colonies.w16(c, kQueue, -1);
                s.planets.w16(c, 0, c);
                s.planets.w8(c, 4, 3);
            }
            s.players.w32(1, 0x32, 1000);
            s.players.w16(1, 0xB2, 100);
            s.players.w16(1, 0x324, 5);
            s.players.w8(1, 0x5A0, 3);
            for (int k = 0; k < 5; ++k) {  // its designs: all the same ship
                if (strong) {
                    arm_to_the_teeth(w, s.players, 1, 0x326 + 99 * k);
                } else {
                    arm(s.players, 1, 0x326 + 99 * k);
                }
                s.players.w16(1, 0x326 + 99 * k + 0x5E, 50);
            }
            AiNeeds& n = w.ai.needs();
            n.w32(AiNeeds::strength(1) + 8, 40);  // less than one of them
            w.ai.set_num_stars(1);
            w.ai.plan_empire(1);
            for (int c = 0; c < kYards; ++c) {
                orders[fix ? 1 : 0] += s.colonies.i16(c, kQueue) <= -100 ? 1 : 0;
            }
        }
    }
    return orders;
}

}  // namespace

TEST_CASE("computer plans: several yards do not fill one need again and again (#1737)", "[ai][fixes]") {
    for (const bool strong : {false, true}) {
        INFO("ships above 32,767: " << strong);
        const std::array<int, 2> orders = yard_orders(strong);
        CHECK(orders[1] <= 40);  // at most one in each game
        CHECK(orders[1] > 20);
        CHECK(orders[0] > 3 * orders[1]);
    }
}

// ---- #1738 ---------------------------------------------------------------------------------------------------------

TEST_CASE("computer plans: no group of spies is lost when they are divided (#1738)", "[espionage][fixes]") {
    const DipRules dip = classic_diplomacy_rules();
    for (const bool fix : {false, true}) {
        const Rules rules(fix, "fix.ai.spy_groups");
        for (const int targets : {1, 2}) {
            for (const int total : {62, 63, 64, 125, 126}) {
                for (std::uint32_t seed = 1; seed <= 10; ++seed) {
                    INFO("repaired " << fix << ", " << total << " spies, " << targets << " targets, seed " << seed);
                    EspionageState s;
                    s.dip.core.num_players = targets + 1;
                    s.dip.core.options.difficulty = 2;
                    s.dip.core.rng.set_seed(seed);
                    auto& pl = s.dip.core.players;
                    for (int q = 1; q <= targets; ++q) {
                        pl.w8_of(0, kContact, q, 1);
                        for (int t = 1; t < 100; ++t) {  // there is something to steal
                            pl.w8(q, kTech + t, 3);
                            pl.w8(0, kTech + t, 1);
                        }
                    }
                    pl.w8_of(0, kSpies, 0, std::max(total - 63, 0));
                    pl.w8_of(0, kSpies, 1, std::min(total, 63));
                    Espionage e(s, rules.turn.espionage, dip.dip, dip.research, rules.economy);
                    e.ai_spies(0);
                    std::int64_t left = 0;
                    for (int q = 0; q <= targets; ++q) {
                        left += e.spies(0, q);
                    }
                    if (total <= 63) {
                        CHECK(left == total);
                    } else if (targets == 1) {
                        CHECK(left == (fix ? total : total - 63));
                    } else if (fix) {
                        CHECK(left == total);
                    } else {
                        CHECK((left == total || left == total - 63));
                    }
                }
            }
        }
    }
}

// ---- #2215 ---------------------------------------------------------------------------------------------------------

namespace {

// What empire 0 sees of another one when it divides its spies.
struct SpyTarget {
    int defence = 0;
    int at_home = 0;
    int foreign = 0;  // spies of others there
};

// How many of 200 groups of `group` spies go to each of two empires with the same technologies, `dearer` times as
// expensive as in the rules.
std::array<int, 2> groups_sent(bool fix, const std::array<SpyTarget, 2>& targets, int techs, int group,
                               int dearer = 1) {
    constexpr int kSpyMost = 63, kEmpires = 8;
    const Rules rules(fix, "fix.ai.spy_targets");
    DipRules dip = classic_diplomacy_rules();
    for (auto& cost : dip.research.field_cost) {
        cost *= dearer;
    }
    std::array<int, 2> sent{};
    for (std::uint32_t seed = 1; seed <= 200; ++seed) {
        EspionageState s;
        s.dip.core.num_players = kEmpires;
        s.dip.core.options.difficulty = 2;
        s.dip.core.rng.set_seed(seed * 7919);
        auto& pl = s.dip.core.players;
        for (int q = 1; q <= 2; ++q) {
            const SpyTarget& to = targets[static_cast<std::size_t>(q - 1)];
            pl.w8_of(0, kContact, q, 1);
            for (int t = 1; t < techs; ++t) {
                pl.w8(q, kTech + t, 3);
                pl.w8(0, kTech + t, 1);
            }
            pl.w8_of(q, kSpies, q, to.at_home);
            s.skills[static_cast<std::size_t>(2 * q + 1)] = to.defence;
            int left = to.foreign;
            for (int other = 3; other < kEmpires; ++other) {
                const int part = std::min(left, kSpyMost);
                pl.w8_of(other, kSpies, q, part);
                left -= part;
            }
            REQUIRE(left == 0);
        }
        pl.w8_of(0, kSpies, 0, group);
        Espionage e(s, rules.turn.espionage, dip.dip, dip.research, rules.economy);
        e.ai_spies(0);
        for (int q = 1; q <= 2; ++q) {
            sent[static_cast<std::size_t>(q - 1)] += e.spies(0, q) == group ? 1 : 0;
        }
    }
    REQUIRE(sent[0] + sent[1] == 200);
    return sent;
}

}  // namespace

TEST_CASE("computer plans: a spy defence above 100 does not draw the spies (#2215)", "[espionage][fixes]") {
    const auto to_the_second = [](bool fix, int defence) {
        return groups_sent(fix, {SpyTarget{50, 5, 0}, SpyTarget{defence, 5, 0}}, 100, 5)[1];
    };
    // Up to 100 nothing changes, not even the draw. The numbers of the original's own routine.
    for (const auto& [defence, groups] : {std::pair{50, 101}, std::pair{99, 4}, std::pair{100, 0}}) {
        INFO("defence " << defence);
        CHECK(to_the_second(false, defence) == groups);
        CHECK(to_the_second(true, defence) == groups);
    }
    for (const int defence : {101, 102, 108, 126, 200}) {
        INFO("defence " << defence);
        if (defence <= 108) {
            CHECK(to_the_second(false, defence) == 200);
        }
        CHECK(to_the_second(true, defence) == 0);
    }
    // Everybody well protected: the spies still go out, to both alike.
    const auto both = groups_sent(true, {SpyTarget{105, 5, 0}, SpyTarget{120, 5, 0}}, 100, 5);
    CHECK(both[0] > 60);
    CHECK(both[1] > 60);
}

// 210 spies of others make this empire about 200 times as tempting; the original's product begins again near 0.
TEST_CASE("computer plans: the weight of an empire full of spies does not begin again at 0 (#2215)",
          "[espionage][fixes]") {
    const std::array<SpyTarget, 2> targets{SpyTarget{1, 2, 210}, SpyTarget{1, 2, 0}};
    CHECK(groups_sent(false, targets, 204, 1)[0] == 0);  // as its own routine
    CHECK(groups_sent(true, targets, 204, 1)[0] > 180);
    // Larger weights than the draw takes keep their share: here each is about 1.3 times 32 bits.
    const auto even = groups_sent(true, {SpyTarget{0, 1, 250}, SpyTarget{0, 1, 250}}, 204, 63, 30);
    CHECK(even[0] > 60);
    CHECK(even[1] > 60);
}

TEST_CASE("computer plans: the number of spies does not begin again at 0 (#1738)", "[ai][fixes]") {
    for (const bool fix : {false, true}) {
        World w(fix, "fix.ai.spy_groups", 6);
        for (int q = 1; q < 6; ++q) {
            w.s.players.w8_of(0, kSpies, q, 60);
        }
        const AiNeeds n = w.ai.compute_empire_needs(w.ai.strengths());
        CHECK(n.u8(AiNeeds::spies(0)) == (fix ? 255 : 300 - 256));
    }
}

TEST_CASE("computer plans: the wish for spies does not begin again at 0 either (#1738)", "[ai][fixes]") {
    for (const bool fix : {false, true}) {
        for (const int mine : {0, 1}) {
            for (const int fifth : {3, 63}) {  // with the four groups of 63: 255, and 315
                int least = 255, most = 0;
                for (std::uint32_t seed = 1; seed <= 40; ++seed) {
                    World w(fix, "fix.ai.spy_groups", 6);
                    w.s.rng.set_seed(seed * 7919);
                    w.s.players.w8(2, kKind, 0);  // the character that wishes for one more in every second turn
                    for (int k = 0; k < 5; ++k) {
                        w.s.players.w8_of(1, kSpies, k == 1 ? 5 : k, k == 4 ? fifth : 63);
                    }
                    w.s.players.w8_of(2, kSpies, 2, mine);
                    arm(w.s.ships, w.ship(2, 0), 0);  // only an empire with a fleet trains spies
                    w.ai.strengths() = w.ai.strength_pass();
                    const AiNeeds n = w.ai.compute_empire_needs(w.ai.strengths());
                    const int wish = n.u8(AiNeeds::spies(2) + 1);
                    least = std::min(least, wish);
                    most = std::max(most, wish);
                }
                INFO("repaired " << fix << ", own " << mine << ", fifth group " << fifth);
                const int room = 63 - mine;
                if (fix) {
                    CHECK(least == room);
                    CHECK(most == room);
                } else if (fifth == 3) {  // the original: 255 - own and up to two more, in a byte
                    CHECK(most == room);
                    CHECK((least < 2) == (mine == 0));  // with one spy at home, one more cannot pass 255
                } else {                                // the original: the sum itself has begun again, at 59
                    CHECK(least >= 59 - mine);
                    CHECK(most <= 61 - mine);
                }
            }
        }
    }
}

// ---- #1739 ---------------------------------------------------------------------------------------------------------

TEST_CASE("computer plans: colonies near a star are counted up to 255 and no further (#1739)", "[ai][large]") {
    for (const int colonies : {254, 255, 256, 257, 512}) {
        INFO(colonies << " colonies");
        World w(false, "");
        auto& s = w.s;
        s.colonies = RecordTable{kColonyRecord, 600};
        s.num_colonies = colonies;
        s.players.w16(1, 0x324, 10);
        s.stars.w8(0, 0x29, 0xFF);
        for (int c = 0; c < colonies; ++c) {
            s.colonies.w8(c, 0, 1);
            s.colonies.w8(c, 6, 1);  // an outpost
        }
        w.ai.set_num_planets(1);
        w.ai.data_pass(1, kLaneRadius);
        CHECK(w.ai.data().counts(0, 1)[4] == std::min(colonies, 255));
        CHECK(w.ai.proximity_worth(0, 1) == 0);  // the more there are, the less each star near by adds
    }
}

// ---- #1740 ---------------------------------------------------------------------------------------------------------

TEST_CASE("computer designs: a heavy mount only on a weapon that takes one (#1740)", "[ship_design][fixes]") {
    constexpr int kHeavy = 2, kPlain = 3, kWithoutMount = 6;
    for (const bool fix : {false, true}) {
        const Rules rules(fix, "fix.ai.heavy_mount");
        const DesignRules& r = rules.turn.design;
        REQUIRE((r.weapon_flags[kWithoutMount][2] & kHeavy) == 0);
        REQUIRE((r.weapon_flags[kPlain][2] & kHeavy) != 0);
        for (int difficulty = 0; difficulty < 5; ++difficulty) {
            for (int shield = 0; shield <= 5; ++shield) {
                INFO("repaired " << fix << ", difficulty " << difficulty << ", shield " << shield);
                DesignState ds;
                ds.players = RecordTable{kDesignPlayerRecord, 8};
                ds.num_players = 2;
                ds.players.w8(1, kKind, 3);
                for (const int weapon : {kPlain, kWithoutMount}) {
                    ds.players.w8(1, kTech + r.weapon[static_cast<std::size_t>(weapon)][0], 3);
                }
                if (shield > 0) {
                    ds.players.w8(0, kTech + r.shield[static_cast<std::size_t>(shield)][0], 3);
                }
                ShipDesign sd(r, ds);
                const BeamChoice c = sd.beam_choice(1, 3, difficulty);
                const int id = c.id[2];
                const bool legal = id == 0 || (r.weapon_flags[static_cast<std::size_t>(id)][2] & kHeavy) != 0;
                CHECK((legal || (!fix && difficulty >= 2)));
                if (difficulty >= 2) {  // shields 3 and 4 stop the heavy mount of the plain beam
                    const std::array<int, 6> before{3, 3, 6, 6, 6, 3};
                    const std::array<int, 6> now{3, 3, 3, 0, 0, 0};
                    CHECK(id == (fix ? now : before)[static_cast<std::size_t>(shield)]);
                }
            }
            // With two weapons of that kind the space is left to the next step.
            DesignRules none = r;
            none.weapon_flags[kPlain][2] &= ~kHeavy;
            DesignState ds;
            ds.players = RecordTable{kDesignPlayerRecord, 8};
            ds.num_players = 2;
            for (const int weapon : {kPlain, kWithoutMount}) {
                ds.players.w8(1, kTech + r.weapon[static_cast<std::size_t>(weapon)][0], 3);
            }
            ShipDesign sd(none, ds);
            const int id = sd.beam_choice(1, 3, difficulty).id[2];
            CHECK((id == 0) == (fix || difficulty < 2));
        }
    }
}

// ---- #1741 ---------------------------------------------------------------------------------------------------------

TEST_CASE("computer plans: too little industry does not call for crew training (#1741)", "[ai][fixes]") {
    constexpr int kTraining = 38;
    const auto score = [](bool fix, int industry, int pops, int treasury, int income) {
        World w(fix, "fix.ai.shortage_as_wealth");
        w.s.num_colonies = 1;
        w.s.colonies.w8(0, 0, 1);
        w.s.colonies.w8(0, kPops, pops);
        w.s.colonies.w16(0, kIndustry, industry);
        w.s.players.w32(1, 0x32, treasury);
        w.s.players.w16(1, 0xB2, income);
        return w.ai.building_score(0, kTraining);
    };
    for (const bool fix : {false, true}) {
        INFO("repaired " << fix);
        for (const int industry : {0, 12, 14}) {
            CHECK(score(fix, industry, 5, 0, 0) == (fix ? 0 : 1000));
        }
        CHECK(score(fix, 15, 5, 0, 0) == 0);
        CHECK(score(fix, 16, 5, 0, 0) == 1);
        CHECK(score(fix, 19, 5, 0, 0) == 2);
        CHECK(score(fix, 14, 4, 0, 0) == 0);  // a small colony was never asked ...
        // ... except by an empire whose losses count as the highest income.
        CHECK(score(fix, 19, 4, 5000, -64) == 2);
        CHECK(score(fix, 16, 4, 5000, 0) == 0);
        CHECK(score(fix, 16, 4, 5000, -63) == 0);
        CHECK(score(fix, 16, 4, 5000, -64) == (fix ? 0 : 1));
        CHECK(score(fix, 16, 4, 5000, 64) == 1);
    }
}

// A monster looks at the seven best of eight stars; a debt of 100 makes the eighth the best of all in 1.31.
TEST_CASE("computer plans: a debt does not draw a monster like a treasury (#1741)", "[ai][fleets][fixes]") {
    for (const bool fix : {false, true}) {
        for (const int treasury : {-100, 0, 100000000}) {
            int visits = 0;
            for (std::uint32_t seed = 1; seed <= 60; ++seed) {
                World w(fix, "fix.ai.shortage_as_wealth");
                auto& s = w.s;
                s.rng.set_seed(seed * 7919);
                s.players.w32(0, 0x32, 10000);
                s.players.w32(1, 0x32, treasury);
                s.num_colonies = 8;
                for (int k = 0; k < 9; ++k) {  // eight stars at the same distance class around star 0
                    s.stars.w8(k, 0x29, 0xFF);
                    s.stars.w16(k, 0xF, 300 + (k == 0 ? 0 : 60 + 10 * k));
                    s.stars.w16(k, 0x11, 300);
                }
                for (int c = 0; c < 8; ++c) {
                    s.colonies.w8(c, 0, c == 7 ? 1 : 0);
                    s.colonies.w16(c, 2, c);
                    s.planets.w8(c, 2, c + 1);
                }
                const int i = w.ship(layout_of(s.players).code(SpecialOwner::monster_1), 0);
                s.ships.w8(i, 0x14, 1);
                s.ships.w16(i, 0x67, 300);
                s.ships.w16(i, 0x69, 300);
                MovementState ms{};
                AiFleetData fd{};
                AiFleetEnv globals{};
                globals.num_stars = 9;
                globals.design = &w.rules->turn.design;
                AiFleets f(w.ai, ms, w.rules->movement, w.rules->leaders, fd, globals);
                f.monster_moves();
                visits += s.ships.u16(i, 0x65) % 500 == 8 ? 1 : 0;
            }
            INFO("repaired " << fix << ", treasury " << treasury << ": " << visits << " of 60 fly there");
            CHECK((visits > 0) == (treasury > 0 || (treasury < 0 && !fix)));
        }
    }
}

// ---- #1742 ---------------------------------------------------------------------------------------------------------

TEST_CASE("computer designs: the rival is an empire one knows, an enemy first (#1742)", "[ship_design][fixes]") {
    const auto state = [](int empires) {
        DesignState ds;
        ds.players = RecordTable{kDesignPlayerRecord, 8};
        ds.num_players = empires;
        return ds;
    };
    const Rules old(false, "");
    const Rules now(true, "fix.ai.design_rival");
    DesignState ds = state(5);
    CHECK(ShipDesign(old.turn.design, ds).rival(2) == 0);
    CHECK(ShipDesign(now.turn.design, ds).rival(2) == 2);  // knows nobody: by its own technologies
    ds.players.w8_of(2, kContact, 3, 1);
    CHECK(ShipDesign(now.turn.design, ds).rival(2) == 3);
    ds.players.w8_of(2, kContact, 1, 1);
    CHECK(ShipDesign(now.turn.design, ds).rival(2) == 1);
    ds.players.w8_of(2, kTreaty, 3, 6);  // at war with 3
    ds.players.w8_of(2, kTreaty, 0, 6);  // and, without contact, with 0
    CHECK(ShipDesign(now.turn.design, ds).rival(2) == 3);
    ds.players.w8_of(2, kTreaty, 1, 3);  // a treaty is no conflict
    CHECK(ShipDesign(now.turn.design, ds).rival(2) == 3);
    ds.players.w8(3, kGone, 1);
    CHECK(ShipDesign(now.turn.design, ds).rival(2) == 1);
    ds.players.w8(0, kGone, 1);
    CHECK(ShipDesign(old.turn.design, ds).rival(1) == 1);  // the original can take the designer itself
    CHECK(ShipDesign(now.turn.design, ds).rival(1) == 1);
    // Empire 12 is the only one that is known, and an empire of its own.
    DesignState wide = state(13);
    wide.players = RecordTable(wide::kPlayer, wide::kSlots);
    wide.players.w8_of(2, kContact, 12, 1);
    CHECK(ShipDesign(now.turn.design, wide).rival(2) == 12);
}

TEST_CASE("computer designs: whom one has not met changes no design (#1742)", "[ship_design][fixes]") {
    for (const bool fix : {false, true}) {
        Rules rules(fix, "fix.ai.design_rival");
        rules.turn.design.fix_tech_of_player_zero = true;  // the other fault reads empire 0 as well
        const DesignRules& r = rules.turn.design;
        std::array<std::vector<std::uint8_t>, 2> designs{};
        for (const bool shielded : {false, true}) {
            DesignState ds;
            ds.players = RecordTable{kDesignPlayerRecord, 8};
            ds.num_players = 3;
            ds.players.w8(2, kKind, 3);
            ds.players.w8_of(2, kContact, 1, 1);
            ds.players.w8(2, kTech + r.weapon[14][0], 3);  // one missile
            ds.players.w8(2, kTech + r.weapon[3][0], 3);
            if (shielded) {
                ds.players.w8(0, kTech + r.shield[3][0], 3);
                ds.players.w8(0, kTech + r.drive[4][0], 3);
            }
            for (std::uint32_t seed = 1; seed <= 20; ++seed) {
                ds.rng.set_seed(seed);
                RecordTable d(kDesignRecord, 1);
                ShipDesign(r, ds).ai_design_ship(2, d, 3, 0, 3, {});
                auto& all = designs[shielded ? 1 : 0];
                all.insert(all.end(), d.bytes().begin(), d.bytes().end());
            }
        }
        CHECK((designs[0] == designs[1]) == fix);
    }
}

// ---- #1743 ---------------------------------------------------------------------------------------------------------

TEST_CASE("computer plans: an old shield counts less, not a better one (#1743)", "[ai][fixes]") {
    constexpr int kKnown = 3;
    const auto strength = [](bool fix, int shield) {
        World w(fix, "fix.ai.better_shield");
        w.s.players.w8(1, kTech + w.rules->turn.design.shield[kKnown][0], 3);
        const int i = w.ship(1, 0);
        arm(w.s.ships, i, 0);
        w.s.ships.w8(i, 0x12, shield);
        return static_cast<int>(w.ai.strength_pass()[w.ai.data().rows.at(i, 0)]);
    };
    for (const bool fix : {false, true}) {
        INFO("repaired " << fix);
        const int same = strength(fix, kKnown);
        REQUIRE(same > 50);
        const auto per_cent = [same](int v) { return (v * 100 + same / 2) / same; };
        CHECK(per_cent(strength(fix, kKnown - 2)) == (fix ? 80 : 100));
        CHECK(per_cent(strength(fix, kKnown + 2)) == (fix ? 100 : 80));
    }
}

// Their record names no shield, while 7 stands for the best their side knows: no outdated shield.
TEST_CASE("computer plans: ships of the invaders and of monsters count in full (#1743)", "[ai][fixes]") {
    for (const int off_or_on : {0, 1}) {  // tactical or simple battles
        for (const int empires : {2, 13}) {
            std::array<std::vector<int>, 2> strengths{};
            for (const bool fix : {false, true}) {
                World w(fix, "fix.ai.better_shield", empires);
                w.designs.tactical_off = off_or_on;
                const EmpireLayout& lay = layout_of(w.s.players);
                for (int size = 0; size < 5; ++size) {
                    const auto design = invader_design(lay, size, 4, "SHIP", &w.rules->turn.design, false);
                    const int i = w.ship(lay.code(SpecialOwner::invaders), 0);
                    for (int k = 0; k < 0x63; ++k) {
                        w.s.ships.w8(i, k, design[static_cast<std::size_t>(k)]);
                    }
                }
                for (const SpecialOwner who :
                     {SpecialOwner::guardian, SpecialOwner::monster_1, SpecialOwner::monster_2, SpecialOwner::monster_3,
                      SpecialOwner::monster_4, SpecialOwner::monster_5}) {
                    const int i = w.ship(lay.code(who), 0);
                    arm(w.s.ships, i, 0);
                    w.s.ships.w8(i, 0x12, who == SpecialOwner::guardian ? 3 : 0);
                }
                for (int i = 0; i < w.s.num_ships; ++i) {
                    strengths[fix ? 1 : 0].push_back(w.ai.live_strength(i, 1, false));
                    CHECK(strengths[fix ? 1 : 0].back() > 0);
                }
            }
            CHECK(strengths[0] == strengths[1]);
        }
    }
}

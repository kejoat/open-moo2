// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Fleet movement (issue #139): rule tables and the C++ port against the generated cases of the model
// (original/tools/movement_unit_cases.py).
#include "openmoo2/sim/movement.hpp"

#include <filesystem>
#include <string>

#include "movement_cases.inc"
#include "openmoo2/content/rule_set.hpp"
#include "world_cases.hpp"

using namespace openmoo2;
using namespace openmoo2::sim;
using namespace openmoo2::sim::world_cases;

namespace {

// The rule groups movement reads.
struct Rules {
    MovementRules movement;
    LeaderRules leaders;
};

// The classic rules from data/rules.
Rules classic_rules() {
    const auto file =
        content::load_rule_set(std::filesystem::path(OPENMOO2_SOURCE_DIR) / "data" / "rules", content::kClassicRuleSet);
    REQUIRE(file.has_value());
    const auto movement = MovementRules::from_rule_file(*file);
    const auto leaders = LeaderRules::from_rule_file(*file);
    REQUIRE(movement.has_value());
    REQUIRE(leaders.has_value());
    return {*movement, *leaders};
}

constexpr int kNebulaRecord = 6 + 256;  // x, y (16 bit), width, height, up to 16 x 16 cells (the case writer's layout)

// Runs the operations of a generated case on the movement port.
struct MovementAdapter {
    const Rules& rules;

    MovementState make(const Case& c) const {
        MovementState s;
        s.num_ships = static_cast<int>(c.params[0]);
        s.num_stars = static_cast<int>(c.params[1]);
        s.num_players = static_cast<int>(c.params[2]);
        s.num_colonies = static_cast<int>(c.params[3]);
        s.game_mode = static_cast<int>(c.params[4]);
        s.restrict_mode = static_cast<int>(c.params[5]);
        s.rng.set_seed(c.seed);
        load_chunks(s.players, c.tables[0]);
        load_chunks(s.ships, c.tables[1]);
        load_chunks(s.stars, c.tables[2]);
        load_chunks(s.leaders, c.tables[3]);
        load_chunks(s.colonies, c.tables[4]);
        load_chunks(s.planets, c.tables[5]);
        RecordTable blob(kNebulaRecord, 4);
        load_chunks(blob, c.tables[6]);
        for (int k = 0; k < 4; ++k) {
            MovementNebula n;
            n.x = blob.i16(k, 0);
            n.y = blob.i16(k, 2);
            n.w = blob.u8(k, 4);
            n.h = blob.u8(k, 5);
            if (n.w == 0 || n.h == 0) {
                continue;
            }
            for (int i = 0; i < n.w * n.h; ++i) {
                n.cells.push_back(static_cast<std::uint8_t>(blob.u8(k, 6 + i)));
            }
            s.nebulae.push_back(std::move(n));
        }
        return s;
    }
    static std::vector<const RecordTable*> tables(const MovementState& s) {
        return {&s.players, &s.ships, &s.stars, &s.leaders, &s.colonies, &s.planets};
    }
    static std::uint32_t rng(const MovementState& s) { return s.rng.seed(); }
    static std::vector<std::vector<std::int32_t>> effects(const MovementState& s) {
        std::vector<std::vector<std::int32_t>> out;
        for (const auto& e : s.effects) {
            std::vector<std::int32_t> row{static_cast<std::int32_t>(e.kind)};
            row.insert(row.end(), e.v.begin(), e.v.end());
            out.push_back(row);
        }
        return out;
    }
    Outcome run(MovementState& s, const Op& op) const {
        Movement m(s, rules.movement, rules.leaders);
        Outcome out;
        const int a = static_cast<int>(op.a);
        const int b = static_cast<int>(op.b);
        const int c = static_cast<int>(op.c);
        const int d = static_cast<int>(op.d);
        switch (op.code) {
            case 0:
                out.result = Movement::isqrt32(op.a);
                break;
            case 1:
                out.result = Movement::parsecs_between(a, b, c, d);
                break;
            case 2: {
                const StepResult r =
                    m.step_position(s.ships.i8(a, 0x63), s.ships.u16(a, 0x67), s.ships.u16(a, 0x69), b, c, d != 0);
                out.list = {r.x, r.y, r.hit_nebula ? 1 : 0, r.in_zone ? 1 : 0};
                break;
            }
            case 3:
                out.result = m.in_nebula(a, b) ? 1 : 0;
                break;
            case 4:
                out.result = m.in_zone(a, b, c, d) ? 1 : 0;
                break;
            case 5:
                m.arrive(a, b);
                break;
            case 6:
                m.movement_pass();
                break;
            case 7:
                out.result = m.ship_range(a);
                break;
            case 8:
                out.result = m.near_supply(a, b, c) ? 1 : 0;
                break;
            case 9:
                out.result = m.star_supplied(a, b, c) ? 1 : 0;
                break;
            case 10:
                out.result = m.range_ok(a, b, c) ? 1 : 0;
                break;
            case 11:
                out.result = m.path_near_black_hole(a, b, c, d) ? 1 : 0;
                break;
            case 12:
                out.result = m.nearest_colony_star(a, b);
                break;
            case 13:
                out.result = m.officer_level(a);
                break;
            case 14:
                out.result = m.officer_bonus(a);
                break;
            case 15:
                out.result = m.star_at(a, b);
                break;
            case 16:
                out.result = m.best_drive(a);
                break;
            case 17:
                m.update_range(a);
                break;
            case 18:
                out.result = m.empire_speed(a);
                break;
            case 19:
                m.update_empires();
                break;
            case 20:
            case 21: {
                std::vector<int> group;
                for (const int ship : {a, b, c}) {
                    if (ship >= 0) {
                        group.push_back(ship);
                    }
                }
                const auto trip = m.plan_trip(group, d);
                if (!trip) {
                    out.error = true;
                    break;
                }
                out.list.assign(trip->begin(), trip->end());
                if (op.code == 21) {
                    m.set_destination(group, d, *trip);
                }
                break;
            }
            case 22:
                out.error = !m.recompute_etas(a);
                break;
            case 23:
                m.remove_ship(a);
                break;
            case 24:
                out.error = !m.retreat_pass();
                break;
            case 25:
                out.error = !m.recall_pass();
                break;
            default:
                FAIL("movement operation " << static_cast<int>(op.code) << " is not ported");
        }
        if (!out.error) {
            out.list.insert(out.list.end(), s.moved.begin(), s.moved.begin() + kLayout8.slots);
        }
        return out;
    }
};

// Runs all generated cases and counts those that differ from the model.
int count_bad(const Rules& rules, bool report) {
    MovementAdapter ad{rules};
    int bad = 0;
    for (const auto& c : movement_cases::all()) {
        bad += replay_case(c, ad, report);
    }
    return bad;
}

}  // namespace

TEST_CASE("movement rules: the classic set loads and the tables have their shape", "[movement]") {
    const Rules r = classic_rules();
    CHECK(r.movement.drive_tech[0] == 120);
    CHECK(r.movement.drive_parsecs[5] == 7);
    CHECK(r.movement.fuel_range[4] == 255);
    CHECK(r.movement.fast_ships_bonus == 2);
    CHECK(r.movement.zone_radius_sq == 8101);
    CHECK(r.movement.black_hole_radius == 45);
}

TEST_CASE("movement rules: a damaged table is an error that names the entry", "[movement]") {
    auto parsed = RuleFile::parse("openmoo2-rules 1\nruleset t\ntable movement.drive 1 2\n 1 2\n", "t.rules");
    REQUIRE(parsed.has_value());
    const auto rules = MovementRules::from_rule_file(*parsed);
    REQUIRE_FALSE(rules.has_value());
    CHECK(rules.error().find("movement.drive") != std::string::npos);
    auto bad = RuleFile::parse(
        "openmoo2-rules 1\nruleset t\ntable movement.drive 6 2\n 1 2\n 1 2\n 1 2\n 1 2\n 1 2\n 1 2\n"
        "table movement.fuel_cell 5 2\n 1 2\n 1 2\n 1 2\n 1 2\n 1 2\nvalue movement.fast_ships_bonus 2\n"
        "value movement.zone_radius_sq -4\n",
        "t.rules");
    REQUIRE(bad.has_value());
    const auto bad_rules = MovementRules::from_rule_file(*bad);
    REQUIRE_FALSE(bad_rules.has_value());
    CHECK(bad_rules.error().find("movement.zone_radius_sq") != std::string::npos);
}

TEST_CASE("movement: the port reproduces the model on the generated cases", "[movement]") {
    const Rules rules = classic_rules();
    int ops = 0;
    for (const auto& c : movement_cases::all()) {
        ops += static_cast<int>(c.ops.size());
    }
    CHECK(ops > 0);
    CHECK(count_bad(rules, true) == 0);
}

TEST_CASE("movement: a changed rule value is noticed by the cases (negative control)", "[movement]") {
    const Rules good = classic_rules();
    REQUIRE(count_bad(good, false) == 0);
    const auto changed = [&](auto edit) {
        Rules r = good;
        edit(r);
        return count_bad(r, false);
    };
    CHECK(changed([](Rules& r) { r.movement.zone_radius_sq -= 1000; }) > 0);
    CHECK(changed([](Rules& r) { r.movement.nebula_solid += 1; }) > 0);
    CHECK(changed([](Rules& r) { r.movement.black_hole_radius -= 5; }) > 0);
    CHECK(changed([](Rules& r) { r.movement.fast_ships_bonus += 1; }) > 0);
    CHECK(changed([](Rules& r) { r.movement.drive_parsecs[2] += 1; }) > 0);
    CHECK(changed([](Rules& r) { r.movement.drive_tech[1] += 1; }) > 0);
    CHECK(changed([](Rules& r) { r.movement.fuel_range[1] += 1; }) > 0);
    CHECK(changed([](Rules& r) { r.movement.fuel_tech[3] += 1; }) > 0);
    CHECK(changed([](Rules& r) { r.leaders.level_start[2] += 1; }) > 0);
}

// A trip over free space is calculated at once instead of parsec by parsec (#1382); it has to end where the walk of the
// original ends, with nebulae and held stars near the way or not.
TEST_CASE("movement: the short way of a step ends where the walk parsec by parsec ends (#1382)", "[movement]") {
    const Rules rules = classic_rules();
    MovementState s;
    s.num_stars = 1;
    s.num_players = 2;
    Rng rng(0x2468ACE1U);
    const Movement m(s, rules.movement, rules.leaders);
    const auto cut = [](std::int64_t v) { return static_cast<int>(static_cast<std::int16_t>(v)); };
    int free = 0, stopped = 0;
    for (int n = 0; n < 60'000; ++n) {
        const std::uint32_t wide = n % 3 == 0 ? 300 : 4800;
        const int x = static_cast<int>(rng.rnd(wide)), y = static_cast<int>(rng.rnd(wide));
        const int to_x = static_cast<int>(rng.rnd(wide)), to_y = static_cast<int>(rng.rnd(wide));
        const int steps = static_cast<int>(rng.rnd(41)) - 1;
        const bool nebulae = n % 2 == 0;
        s.stars.w16(0, 0xF, to_x);
        s.stars.w16(0, 0x11, to_y);
        s.nebulae.clear();
        for (int k = 0; k < n % 4; ++k) {
            MovementNebula neb;
            neb.x = static_cast<int>(rng.rnd(wide)) - 100;
            neb.y = static_cast<int>(rng.rnd(wide)) - 100;
            neb.w = static_cast<int>(rng.rnd(40));
            neb.h = static_cast<int>(rng.rnd(40));
            neb.cells.assign(static_cast<std::size_t>(neb.w * neb.h), static_cast<std::uint8_t>(5 + rng.rnd(2)));
            s.nebulae.push_back(std::move(neb));
        }
        s.stars.set_mask(0, 0x39, n % 5 == 0 ? 2 : n % 5 == 1 ? 1 : 0);
        // The walk, as the original does it.
        const std::int64_t dx = to_x - x, dy = to_y - y, d2 = dx * dx + dy * dy;
        std::int64_t dist = 0;
        while ((dist + 1) * (dist + 1) <= d2) {
            ++dist;
        }
        int px = x, py = y;
        bool hit = false, zone = false;
        const int most = steps != 0 ? steps : 1;
        for (std::int64_t i = 1; i <= most && !(nebulae && hit) && !zone; ++i) {
            const bool there = 900 * i * i >= d2;
            const auto part = [&](std::int64_t from, std::int64_t d) {
                return d < 0 ? from - (i * 30 * -d + dist - 1) / dist : from + (i * 30 * d + dist - 1) / dist;
            };
            px = cut(there ? to_x : part(x, dx));
            py = cut(there ? to_y : part(y, dy));
            if (nebulae && m.in_nebula(px, py)) {
                hit = true;
            } else if (m.in_zone(0, px, py, 0)) {
                zone = true;
            }
            if (there) {
                break;
            }
        }
        const StepResult got = m.step_position(0, x, y, 0, steps, nebulae);
        if (got.x != (px & 0xFFFF) || got.y != (py & 0xFFFF) || got.hit_nebula != hit || got.in_zone != zone) {
            FAIL("trip " << n << " from " << x << ',' << y << " to " << to_x << ',' << to_y << " with " << steps
                         << " steps: " << got.x << ',' << got.y << " instead of " << px << ',' << py);
        }
        ++(hit || zone ? stopped : free);
    }
    CHECK(free > 1000);
    CHECK(stopped > 1000);
}

// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The frames of special devices at work, of the cloak and of the teleporter, without any game data.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <utility>
#include <vector>

#include "../sim/tactical_cases.inc"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/ui/tactical_anim.hpp"

using namespace openmoo2;
namespace sf = sim::sf;
using Kind = sim::TacticalEvent::Kind;
using Op = ui::TacticalEffectOp;

namespace {

constexpr int kShip = 1, kTarget = 2;

// A battle of the generated cases, the frames of an event in it and a device event.
sim::TacticalState battle() {
    const auto file = sim::parse_tactical_state(sim::tactical_cases::kBattles[0].state);
    REQUIRE(file.has_value());
    REQUIRE(file->state.combat.count > kTarget);
    sim::TacticalState s = file->state;
    s.view_x = 0;
    s.view_y = 0;
    s.super_fast = 0;
    s.network = 0;
    s.side_auto = 0;
    return s;
}

std::vector<ui::TacticalFrame> frames(const sim::TacticalEvent& event, const sim::TacticalState& s) {
    ui::TacticalPlayer player{[](const sim::TacticalState& state) {
        return ui::tactical_setup_from_state(state, state.combat.attacker_player);
    }};
    player.record(event, s);
    std::vector<ui::TacticalFrame> all;
    for (; !player.empty(); player.pop()) {
        all.push_back(player.front());
    }
    return all;
}

sim::TacticalEvent device(int weapon, int spin = 0) {
    return {.kind = Kind::device,
            .ship = kShip,
            .target = kTarget,
            .x = 100,
            .y = 100,
            .x2 = 340,
            .y2 = 100,
            .centre = 10,
            .centre2 = 10,
            .weapon = weapon,
            .roll = spin};
}

}  // namespace

TEST_CASE("tactical devices: the beams of the hole and of the towing beam lie below the ships (#252)",
          "[ui][tactical]") {
    const sim::TacticalState s = battle();
    for (const int weapon : {sim::kWeaponVortex, sim::kWeaponSlowing}) {
        INFO("weapon " << weapon);
        const auto all = frames(device(weapon), s);
        CHECK(all.size() == (weapon == sim::kWeaponVortex ? 12U : 8U));
        for (const ui::TacticalFrame& f : all) {
            CHECK(f.ops.empty());
            REQUIRE(f.below.size() == 1);
            CHECK(f.below[0].kind == Op::Kind::line);
            CHECK(f.below[0].at == render::Point{110, 110});
            CHECK(f.below[0].to == render::Point{350, 110});
            CHECK(f.wait == 1);
        }
    }
}

TEST_CASE("tactical devices: the web flies to the target and opens there (#252)", "[ui][tactical]") {
    constexpr int kWeb = 0x23;
    sim::TacticalState s = battle();
    const auto flight = [&] {
        std::vector<render::Point> places;
        for (const ui::TacticalFrame& f : frames(device(kWeb), s)) {
            REQUIRE(f.ops.size() == 1);
            if (f.ops[0].kind == Op::Kind::picture) {
                places.push_back(f.ops[0].at);
            } else {
                CHECK(f.ops[0].at == render::Point{350, 110});
            }
        }
        return places;
    };
    const auto slow = flight();
    REQUIRE(slow.size() > 2);
    CHECK(slow.front() == render::Point{90, 90});
    CHECK(slow[1].x > slow[0].x);
    CHECK(slow.back().x < 330);
    s.side_auto = 1;
    CHECK(flight().size() < slow.size());
}

TEST_CASE("tactical devices: a ship spins as long as the rolls say while everything else stands still (#252)",
          "[ui][tactical]") {
    constexpr int kSpinner = 0x22, kSpin = 37;
    const sim::TacticalState s = battle();
    const auto none = frames(device(kSpinner), s);
    const auto all = frames(device(kSpinner, kSpin), s);
    REQUIRE(all.size() == none.size() + kSpin);
    for (std::size_t k = none.size(); k < all.size(); ++k) {
        REQUIRE(all[k].ops.size() == 1);
        CHECK(all[k].ops[0].turn == all[k - 1].ops[k == none.size() ? 1 : 0].turn + 1);
        CHECK(all[k].tick == all[none.size()].tick);
        CHECK(all[k].wait == 0);
    }
}

TEST_CASE("tactical devices: a cloak closes and opens in steps, only in sight (#252)", "[ui][tactical]") {
    sim::TacticalState s = battle();
    struct Change {
        int roll;
        std::size_t count;
        int first, last;
    };
    for (const Change& c : {Change{1, 24, 0, 5}, Change{2, 24, 6, 1}, Change{4, 60, 0, 19}, Change{5, 36, 12, 1}}) {
        INFO("change " << c.roll);
        sim::TacticalEvent event{.kind = Kind::cloak, .ship = kShip, .target = -1, .visible = true, .roll = c.roll};
        s.super_fast = 0;
        const auto all = frames(event, s);
        REQUIRE(all.size() == c.count);
        CHECK(all.front().ops.at(0).turn == c.first);
        CHECK(all.back().ops.at(0).turn == c.last);
        s.super_fast = 1;
        CHECK(frames(event, s).size() == c.count / 2);
        event.visible = false;
        CHECK(frames(event, s).empty());
    }
}

TEST_CASE("tactical devices: a teleported ship leaves one place while it comes to the other (#252)", "[ui][tactical]") {
    const auto all =
        frames({.kind = Kind::teleport, .ship = kShip, .x = 100, .y = 100, .x2 = 340, .y2 = 200}, battle());
    REQUIRE(all.size() == 10);
    for (const ui::TacticalFrame& f : all) {
        REQUIRE(f.ops.size() == 2);
        CHECK(f.ops[0].at == render::Point{100, 100});
        CHECK(f.ops[1].at == render::Point{340, 200});
        CHECK(f.ops[0].percent + f.ops[1].percent == 100);
    }
    CHECK(all.front().ops[0].percent == 0);
}

TEST_CASE("tactical devices: a ship that retreats flies towards its side's edge into a flash (#252)",
          "[ui][tactical]") {
    sim::TacticalState s = battle();
    for (const bool attacks : {true, false}) {
        INFO("attacker " << attacks);
        s.combat.ships.w8(kShip, sf::owner, attacks ? s.combat.attacker_player : s.combat.defender_player);
        s.super_fast = 0;
        const sim::TacticalEvent event{.kind = Kind::leave, .ship = kShip, .x = 100, .y = 100, .centre = 10};
        const auto all = frames(event, s);
        REQUIRE(all.size() > 6);
        const int sign = attacks ? -1 : 1;
        const int first = attacks ? 9 : 10;  // pixels a picture, 8 from the sixth on
        for (std::size_t k = 0; k < all.size(); ++k) {
            REQUIRE(all[k].ops.size() == 1);
            const Op& op = all[k].ops[0];
            CHECK(op.kind == Op::Kind::leaving);
            CHECK(op.at == render::Point{100, 100});
            CHECK(op.frame == static_cast<int>(k));
            const int steps = static_cast<int>(k);
            CHECK(op.to.x == sign * (std::min(steps, 5) * first + std::max(steps - 5, 0) * 8));
            CHECK(all[k].wait == 1);
        }
        s.super_fast = 1;
        const auto fast = frames(event, s);
        CHECK(fast.size() == (all.size() + 2) / 3);
        CHECK(fast[1].ops[0].to.x == sign * 3 * first);
    }
}

TEST_CASE("battle pace: the place between leaves out half of what the fast animations do (#2427)", "[ui][tactical]") {
    // Every second picture: 3 of 4 stay; every third: 2 of 3; the small steps of a flight: every second.
    const auto kept = [](int every, int of) {
        int n = 0;
        for (int k = 0; k < of; ++k) {
            n += sim::shown_at_half_pace(k, every) ? 1 : 0;
        }
        return n;
    };
    CHECK(kept(2, 40) == 30);
    CHECK(kept(3, 30) == 20);
    CHECK(kept(6, 60) == 30);
    CHECK((sim::shown_at_half_pace(0, 2) && sim::shown_at_half_pace(0, 3)));  // the first picture always comes

    const sim::TacticalState normal = battle();
    sim::TacticalState fast = normal;
    fast.super_fast = 1;
    const auto count = [](const sim::TacticalEvent& event, const sim::TacticalState& s, bool half) {
        ui::TacticalPlayer player{[](const sim::TacticalState& state) {
            return ui::tactical_setup_from_state(state, state.combat.attacker_player);
        }};
        player.set_half_pace(half);
        player.record(event, s);
        return player.size();
    };
    const sim::TacticalEvent hole = device(sim::kWeaponVortex);
    CHECK(count(hole, normal, false) == 12);
    CHECK(count(hole, normal, true) == 9);
    CHECK(count(hole, fast, false) == 6);
    CHECK(count(hole, fast, true) == 6);  // the original's switch goes first
    // What the fast animations leave as slow as ever stays so.
    const sim::TacticalEvent towing = device(sim::kWeaponSlowing);
    CHECK(count(towing, fast, false) == count(towing, normal, false));
    CHECK(count(towing, normal, true) == count(towing, normal, false));
}

TEST_CASE("battle pace: every picture story has a length between at the place between (#2427)", "[ui][tactical]") {
    const sim::TacticalState normal = battle();
    sim::TacticalState fast = normal;
    fast.super_fast = 1;
    const auto count = [](const sim::TacticalEvent& event, const sim::TacticalState& s, bool half) {
        ui::TacticalPlayer player{[](const sim::TacticalState& state) {
            return ui::tactical_setup_from_state(state, state.combat.attacker_player);
        }};
        player.set_half_pace(half);
        player.record(event, s);
        return player.size();
    };
    const std::vector<std::pair<std::string, sim::TacticalEvent>> stories{
        {"cloak", {.kind = Kind::cloak, .ship = kShip, .target = -1, .roll = 1}},
        {"teleport", {.kind = Kind::teleport, .ship = kShip, .x = 100, .y = 100, .x2 = 340, .y2 = 100}},
        {"retreat", {.kind = Kind::leave, .ship = kShip, .x = 100, .y = 100, .centre = 10}},
        {"break-up", {.kind = Kind::break_up, .ship = kShip, .x = 100, .y = 100}},
        {"bombs",
         {.kind = Kind::bombs,
          .ship = kShip,
          .target = 0,
          .x = 400,
          .y = 300,
          .x2 = 160,
          .y2 = 300,
          .centre2 = 40,
          .weapon = 21}}};
    for (const auto& [name, event] : stories) {
        const std::size_t slow = count(event, normal, false), half = count(event, normal, true);
        INFO(name << ": " << slow << ", " << half << ", " << count(event, fast, false));
        CHECK(half < slow);
        CHECK(count(event, fast, false) < half);
    }
}

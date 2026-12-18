// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The ground combat screen's model without game data (issue #229, docs/re/ground-combat-screen.md): the fight it
// replays is the sim's own fight, round for round, and the troops never touch the game's generator.
#include "openmoo2/ui/ground_screen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <memory>

#include "openmoo2/sim/ground.hpp"

using namespace openmoo2;
using namespace openmoo2::ui;

namespace {

sim::InvasionResult make_fight(std::uint32_t seed, int attackers, int defenders) {
    sim::InvasionResult r;
    r.seed = seed;
    const auto put = [](sim::ground::Block& b, int cls, int count) {
        b[static_cast<std::size_t>(0xA + 2 * cls)] = static_cast<std::uint8_t>(count);
        b[static_cast<std::size_t>(0xB + 2 * cls)] = 0;
    };
    put(r.attacker, 1, attackers);
    put(r.defender, 1, defenders);
    const sim::ground::Troop troop{};
    sim::ground::side_setup(r.attacker, troop, &troop);
    sim::ground::side_setup(r.defender, troop, &troop);
    return r;
}

}  // namespace

TEST_CASE("ground screen model: the replay equals the sim's fight, round for round", "[ui][ground]") {
    for (const std::uint32_t seed : {1U, 0x40BFB5B7U, 0xDEADBEEFU}) {
        const sim::InvasionResult fight = make_fight(seed, 12, 4);
        sim::Rng rng(seed);
        sim::ground::Block a = fight.attacker;
        sim::ground::Block b = fight.defender;
        int rounds = 0;
        while (a[0x16] < 4 && b[0x16] < 4) {
            sim::ground::fight_round(rng, a, b);
            ++rounds;
        }
        GroundModel model(fight, 381);
        CHECK_FALSE(model.fight_over());
        model.fast_forward();
        model.pass();  // fast mode decides the whole fight within one pass
        CHECK(model.fight_over());
        CHECK(model.rounds() == rounds);
        CHECK(model.block(0)[0x16] == a[0x16]);
        CHECK(model.block(1)[0x16] == b[0x16]);
        CHECK(sim::ground::word(model.block(0), 0xC) == sim::ground::word(a, 0xC));
    }
}

TEST_CASE("ground screen model: a round every sixth pass", "[ui][ground]") {
    GroundModel model(make_fight(7, 12, 12), 381);
    for (int i = 0; i < 5; ++i) {
        model.pass();
    }
    CHECK(model.rounds() == 0);
    model.pass();
    CHECK(model.rounds() == 1);
    for (int i = 0; i < 12; ++i) {
        model.pass();
    }
    CHECK(model.rounds() == 3);
}

TEST_CASE("ground screen model: at most ten troops stand at the start, on both sides", "[ui][ground]") {
    GroundModel model(make_fight(3, 25, 3), 381);
    CHECK(model.units(0).size() == 10);
    CHECK(model.units(1).size() == 3);
    for (const GroundUnit& u : model.units(0)) {
        CHECK(u.x >= 31);
        CHECK(u.x <= 80);
        CHECK(u.y >= 0x169);
        CHECK(u.y <= 0x1AE);
    }
}

TEST_CASE("ground screen: a first click fast-forwards, the next one ends it", "[ui][ground]") {
    auto art = std::make_shared<GroundArt>();
    art->colony = std::make_shared<ColonyScreenArt>();
    bool done = false;
    GroundScreen screen(art, GroundTexts{}, {}, make_fight(5, 12, 4), [&] {
        done = true;
        return Transition::pop();
    });
    InputEvent click;
    click.type = InputEvent::Type::mouse_down;
    CHECK(screen.handle(click).kind == Transition::Kind::stay);
    CHECK(screen.model().fast());
    CHECK_FALSE(done);
    for (int i = 0; i < 4; ++i) {
        screen.tick();  // a few ticks: the fight is decided
    }
    CHECK(screen.model().fight_over());
    CHECK(screen.handle(click).kind == Transition::Kind::pop);
    CHECK(done);
}

TEST_CASE("ground screen model: the animation never reaches the fight's generator", "[ui][ground]") {
    // a slow and a fast replay of one fight end equal: the troops use an own generator
    const sim::InvasionResult fight = make_fight(99, 12, 4);
    GroundModel slow(fight, 461);
    GroundModel fast(fight, 381);
    fast.fast_forward();
    fast.pass();
    while (!slow.fight_over()) {
        slow.pass();
    }
    CHECK(slow.rounds() == fast.rounds());
    CHECK(slow.block(0) == fast.block(0));
    CHECK(slow.block(1) == fast.block(1));
}

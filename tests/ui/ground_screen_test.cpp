// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The ground combat screen's model without game data (issue #229, docs/re/ground-combat-screen.md): the fight it
// replays is the sim's own fight, round for round, and the troops never touch the game's generator.
#include "openmoo2/ui/ground_screen.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "click_parts.hpp"
#include "lost_press.hpp"
#include "openmoo2/formats/text.hpp"
#include "openmoo2/sim/ground.hpp"
#include "speed_fixture.hpp"

using namespace openmoo2;
using namespace openmoo2::ui;

namespace {

// A made-up ground fight.
sim::InvasionResult make_fight(std::uint32_t seed, int attackers, int defenders) {
    sim::InvasionResult r;
    r.seed = seed;
    r.screen_seed = seed ^ 0x5A5AU;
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
        GroundModel model(fight, {});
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

TEST_CASE("ground screen: the box lists the computer's bonus of the level and names officer 0 (#805, #855, #856)",
          "[ui][ground]") {
    // The text list: every entry is its number.
    formats::StringTable e;
    for (int k = 0; k < 600; ++k) {
        e.strings.push_back(std::to_string(k));
    }
    const std::vector<std::string> names(300, "tech");
    sim::ground::Block block{};
    const auto lines = [&](bool whole) { return ground_item_lines(block, names, e, "officer", whole); };
    CHECK(lines(false).empty());
    block[0x33] = 10;
    for (const bool whole : {false, true}) {
        REQUIRE(lines(whole).size() == 1);
        CHECK(lines(whole)[0].name == "123");
        CHECK(lines(whole)[0].value == 10);
    }
    block[0x33] = static_cast<std::uint8_t>(-10);  // the easiest level
    CHECK(lines(false).empty());
    REQUIRE(lines(true).size() == 1);
    CHECK(lines(true)[0].value == -10);
    block[0x33] = 0;
    block[0x34] = 6;  // points of an officer; the original's byte is 255 for a governor
    block[0x36] = 0xFF;
    CHECK(lines(false).empty());
    CHECK(lines(true).empty());
    block[0x36] = 0;
    CHECK(ground_officer(block, false) == -1);
    CHECK(ground_officer(block, true) == 0);
    REQUIRE(lines(true).size() == 1);
    CHECK(lines(true)[0].name == "officer");
    CHECK(lines(true)[0].value == 6);
}

TEST_CASE("ground screen model: a round every sixth pass", "[ui][ground]") {
    GroundModel model(make_fight(7, 12, 12), {});
    for (int i = 0; i < 4; ++i) {  // the picture before the fade in was the first pass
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
    GroundModel model(make_fight(3, 25, 3), {});
    std::array<int, 2> drawn{};
    for (const GroundDraw& d : model.picture()) {
        REQUIRE(d.kind == GroundDraw::Kind::unit);
        ++drawn[d.side];
        if (d.side == 0) {
            CHECK(d.at.x >= 31);
            CHECK(d.at.x <= 80);
        }
        CHECK(d.at.y >= 345);
        CHECK(d.at.y <= 446);
    }
    CHECK(drawn == std::array<int, 2>{10, 3});
}

TEST_CASE("ground screen: a first click fast-forwards, the next one ends it", "[ui][ground]") {
    auto art = std::make_shared<GroundArt>();
    art->colony = std::make_shared<ColonyScreenArt>();
    bool done = false;
    int stops = 0;
    GroundScreen screen(
        art, GroundTexts{}, {}, make_fight(5, 12, 4),
        [&] {
            done = true;
            return Transition::pop();
        },
        [&](const audio::EffectOrder& order) { stops += order.kind == audio::EffectOrder::Kind::stop_all ? 1 : 0; });
    InputEvent click;
    click.type = InputEvent::Type::mouse_down;
    CHECK(screen.handle(click).kind == Transition::Kind::stay);
    CHECK(screen.model().fast());
    CHECK_FALSE(done);
    for (int i = 0; i < 52; ++i) {
        screen.tick();  // the first picture stands for 16 timer ticks
    }
    CHECK_FALSE(screen.model().fight_over());
    for (int i = 0; i < 8; ++i) {
        screen.tick();
    }
    CHECK(screen.model().fight_over());
    CHECK(stops == 1);  // when it opened: the bombs before it do not sound on (#1655)
    CHECK(screen.handle(click).kind == Transition::Kind::stay);  // the click counts when the button is let go
    CHECK_FALSE(done);
    click.type = InputEvent::Type::mouse_up;
    CHECK(screen.handle(click).kind == Transition::Kind::pop);
    CHECK(done);
    CHECK(stops == 2);  // nothing sounds on after the screen
}

TEST_CASE("ground screen model: the animation never reaches the fight's generator", "[ui][ground]") {
    // a slow and a fast replay of one fight end equal: the troops use an own generator
    const sim::InvasionResult fight = make_fight(99, 12, 4);
    GroundModel slow(fight, {.horizon = 461});
    GroundModel fast(fight, {});
    fast.fast_forward();
    fast.pass();
    while (!slow.fight_over()) {
        slow.pass();
    }
    CHECK(slow.rounds() == fast.rounds());
    CHECK(slow.block(0) == fast.block(0));
    CHECK(slow.block(1) == fast.block(1));
}

TEST_CASE("ground screen model: the rifle sounds with the shot, the hit after five passes, then the rifle fades",
          "[ui][ground]") {
    using Kind = audio::EffectOrder::Kind;
    struct Case {
        std::uint8_t tech;
        audio::Effect rifle;
    };
    for (const Case& c :
         {Case{0x49, audio::Effect::rifle_9}, Case{0x65, audio::Effect::rifle_1}, Case{0x80, audio::Effect::rifle_19},
          Case{0x8A, audio::Effect::rifle_13}, Case{0x91, audio::Effect::rifle_12}}) {
        sim::InvasionResult fight = make_fight(11, 12, 6);
        fight.attacker[0x2D] = c.tech;  // the defenders have no rifle: their shots make no sound of their own
        GroundModel model(fight, {});
        std::vector<int> starts, hits, fades;
        for (int pass = 0; pass < 200 && !model.fight_over(); ++pass) {
            model.pass();
            for (const audio::EffectOrder& o : model.sounds()) {
                if (o.effect == audio::Effect::ground_hit) {
                    hits.push_back(pass);
                } else {
                    REQUIRE(o.effect == c.rifle);
                    (o.kind == Kind::play ? starts : fades).push_back(pass);
                }
            }
        }
        REQUIRE_FALSE(starts.empty());
        REQUIRE_FALSE(fades.empty());
        REQUIRE_FALSE(hits.empty());
        CHECK(fades.front() >= starts.front() + 10);
        for (const int at : fades) {
            CHECK(std::find(starts.begin(), starts.end(), at - 10) != starts.end());
            CHECK(std::find(hits.begin(), hits.end(), at - 5) != hits.end());
        }
    }
}

TEST_CASE(
    "ground screen: a shot is heard at its soldier, the hit at the other side, in a wide window at its edges "
    "(#1979)",
    "[ui][ground]") {
    using audio::Effect;
    sim::InvasionResult fight = make_fight(11, 12, 6);
    fight.attacker[0x2D] = 0x65;
    for (const std::int32_t width : {640, 1280}) {
        CAPTURE(width);
        auto art = std::make_shared<GroundArt>();
        art->colony = std::make_shared<ColonyScreenArt>();
        std::vector<audio::EffectOrder> heard;
        GroundScreen screen(
            art, GroundTexts{}, std::array<std::vector<GroundLine>, 2>{}, fight, [] { return Transition::pop(); },
            [&heard](const audio::EffectOrder& order) { heard.push_back(order); });
        screen.set_canvas({width, 480});
        for (int t = 0; t < 1200; ++t) {
            (void)screen.tick();
        }
        int shots = 0;
        int hits = 0;
        for (const audio::EffectOrder& o : heard) {
            if (o.kind != audio::EffectOrder::Kind::play) {
                continue;
            }
            REQUIRE(o.place);
            CHECK(o.place->away == 0);
            if (o.effect == Effect::rifle_1) {  // the attackers stand at the left
                ++shots;
                CHECK(o.place->across < 0);
            } else if (o.effect == Effect::ground_hit && o.spot->side == 1) {
                ++hits;
                CHECK(o.place->across > 0);
            }
        }
        CHECK(shots > 0);
        CHECK(hits > 0);
    }
}

TEST_CASE("ground screen model: a walking tank's engine starts and fades, a lost tank explodes", "[ui][ground]") {
    using Kind = audio::EffectOrder::Kind;
    sim::InvasionResult fight = make_fight(21, 30, 0);
    fight.attacker[0x2D] = 0x65;
    fight.defender[0xA] = 6;
    const sim::ground::Troop troop{};
    sim::ground::side_setup(fight.defender, troop, &troop);
    REQUIRE(fight.defender[0x16] == 0);
    GroundModel model(fight, {});
    int engines = 0, faded = 0, explosions = 0;
    for (int pass = 0; pass < 1500; ++pass) {
        model.pass();
        for (const audio::EffectOrder& o : model.sounds()) {
            engines += o.effect == audio::Effect::engine_start && o.kind == Kind::play ? 1 : 0;
            faded += o.effect == audio::Effect::engine_start && o.kind == Kind::fade ? 1 : 0;
            explosions += o.effect == audio::Effect::explosion_large ? 1 : 0;
        }
        CHECK(engines - faded >= 0);
        CHECK(engines - faded <= 6);
    }
    REQUIRE(model.fight_over());
    CHECK(engines > 0);
    CHECK(explosions > 0);
}

TEST_CASE("ground screen: a draw never moves anything, the picture follows the screen clock (#277)",
          "[ui][ground][speed]") {
    speed_test::check_screen_speed([] {
        auto art = std::make_shared<GroundArt>();
        art->colony = std::make_shared<ColonyScreenArt>();
        return std::make_unique<GroundScreen>(art, GroundTexts{}, std::array<std::vector<GroundLine>, 2>{},
                                              make_fight(5, 12, 4), [] { return Transition::pop(); });
    });
}

TEST_CASE("lost press: ground combat (#1507)", "[ui][lost-press]") {
    for (const bool original : {false, true}) {
        INFO("original clicks " << original);
        int acts = 0;
        lost_press::check<GroundScreen>(
            [&] {
                auto art = std::make_shared<GroundArt>();
                art->colony = std::make_shared<ColonyScreenArt>();
                auto out = std::make_unique<GroundScreen>(art, GroundTexts{}, std::array<std::vector<GroundLine>, 2>{},
                                                          make_fight(5, 12, 4), [&acts] {
                                                              ++acts;
                                                              return Transition::pop();
                                                          });
                out->set_original_clicks(original);
                return out;
            },
            {.acts = [&acts] { return acts; }});
    }
}

TEST_CASE("ground screen: Italian data write the name of the troops before their number (#1565)", "[ui][ground]") {
    ui::GroundTexts texts;
    texts.count_format = "%d %s";
    CHECK(ui::troop_count_text(texts, 3, "Troops") == "3 Troops");
    texts.name_first = true;
    CHECK(ui::troop_count_text(texts, 3, "Troops") == "Troops: 3");
}

// Seen in the original on 2026-12-27: the press decides a running fight, the release of the next click leaves (#2437).
TEST_CASE("ground screen: Classic's fight hears the press, its end the release", "[ui][ground][classic][clicks]") {
    ScreenStack stack;
    stack.set_original_keys([] { return true; });
    stack.push(std::make_unique<openmoo2::test::Ground>());
    auto art = std::make_shared<GroundArt>();
    art->colony = std::make_shared<ColonyScreenArt>();
    auto made = std::make_unique<GroundScreen>(
        art, GroundTexts{}, std::array<std::vector<GroundLine>, 2>{}, make_fight(5, 12, 4),
        [] { return Transition::pop(); }, [](const audio::EffectOrder&) {});
    const GroundScreen& fight = *made;
    stack.push(std::move(made));
    const auto part = [&stack](InputEvent::Type type) { openmoo2::test::mouse_part(stack, type, {300, 200}); };
    part(InputEvent::Type::mouse_down);
    CHECK(fight.model().fast());
    part(InputEvent::Type::mouse_up);
    for (int t = 0; t < 120; ++t) {
        stack.tick();
    }
    REQUIRE(fight.model().fight_over());
    part(InputEvent::Type::mouse_down);
    CHECK(stack.size() == 2);
    part(InputEvent::Type::mouse_up);
    CHECK(stack.size() == 1);
}

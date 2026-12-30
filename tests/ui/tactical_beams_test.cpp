// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The plan of a volley (docs/re/tactical-animations.md "Beams") without the player's data. The frames themselves are
// compared with the original's in tactical_anim_test.cpp.
#include "openmoo2/ui/tactical_beams.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <vector>

#include "openmoo2/audio/game_audio.hpp"
#include "openmoo2/sim/tactical_fighters.hpp"

using namespace openmoo2;
using Kind = ui::TacticalBeamOp::Kind;

namespace {

constexpr int kRange = 260;
constexpr int kRow = 200;

// A volley with the given shots, and one hit.
ui::TacticalVolley volley(std::vector<sim::TacticalShot> shots) {
    ui::TacticalVolley v;
    v.event.kind = sim::TacticalEvent::Kind::volley;
    v.event.ship = 1;
    v.event.target = 2;
    v.event.x = 100;
    v.event.y = kRow;
    v.event.x2 = 100 + kRange;
    v.event.y2 = kRow;
    v.event.shots = std::move(shots);
    v.seed = 1234;
    return v;
}

sim::TacticalShot hit(int weapon, int mods = 0) {
    return {.weapon = weapon, .count = 1, .mods = mods, .damage = 7, .absorbed = 0, .hull_hit = true};
}

// Number of drawing operations of a kind, and of sound orders, in the frames.
std::size_t count(const std::vector<ui::TacticalBeamFrame>& frames, Kind kind) {
    std::size_t n = 0;
    for (const auto& f : frames) {
        n += static_cast<std::size_t>(std::ranges::count(f.ops, kind, &ui::TacticalBeamOp::kind));
    }
    return n;
}

std::size_t sounds(const std::vector<ui::TacticalBeamFrame>& frames, audio::Effect effect,
                   audio::EffectOrder::Kind kind = audio::EffectOrder::Kind::play) {
    std::size_t n = 0;
    for (const auto& f : frames) {
        n += static_cast<std::size_t>(std::ranges::count_if(
            f.effects, [&](const audio::EffectOrder& o) { return o.effect == effect && o.kind == kind; }));
    }
    return n;
}

}  // namespace

TEST_CASE("tactical beams: a hit has its beam, its sounds and its number", "[ui][tactical]") {
    const auto frames = ui::plan_beams(volley({hit(3)}), nullptr);
    REQUIRE(frames.size() > 9);
    CHECK(frames.front().ops.size() == 1);  // the burst at the muzzle
    CHECK(frames.front().ops.front().kind == Kind::centred);
    CHECK(count(frames, Kind::line) > 0);
    CHECK(count(frames, Kind::number) == 9);
    CHECK(count(frames, Kind::shield) == 0);
    CHECK(sounds(frames, audio::Effect::rifle_1) == 1);
    CHECK(sounds(frames, audio::Effect::rifle_1, audio::EffectOrder::Kind::fade) == 1);
    CHECK(sounds(frames, audio::Effect::beam_hit_hull) == 1);
    CHECK(sounds(frames, audio::Effect::beam_hit_shield) == 0);
}

TEST_CASE("tactical beams: the shield takes a shot", "[ui][tactical]") {
    const sim::TacticalShot shot{.weapon = 3, .count = 1, .absorbed = 5, .shield_hit = true};
    const auto frames = ui::plan_beams(volley({shot}), nullptr);
    CHECK(count(frames, Kind::shield) >= 10);  // ten pictures, the middle ones again while the beam is there
    CHECK(sounds(frames, audio::Effect::beam_hit_shield) == 1);
    for (const auto& f : frames) {
        for (const auto& op : f.ops) {
            CHECK((op.kind != Kind::number || op.absorbed));
        }
    }
}

TEST_CASE("tactical beams: a shield knows when shots keep it in the row it repeats (#2498)", "[ui][tactical]") {
    std::vector<sim::TacticalShot> shots(6, {.weapon = 3, .count = 1, .absorbed = 9, .shield_hit = true});
    int in_row = 0;
    for (const auto& f : ui::plan_beams(volley(std::move(shots)), nullptr)) {
        for (const auto& op : f.ops) {
            if (op.kind == Kind::shield) {
                INFO("picture " << op.frame);
                CHECK(op.under_fire == (op.frame >= 4 && op.frame <= 6));
                in_row += op.under_fire ? 1 : 0;
            }
        }
    }
    CHECK(in_row > 6);
}

TEST_CASE("tactical beams: a beam that is thrown back has a sound of its own at the shield (#1678)", "[ui][tactical]") {
    using Order = audio::EffectOrder::Kind;
    constexpr auto kUsual = audio::Effect::beam_hit_shield, kBack = audio::Effect::beam_back_at_shield;
    CHECK(audio::effect_entry(kUsual) == 38);
    CHECK(audio::effect_entry(kBack) == 42);
    const sim::TacticalShot back{
        .weapon = 3, .count = 1, .damage = 9, .absorbed = 5, .shield_hit = true, .hull_hit = true, .reflected = true};
    // As recorded from the original's own code: the target takes nothing, so only the way back meets a shield.
    const auto alone = ui::plan_beams(volley({{.weapon = 3, .count = 1}, back}), nullptr);
    CHECK(sounds(alone, kBack) == 1);
    CHECK(sounds(alone, kBack, Order::fade) == 1);
    CHECK(sounds(alone, kUsual) == 0);
    // The first hit on the target's shield still sounds: no second sound, and that one ends with the way back.
    const sim::TacticalShot first{
        .weapon = 3, .count = 1, .damage = 9, .absorbed = 5, .shield_hit = true, .hull_hit = true};
    const auto both = ui::plan_beams(volley({first, back}), nullptr);
    CHECK(sounds(both, kUsual) == 1);
    CHECK(sounds(both, kUsual, Order::fade) == 1);
    CHECK(sounds(both, kBack) == 0);
}

TEST_CASE("tactical beams: a miss goes past without a number", "[ui][tactical]") {
    const auto frames = ui::plan_beams(volley({{.weapon = 3, .count = 1}}), nullptr);
    CHECK(count(frames, Kind::line) > 0);
    CHECK(count(frames, Kind::picture) == 0);
    CHECK(count(frames, Kind::number) == 0);
}

TEST_CASE("tactical beams: pulses, lists and beams that are thrown back", "[ui][tactical]") {
    constexpr int kThreePulses = 0x80;
    const auto one = ui::plan_beams(volley({hit(3)}), nullptr);
    const auto pulses = ui::plan_beams(volley({hit(3, kThreePulses)}), nullptr);
    CHECK(sounds(pulses, audio::Effect::rifle_1) == 3);
    CHECK(pulses.size() > one.size());

    const auto two = ui::plan_beams(volley({hit(3), hit(8)}), nullptr);
    CHECK(sounds(two, audio::Effect::rifle_1) == 1);
    CHECK(sounds(two, audio::Effect::beam_22) == 1);
    CHECK(count(two, Kind::number) == 18);

    CHECK(ui::plan_beams(volley({}), nullptr).empty());
}

TEST_CASE("tactical beams: a beam that is thrown back goes to the ship that fired", "[ui][tactical]") {
    sim::TacticalShot back = hit(3);
    back.reflected = true;
    auto v = volley({{.weapon = 3, .count = 1}, back});
    v.to.size = 1;
    const auto frames = ui::plan_beams(v, nullptr);
    CHECK(sounds(frames, audio::Effect::rifle_1) == 2);
    CHECK(count(frames, Kind::field) > 0);
    CHECK(count(frames, Kind::number) == 9);
    int unseen = 0;
    const ui::TacticalBeamOp* number = nullptr;
    for (const auto& f : frames) {
        unseen += f.unseen;
        for (const auto& op : f.ops) {
            number = number == nullptr && op.kind == Kind::number ? &op : number;
        }
    }
    CHECK(unseen == 1);
    REQUIRE(number != nullptr);
    // The damage rises at the firing ship, not at the target.
    CHECK(std::abs(number->at.x - v.event.x) < std::abs(number->at.x - v.event.x2));

    // The next beam of the list follows, and the field of a later volley is shorter.
    CHECK(sounds(ui::plan_beams(volley({{.weapon = 3, .count = 1}, back, hit(8)}), nullptr), audio::Effect::beam_22) ==
          1);
    v.field_pictures = frames.back().field_pictures;
    REQUIRE(v.field_pictures >= 10);
    CHECK(count(ui::plan_beams(v, nullptr), Kind::field) < count(frames, Kind::field));
}

TEST_CASE("tactical beams: every beam weapon ends, whatever the range", "[ui][tactical]") {
    for (int weapon = 0; weapon <= 60; ++weapon) {
        for (const int range : {0, 1, 19, 60, 333, 900}) {
            for (const int mods : {0, 0x10, 0x20, 0x80, 0x1B0}) {
                auto v = volley({hit(weapon, mods)});
                v.event.x2 = v.event.x + range;
                INFO("weapon " << weapon << ", range " << range << ", mods " << mods);
                CHECK(ui::plan_beams(v, nullptr).size() < 100);
            }
        }
    }
}

TEST_CASE("tactical beams: the ball steps on from volley to volley", "[ui][tactical]") {
    auto v = volley({hit(43)});
    const auto first = ui::plan_beams(v, nullptr);
    REQUIRE(first.back().balls > 0);
    v.balls = first.back().balls;
    CHECK(ui::plan_beams(v, nullptr).back().balls == 2 * first.back().balls);
}

// The planet's shield is drawn in its own size, but beams end as at a shield of its hull class (0xa6eae).
TEST_CASE("tactical beams: the planet stops a beam at the shield of its hull class (#252)", "[ui][tactical]") {
    const auto last_x = [](int size, int edge) {
        ui::TacticalVolley v = volley({{.weapon = 3, .count = 1, .absorbed = 9, .shield_hit = true}});
        v.to.size = size;
        v.to.edge = edge;
        std::int32_t x = 0;
        for (const auto& f : ui::plan_beams(v, nullptr)) {
            for (const ui::TacticalBeamOp& op : f.ops) {
                if (op.kind == Kind::line) {
                    x = std::max({x, op.at.x, op.to.x});
                }
            }
        }
        return x;
    };
    REQUIRE(last_x(6, -1) > 0);
    CHECK(last_x(6, -1) == last_x(6, 6));
    CHECK(last_x(6, 3) > last_x(6, 6));  // nearer to the middle
}

// The rules count the random draws an attack leaves behind (sim/tactical_fighters.hpp): they must know how long the
// beams drawn here last.
TEST_CASE("tactical beams: a fighter's beam lasts as long as the rules think", "[ui][tactical]") {
    constexpr int kWeapons = 47;
    for (int weapon = 0; weapon < kWeapons; ++weapon) {
        const auto look = sim::fighter_beam_look(weapon);
        for (int range = 0; range < 400; range += 7) {
            ui::TacticalVolley v;
            v.event = {.kind = sim::TacticalEvent::Kind::fighter_attack,
                       .x = 102,
                       .y = 102,
                       .x2 = 100 + range,
                       .y2 = 100,
                       .weapon = weapon};
            const auto frames = ui::plan_fighter_attack(v, {{0, 0}}, nullptr);
            INFO("weapon " << weapon << " range " << range);
            REQUIRE(static_cast<int>(frames.size()) == (look ? sim::fighter_beam_time(*look, range).frames + 1 : 0));
        }
    }
}

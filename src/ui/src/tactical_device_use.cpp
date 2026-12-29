// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The frames of a special weapon that is used at a ship (docs/re/tactical-animations.md "Special devices at work").
#include <algorithm>
#include <memory>
#include <tuple>
#include <utility>

#include "openmoo2/ui/tactical_anim.hpp"

namespace openmoo2::ui {
namespace {

using Op = TacticalEffectOp;
using Sound = audio::Effect;
namespace sf = sim::sf;

constexpr int kSpinner = 0x22, kWeb = 0x23, kConverter = 0x26, kSecondWeb = 0x2D;
constexpr int kPercent = 10;  // the glass ball of the field grows by that much
constexpr int kBallFrames = 10;
constexpr int kHoleFrames = 12;
constexpr int kHoldFrames = 8;
constexpr int kSpinFrames = 8;
constexpr int kLastSpin = 3;      // the last pictures of the beam go round while the target begins to turn
constexpr int kHitStarts = 9;     // the converter's hit shows from this picture of its beam on
constexpr int kHitMiddle = 0x3C;  // of its picture
constexpr int kWebMiddle = 20;    // of the ball that flies
constexpr int kWebFlight = 6;     // pixels a picture; with AUTO four times that
constexpr int kWebAutoFlight = 24;

// The web's opening picture by hull class.
int web_picture(int hull) {
    return kEffectWebOpens + (hull == 0 ? 0 : hull < 3 ? 1 : hull < 4 ? 2 : 3);
}

// Ends a looping sound.
audio::EffectOrder fade(Sound sound) {
    return {.effect = sound, .kind = audio::EffectOrder::Kind::fade};
}

}  // namespace

// The frames of a special device at work, by its weapon number.
void TacticalPlayer::record_device(const sim::TacticalEvent& event, const sim::TacticalState& state) {
    const render::Point a{event.x + event.centre - state.view_x * kTacticalCell,
                          event.y + event.centre - state.view_y * kTacticalCell};
    const render::Point t{event.x2 + event.centre2 - state.view_x * kTacticalCell,
                          event.y2 + event.centre2 - state.view_y * kTacticalCell};
    const render::Point a_cell{a.x - event.centre, a.y - event.centre};
    const render::Point t_cell{t.x - event.centre2, t.y - event.centre2};
    const auto next = [&](int k) { return next_picture(k, state, 2); };
    const auto all = whole(state);
    // Queues one frame of a scene with the waiting sounds.
    const auto add = [&](const std::shared_ptr<const TacticalScene>& scene, int wait) -> TacticalFrame& {
        TacticalFrame f = frame_of(state, wait);
        f.scene = scene;
        f.ops_tick = tick_;
        f.effects = std::exchange(pending_, {});
        frames_.push_back(std::move(f));
        return frames_.back();
    };
    const auto line = [&](int entry, int frame, int glass) {
        return Op{.kind = Op::Kind::line, .at = a, .to = t, .entry = entry, .frame = frame, .glass = glass};
    };
    const auto height = [&](int entry) {
        if (effect_art_) {
            if (const auto it = effect_art_->pictures.find(entry);
                it != effect_art_->pictures.end() && !it->second.empty()) {
                return it->second.front()->size.h;
            }
        }
        return 0;
    };
    const Op firing{.kind = Op::Kind::ship, .at = a_cell, .ship = event.ship};
    switch (event.weapon) {
        // The freezing device: its beam, then the ball grows round the target.
        case sim::kWeaponFreeze: {
            const auto still = without(state, event.ship);
            use_colours(kEffectFieldBeam);
            pending_.push_back({.effect = Sound::device_10});
            for (int k = 0; k < pictures(kEffectFieldBeam); k = next(k)) {
                add(still, 2).ops = {line(kEffectFieldBeam, k, Op::kOpaque), firing};
            }
            pending_.push_back(fade(Sound::device_10));
            pending_.push_back({.effect = Sound::device_10});
            for (int k = 0; k < kBallFrames; k = next(k)) {
                add(all, 1).ops = {Op{.kind = Op::Kind::field, .at = t, .ship = event.target, .percent = k * kPercent}};
            }
            pending_.push_back(fade(Sound::device_10));
            break;
        }
        // Spin: the beam turns the target round.
        case kSpinner: {
            const auto still = without(state, event.target);
            const std::int32_t still_tick = tick_;
            Op target{.kind = Op::Kind::ship, .at = t_cell, .ship = event.target};
            add(still, 0).ops = {target};
            use_colours(kEffectSpinColours);
            const int count = pictures(kEffectSpinBeam);
            // Every picture is drawn over the one that was made without the target.
            const auto over = [&](int wait, std::vector<Op> ops) {
                TacticalFrame& f = add(still, wait);
                f.under = still;
                f.under_tick = still_tick;
                f.ops = std::move(ops);
            };
            pending_.push_back({.effect = Sound::beam_11});
            for (int k = 0; k < count; k = next(k)) {
                over(1, {line(kEffectSpinBeam, k, Op::kOpaque), firing, target});
            }
            pending_.push_back(fade(Sound::beam_11));
            pending_.push_back({.effect = Sound::beam_11});
            for (int k = 0; k < kSpinFrames; k = next(k)) {
                ++target.turn;
                over(2, {line(kEffectSpinBeam, std::max(0, count - kLastSpin + k % kLastSpin), Op::kOpaque), target,
                         firing});
            }
            pending_.push_back(fade(Sound::beam_11));
            pending_.push_back({.effect = Sound::device_3});
            const std::int32_t engines = tick_;
            for (int k = 0; k < event.roll; ++k) {
                ++target.turn;
                TacticalFrame& f = add(still, 0);
                f.tick = still_tick;
                f.ops_tick = tick_ = engines;  // the engines stand still
                f.ops = {target};
            }
            pending_.push_back(fade(Sound::device_3));
            break;
        }
        // Web: the ball flies to the target and opens.
        case kWeb:
        case kSecondWeb: {
            const bool quick = state.side_auto != 0;
            const render::Point from{a.x - kWebMiddle, a.y - kWebMiddle};
            const render::Point to{t.x - kWebMiddle, t.y - kWebMiddle};
            render::Point at = from;
            pending_.push_back({.effect = Sound::device_27});
            for (int k = 0; at != to; ++k) {
                add(all, 0).ops = {Op{.at = at, .entry = kEffectWebBall, .frame = k % pictures(kEffectWebBall)}};
                std::tie(at.x, at.y) = sim::TacticalBattle::interpolate(at.x, at.y, from.x, from.y, to.x, to.y,
                                                                        quick ? kWebAutoFlight : kWebFlight);
            }
            pending_.push_back(fade(Sound::device_27));
            pending_.push_back({.effect = Sound::device_68});
            const int entry = web_picture(state.combat.ships.u8(event.target, sf::hull_class));
            for (int k = 0; k < pictures(entry); k += quick ? 2 : 1) {
                add(all, 0).ops = {
                    Op{.kind = Op::Kind::centred, .at = t, .entry = entry, .frame = k, .glass = Op::kWebGlass}};
            }
            pending_.push_back(fade(Sound::device_68));
            break;
        }
        // Black hole: the beam below the ships.
        case sim::kWeaponVortex: {
            // It ends half of the picture's height above the middle of the target.
            const render::Point end{t.x, t.y - height(kEffectHoleBeam) / 2};
            use_colours(kEffectHoleBeam);
            pending_.push_back({.effect = Sound::device_10});
            for (int k = 0; k < kHoleFrames; k = next(k)) {
                Op beam = line(kEffectHoleBeam, k % pictures(kEffectHoleBeam), Op::kOpaque);
                beam.to = end;
                add(all, 1).below = {beam};
            }
            pending_.push_back(fade(Sound::device_10));
            break;
        }
        // Converter: its beam and the hit on the target.
        case kConverter:
            use_colours(kEffectConverterBeam);
            pending_.push_back({.effect = Sound::blast_20});
            for (int k = 0; k < pictures(kEffectConverterBeam); k = next(k)) {
                TacticalFrame& f = add(all, 2);
                f.ops = {line(kEffectConverterBeam, k, Op::kOpaque)};
                if (k >= kHitStarts) {
                    f.ops.push_back(Op{.at = {t.x - kHitMiddle, t.y - kHitMiddle},
                                       .entry = kEffectConverterHit,
                                       .frame = std::min(k - kHitStarts, pictures(kEffectConverterHit) - 1),
                                       .glass = 2});
                }
            }
            pending_.push_back(fade(Sound::blast_20));
            break;
        // Slowing beam below the ships.
        case sim::kWeaponSlowing:
            for (int k = 0; k < kHoldFrames; ++k) {
                add(all, 1).below = {line(kEffectHoldBeam, std::min(k, pictures(kEffectHoldBeam) - 1), Op::kHoldGlass)};
            }
            break;
        default:
            break;
    }
}

// A ship gets dark or bright again (roll says which way).
void TacticalPlayer::record_cloak(const sim::TacticalEvent& event, const sim::TacticalState& state) {
    constexpr int kDark = 1, kBright = 2, kOut = 4, kBack = 5;
    constexpr int kHalf = 6, kGone = 20, kGoneAgain = 12;  // how dark it gets (draw_tactical_cloaking)
    const int count = event.roll == kOut ? 60 : event.roll == kBack ? 36 : 24;
    const sim::RecordTable& S = state.combat.ships;
    const render::Point at{(S.u8(event.ship, sf::grid_x) - state.view_x) * kTacticalCell,
                           (S.u8(event.ship, sf::grid_y) - state.view_y) * kTacticalCell};
    const auto still = without(state, event.ship);
    pending_.push_back({.effect = Sound::device_10});
    for (int k = 0; k < count; k = next_picture(k, state, 2)) {
        const int level = event.roll == kDark     ? k / 4
                          : event.roll == kBright ? kHalf - k / 4
                          : event.roll == kOut    ? std::min(k / 3, kGone)
                                                  : kGoneAgain - k / 3;
        TacticalFrame f = frame_of(state, 1);
        f.scene = still;
        if (event.target < 0) {
            f.panel = nullptr;  // not in a volley: the panel is as it is now
        }
        f.ops = {Op{.kind = Op::Kind::cloaked, .at = at, .frame = k, .ship = event.ship, .turn = level}};
        f.effects = std::exchange(pending_, {});
        frames_.push_back(std::move(f));
    }
    pending_.push_back(fade(Sound::device_10));
}

// A teleport: the pixels leave the old place and appear at the new one.
void TacticalPlayer::record_teleport(const sim::TacticalEvent& event, const sim::TacticalState& state) {
    constexpr int kFrames = 10, kStep = 10, kPitch = -2500, kPlainHull = 2;
    const int hull = state.combat.ships.u8(event.ship, sf::hull_class);
    const auto still = without(state, event.ship);
    const auto place = [&](int x, int y) {
        return render::Point{x - state.view_x * kTacticalCell, y - state.view_y * kTacticalCell};
    };
    pending_.push_back({.effect = Sound::teleport, .pitch = (hull - kPlainHull) * kPitch});
    for (int k = 0; k < kFrames; k = next_picture(k, state, 2)) {
        TacticalFrame f = frame_of(state, 0);
        f.scene = still;
        f.panel = nullptr;
        f.list_empty = k == 0;  // as when a ship breaks up
        Op ship{.kind = Op::Kind::scattered, .frame = 2 * k, .ship = event.ship, .percent = k * kStep};
        ship.at = place(event.x, event.y);
        f.ops.push_back(ship);
        ship.at = place(event.x2, event.y2);
        ship.frame = 2 * k + 1;
        ship.percent = 100 - k * kStep;
        f.ops.push_back(ship);
        f.effects = std::exchange(pending_, {});
        frames_.push_back(std::move(f));
    }
    pending_.push_back(fade(Sound::teleport));
}

// A ship that retreats: a flash opens in front of it, the ship flies into it and the flash closes (0x32d94).
void TacticalPlayer::record_leave(const sim::TacticalEvent& event, const sim::TacticalState& state) {
    constexpr int kFastStep = 3, kSlowFrames = 5, kPitch = -2500, kPlainHull = 2;
    constexpr int kAttackerWay = 0x1C, kDefenderWay = 0x1F;  // from the ship's edge to the flash
    const sim::RecordTable& S = state.combat.ships;
    const bool attacks = S.u8(event.ship, sf::owner) == (state.combat.attacker_player & 0xFFFF);
    const int way = attacks ? kAttackerWay : kDefenderWay;
    Op leaving{.kind = Op::Kind::leaving,
               .at = {event.x - state.view_x * kTacticalCell, event.y - state.view_y * kTacticalCell},
               .entry = kEffectRetreat,
               .glass = Op::kOpaque,
               .ship = event.ship,
               .turn = event.centre};
    const auto still = without(state, event.ship);
    use_colours(kEffectRetreat);
    pending_.push_back({.effect = Sound::retreat, .pitch = (S.u8(event.ship, sf::hull_class) - kPlainHull) * kPitch});
    for (int k = 0; k < pictures(kEffectRetreat);) {
        TacticalFrame f = frame_of(state, 1);
        f.scene = still;
        f.panel = lists_ ? lists_ : made_;
        f.status = lists_ ? made_ : nullptr;
        leaving.frame = k;
        f.ops = {leaving};
        f.ops_tick = tick_;
        f.effects = std::exchange(pending_, {});
        frames_.push_back(std::move(f));
        const int pixels = (k < kSlowFrames ? way / 3 : way / 4 + 1) * (next_picture(k, state, kFastStep) - k);
        leaving.to.x += attacks ? -pixels : pixels;
        k = next_picture(k, state, kFastStep);
    }
}

}  // namespace openmoo2::ui

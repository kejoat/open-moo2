// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The frames of launches, hits and explosions (docs/re/tactical-animations.md "Missiles and torpedoes", "A ship breaks
// up", "Blasts").
#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <utility>

#include "openmoo2/ui/tactical_anim.hpp"
#include "tactical_formations.hpp"

namespace openmoo2::ui {
namespace {

using Kind = sim::TacticalEvent::Kind;
using Op = TacticalEffectOp;
using Sound = audio::Effect;
namespace sf = sim::sf;

constexpr int kFacing = 0x23;  // combat ship record byte
constexpr int kTick = 1;       // a frame of these animations stays for one timer tick
constexpr int kFieldFrames = 15;
constexpr int kFieldMiddle = 0x24;
constexpr int kMonsterOwner = 10;  // the sides from here on break up in their own way
constexpr int kMonsterFrames = 16;
constexpr int kNumberFrames = 9;
constexpr int kAnyCount = 12;  // pictures of an explosion in a test without the player's data
constexpr int kGone = 5;       // destroyed

int hull_group(int hull) {
    return hull == 0 ? 0 : hull < 3 ? 1 : 2;
}

// The sounds of a ship that breaks up: one of three for its hull.
void break_up_sounds(int hull, int roll, std::vector<audio::EffectOrder>& out) {
    switch (hull + roll - 1) {
        case 0:
        case 3:
            out.push_back({.effect = Sound::beam_hit_hull});
            break;
        case 2:
        case 5:
            out.push_back({.effect = Sound::explosion_large});
            out.push_back({.effect = Sound::explosion_long});
            break;
        default:
            out.push_back({.effect = Sound::explosion_small});
            break;
    }
}

struct MonsterBreakUp {
    int entry = 0;  // of the larger hull; the others have the next one
    Sound sound = Sound::monster_62;
};
MonsterBreakUp monster_break_up(int owner) {
    switch (owner) {
        case 11:
            return {0x49, Sound::monster_66};
        case 12:
            return {0x45, Sound::monster_65};
        case 13:
            return {0x4B, Sound::monster_64};
        case 14:
            return {0x4D, Sound::monster_62};
        default:
            return {0x47, Sound::monster_63};
    }
}

audio::EffectOrder launch_sound(int weapon) {
    switch (weapon) {
        case 14:
            return {.effect = Sound::missile_launch, .pitch = 500};
        case 16:
            return {.effect = Sound::missile_launch, .pitch = -1500};
        case 17:
            return {.effect = Sound::missile_launch, .pitch = -2500};
        case 18:
            return {.effect = Sound::launch_61};
        case 19:
            return {.effect = Sound::launch_60};
        case 20:
            return {.effect = Sound::launch_59};
        default:
            return {.effect = Sound::missile_launch};
    }
}

}  // namespace

std::shared_ptr<const TacticalScene> TacticalPlayer::whole(const sim::TacticalState& state) {
    return std::make_shared<TacticalScene>(TacticalScene{setup_of(state), state});
}

std::shared_ptr<const TacticalScene> TacticalPlayer::without(const sim::TacticalState& state, int ship) {
    auto s = std::make_shared<TacticalScene>(TacticalScene{setup_of(state), state});
    s->setup.hidden = ship;
    return s;
}

int TacticalPlayer::pictures(int entry) const {
    const int n = effect_art_ ? effect_art_->frames(entry) : 0;
    return n > 0 ? n : kAnyCount;
}

// Drawing a picture with a palette part changes the colours of the beams for good.
void TacticalPlayer::use_colours(int entry) {
    if (effect_art_) {
        if (const auto it = effect_art_->colours.find(entry); it != effect_art_->colours.end()) {
            const auto& [first, colours] = it->second;
            for (std::size_t k = 0; k < colours.size() && first + k < beam_colours_.size(); ++k) {
                beam_colours_.at(first + k) = colours[k];
            }
        }
    }
}

// A frame of the map as it is now. A ship that is hit on its way is still drawn apart from the others.
TacticalFrame TacticalPlayer::frame_of(const sim::TacticalState& state, int wait) {
    TacticalFrame f;
    f.tick = tick_++;
    if (flying_ >= 0) {
        f.scene = scene(state, flying_, start_facing_);
        f.mover = {flying_, x_, y_, state.combat.ships.u8(flying_, kFacing), tick_};
        f.panel = background_;
    } else {
        f.scene = whole(state);
        f.panel = before_fire_;
        f.status = bars_;
    }
    f.wait = wait;
    // The pictures that other animations have left stay in the colours of the last beams.
    f.beams = TacticalBeamFrame{.colours = beam_colours_, .balls = beam_balls_};
    return f;
}

void TacticalPlayer::record_stacks(const sim::TacticalEvent& event, const sim::TacticalState& state) {
    const auto add = [&](TacticalFrame frame) {
        frame.effects = std::exchange(pending_, {});
        frames_.push_back(std::move(frame));
    };
    switch (event.kind) {
        case Kind::stacks_begin:
            before_fire_ = whole(state);  // the panel does not change while they fly
            bars_.reset();
            break;
        case Kind::launch:
            pending_.push_back(launch_sound(event.weapon));
            break;
        case Kind::stacks_step:
            if (event.visible) {
                TacticalFrame f = frame_of(state, 0);
                over_stored(f);
                add(std::move(f));
            }
            break;
        case Kind::stack_field: {
            const sim::RecordTable& S = state.combat.ships;
            const auto still = without(state, event.ship);
            pending_.push_back({.effect = Sound::field_4});
            use_colours(kEffectField);
            for (int k = 0; k < kFieldFrames; ++k) {
                TacticalFrame f = frame_of(state, kTick);
                f.scene = still;
                if (flying_ != event.ship) {
                    f.mover = {event.ship, S.u8(event.ship, sf::grid_x) * kTacticalCell,
                               S.u8(event.ship, sf::grid_y) * kTacticalCell, S.u8(event.ship, kFacing), tick_};
                }
                f.ops.push_back({.kind = Op::Kind::picture,
                                 .at = {event.x - state.view_x * kTacticalCell - kFieldMiddle,
                                        event.y - state.view_y * kTacticalCell - kFieldMiddle},
                                 .entry = kEffectField,
                                 .frame = k % pictures(kEffectField)});
                add(std::move(f));
            }
            pending_.push_back({.effect = Sound::field_4, .kind = audio::EffectOrder::Kind::fade});
            break;
        }
        case Kind::stack_hit: {
            TacticalVolley v = volley_of(event, state);
            v.to = beam_ship(*whole(state), event.ship);
            for (TacticalBeamFrame& beams : plan_stack_hit(v, beam_art_.get())) {
                TacticalFrame f = frame_of(state, kTick);
                std::ranges::copy(beams.effects, std::back_inserter(pending_));
                f.beams = std::move(beams);
                add(std::move(f));
            }
            break;
        }
        case Kind::fighter_attack: {
            const sim::RecordTable& K = state.combat.stacks;
            const int m = event.target;
            TacticalVolley v = volley_of(event, state);
            if (!event.at_stack) {
                v.to = beam_ship(*whole(state), event.ship);
            }
            std::vector<render::Point> units;
            for (const render::Point d : tactical_formation({.kind = 4,
                                                             .weapon = K.i16(m, sim::mf::weapon),
                                                             .count = K.i16(m, sim::mf::count),
                                                             .facing = K.u8(m, sim::mf::facing),
                                                             .stardate = state.stardate})) {
                units.push_back(d);
            }
            sim::TacticalState apart = state;
            apart.combat.stacks.w16(m, sim::mf::weapon, 0);  // the screen is drawn without them, they are put on later
            const auto still = whole(apart);
            const auto stacks = std::make_shared<const sim::RecordTable>(K);
            for (TacticalBeamFrame& beams : plan_fighter_attack(v, units, beam_art_.get())) {
                TacticalFrame f = frame_of(state, kTick);
                if (beams.fighters_apart) {
                    f.scene = still;
                    f.fighters = stacks;
                    f.fighter = m;
                }
                std::ranges::copy(beams.effects, std::back_inserter(pending_));
                beam_colours_ = beams.colours;
                beam_balls_ = beams.balls;
                f.beams = std::move(beams);
                add(std::move(f));
            }
            break;
        }
        default:
            break;
    }
}

void TacticalPlayer::record_break_up(const sim::TacticalEvent& event, const sim::TacticalState& state) {
    const sim::RecordTable& S = state.combat.ships;
    const int owner = S.u8(event.ship, sf::original_owner);
    const int hull = S.u8(event.ship, sf::hull_class);
    const render::Point cell{event.x - state.view_x * kTacticalCell, event.y - state.view_y * kTacticalCell};
    const int step = fast(state) ? 2 : 1;
    sim::TacticalState after = state;
    after.combat.ships.w8(event.ship, sf::removed, kGone);
    const auto gone = whole(after);
    const bool monster = owner >= kMonsterOwner;
    // The whole screen has been drawn just before, the panel as well.
    const auto shown = monster ? gone : without(state, event.ship);
    const auto earlier = before_fire_ ? before_fire_ : whole(state);
    before_fire_ = shown;
    bars_.reset();
    int count = kMonsterFrames;
    Op op;
    op.ship = event.ship;
    if (monster) {
        const MonsterBreakUp look = monster_break_up(owner);
        op.kind = Op::Kind::monster;
        op.entry = look.entry + (hull == 2 ? 1 : 0);
        op.at = cell;
        if (owner <= kMonsterOwner + 4) {
            pending_.push_back({.effect = look.sound});
        }
    } else {
        constexpr std::array<render::Point, 3> kCorner{{{-12, -9}, {-23, -20}, {-47, -44}}};
        const auto group = static_cast<std::size_t>(hull_group(hull));
        const int middle = hull == 0 ? 10 : hull < 3 ? 20 : 30;
        op.entry = kEffectBreakUp + hull_group(hull);
        op.at = {cell.x + middle + kCorner.at(group).x, cell.y + middle + kCorner.at(group).y};
        count = pictures(op.entry);
        break_up_sounds(hull, event.roll, pending_);
    }
    for (int k = 0; k < count; k += step) {
        TacticalFrame f = frame_of(state, kTick);
        const bool there = !monster && k < count / 2;
        f.scene = there ? shown : gone;
        f.panel = monster && k == 0 ? earlier : shown;
        f.list_empty = k == 0 && !monster;
        f.mover = {};
        if (there) {
            f.mover = {event.ship, event.x, event.y, S.u8(event.ship, kFacing), tick_};
        }
        op.frame = k;
        f.ops = {op};
        f.effects = std::exchange(pending_, {});
        frames_.push_back(std::move(f));
    }
    if (monster) {
        TacticalFrame f = frame_of(state, 0);
        f.scene = gone;
        f.panel = shown;
        f.mover = {};
        frames_.push_back(std::move(f));
    }
}

void TacticalPlayer::record_blast(const sim::TacticalEvent& event, const sim::TacticalState& state) {
    const sim::RecordTable& S = state.combat.ships;
    const auto cell = [&](int ship) {
        return render::Point{(S.u8(ship, sf::grid_x) - state.view_x) * kTacticalCell,
                             (S.u8(ship, sf::grid_y) - state.view_y) * kTacticalCell};
    };
    switch (event.kind) {
        case Kind::blast:
            blast_ = event;
            if (event.sphere == 3) {
                pending_.push_back({.effect = Sound::blast_47});
                pending_.push_back({.effect = Sound::blast_8});
                if (event.roll == 1) {
                    pending_.push_back({.effect = Sound::volume_sample});
                }
            } else if (event.sphere == 4) {
                pending_.push_back({.effect = Sound::blast_25});
                pending_.push_back({.effect = Sound::blast_8});
            } else {
                pending_.push_back({.effect = Sound::blast_20});
            }
            blast_scene_ = without(state, event.ship);
            blast_tick_ = tick_++;
            break;
        case Kind::blast_step: {
            if (!blast_scene_) {
                break;
            }
            const render::Point at{blast_.x - state.view_x * kTacticalCell, blast_.y - state.view_y * kTacticalCell};
            const int hull = S.u8(event.ship, sf::hull_class);
            const int half = hull == 0 ? 10 : hull < 3 ? 20 : 30;
            const render::Point middle{at.x + half, at.y + half};
            const bool of_ship = blast_.sphere >= 3;
            const int entry = of_ship              ? kBlastPictures + blast_.sphere - 3
                              : blast_.sphere == 2 ? kEffectBlastSmall
                                                   : kEffectBlastSphere;
            use_colours(entry);
            TacticalFrame f;
            f.scene = blast_scene_;
            f.tick = blast_tick_;
            f.panel = before_fire_;
            f.status = bars_;
            f.wait = kTick;
            f.ops_tick = tick_;
            f.beams = TacticalBeamFrame{.colours = beam_colours_, .balls = beam_balls_};
            if (of_ship) {
                const int left = std::min(99, 100 - (blast_.sphere == 3 ? 10 * event.frame : 8 * (event.frame - 4)));
                if (left >= 2) {
                    f.ops.push_back({.kind = Op::Kind::wreck,
                                     .at = middle,
                                     .ship = event.ship,
                                     .turn = event.frame,
                                     .percent = left});
                }
            }
            for (const sim::TacticalHarm& h : blast_.harm) {
                render::Point p = cell(h.ship);
                for (const sim::TacticalShake& s : event.shaken) {
                    if (s.ship == h.ship) {
                        p = {p.x + s.dx, p.y + s.dy};
                    }
                }
                f.ops.push_back({.kind = Op::Kind::ship, .at = p, .ship = h.ship});
            }
            f.ops.push_back({.kind = Op::Kind::centred,
                             .at = middle,
                             .entry = entry,
                             .frame = std::min(event.frame, pictures(entry) - 1),
                             .glass = of_ship              ? 1
                                      : blast_.sphere == 2 ? -1
                                                           : 0});
            if (!of_ship) {
                f.ops.push_back({.kind = Op::Kind::ship, .at = at, .ship = event.ship});
            }
            f.effects = std::exchange(pending_, {});
            frames_.push_back(std::move(f));
            break;
        }
        case Kind::blast_harm: {
            const auto under = std::exchange(blast_scene_, nullptr);
            struct Number {
                sim::TacticalHarm harm;
                int age = 0;
            };
            std::vector<Number> numbers;
            for (const sim::TacticalHarm& h : event.harm) {
                if (h.damage > 0 || h.absorbed > 0) {
                    numbers.push_back({h, 0});
                }
            }
            do {
                TacticalFrame f = frame_of(state, kTick);
                // The map of the blast was drawn into the picture all others start with: its ships stay below.
                f.under = under;
                f.under_tick = blast_tick_;
                for (std::size_t i = 0; i < numbers.size(); ++i) {
                    const sim::TacticalHarm h = numbers[i].harm;
                    const int k = numbers[i].age++;
                    const render::Point p = cell(h.ship);
                    const int hull = S.u8(h.ship, sf::hull_class);
                    const int half = hull == 0 ? 10 : hull < 3 ? 20 : 30;
                    const auto show = [&](int value, int dx, bool absorbed) {
                        if (value <= 0) {
                            return;
                        }
                        TacticalBeamOp op;
                        op.kind = TacticalBeamOp::Kind::number;
                        op.at = {p.x + half + hull * 8 + k + dx, p.y + half - hull * 8 - k};
                        op.value = value;
                        op.absorbed = absorbed;
                        op.frame = k;
                        f.beams->ops.push_back(std::move(op));
                    };
                    show(h.damage, 0, false);
                    show(h.absorbed, -20, true);
                    if (numbers[i].age == kNumberFrames) {
                        // As in the original the next number takes this place and waits for the next picture.
                        numbers.erase(numbers.begin() + static_cast<std::ptrdiff_t>(i));
                    }
                }
                f.effects = std::exchange(pending_, {});
                frames_.push_back(std::move(f));
            } while (!numbers.empty());
            break;
        }
        default:
            break;
    }
}

}  // namespace openmoo2::ui

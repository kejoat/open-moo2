// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The frames of launches, hits and explosions (docs/re/tactical-animations.md "Missiles and torpedoes", "A ship breaks
// up", "Blasts").
#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <tuple>
#include <utility>

#include "openmoo2/sim/empire_layout.hpp"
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
constexpr int kMonsterFrames = 16;
constexpr int kNumberFrames = 9;
constexpr int kAnyCount = 12;  // pictures of an explosion in a test without the player's data
constexpr int kGone = 5;       // destroyed
constexpr int kFacings = 16;
constexpr int kBombStep = 6, kHalfFastBombStep = 8, kFastBombStep = 12;  // pixels a picture
constexpr int kBombMiddle = 0x11, kBombHitMiddle = 0x0C;
constexpr int kTransportStep = 20, kTransportReach = 60, kTransportFrames = 8;
constexpr int kNumberAside = 8, kPeopleAside = 10;

// Small, middle and large hulls (0, 1-2, 3 up) have their own explosion pictures and sounds.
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
// Picture and sound of a monster's break-up, by its side 10..14.
MonsterBreakUp monster_break_up(int kind) {
    switch (kind) {
        case 1:
            return {0x49, Sound::monster_66};
        case 2:
            return {0x45, Sound::monster_65};
        case 3:
            return {0x4B, Sound::monster_64};
        case 4:
            return {0x4D, Sound::monster_62};
        default:
            return {0x47, Sound::monster_63};
    }
}

// The launch sound of a missile weapon, some at another pitch.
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

// The scene as it is, and the same without the one ship that is drawn apart.
std::shared_ptr<const TacticalScene> TacticalPlayer::whole(const sim::TacticalState& state) {
    return std::make_shared<TacticalScene>(TacticalScene{setup_of(state), state});
}

std::shared_ptr<const TacticalScene> TacticalPlayer::without(const sim::TacticalState& state, int ship) {
    auto s = std::make_shared<TacticalScene>(TacticalScene{setup_of(state), state});
    s->setup.hidden = ship;
    return s;
}

// How many pictures an explosion has, a fixed number without the player's data.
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

// The ship is still turning: drawn apart from the others, with the panel as it was last made.
void TacticalPlayer::in_turn(TacticalFrame& frame, const sim::TacticalState& state) {
    const sim::RecordTable& S = state.combat.ships;
    const int facing = S.u8(turned_, kFacing);
    auto now = std::make_shared<TacticalScene>(*scene(state, turned_, facing));
    const render::Point at{S.u8(turned_, sf::grid_x) * kTacticalCell, S.u8(turned_, sf::grid_y) * kTacticalCell};
    now->setup.hidden_at = at;
    now->setup.stacks_apart = false;
    frame.scene = std::move(now);
    frame.mover = {turned_, at.x, at.y, facing, tick_};
    if (made_) {
        frame.panel = lists_ ? lists_ : made_;
        frame.status = lists_ ? made_ : nullptr;
    }
}

// Missiles and fighters: launch sounds, their steps, the field round a ship, hits and fighter attacks.
void TacticalPlayer::record_stacks(const sim::TacticalEvent& event, const sim::TacticalState& state) {
    const auto add = [&](TacticalFrame frame) {
        frame.effects = std::exchange(pending_, {});
        frames_.push_back(std::move(frame));
    };
    switch (event.kind) {
        case Kind::stacks_begin:
            // They start to fly: keep the panel, with the stacks its radar had.
            before_fire_ = whole(state);  // the panel does not change while they fly
            answered_ = false;
            if (made_) {  // its radar has the stacks where they were when the panel was made, also those launched since
                auto now = std::make_shared<TacticalScene>(*before_fire_);
                now->state.combat.stacks = made_->state.combat.stacks;
                before_fire_ = std::move(now);
            }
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
        // A field catches the stack: its pictures round the point. Every draw moves the picture on by one, also from
        // one catch to the next and to the next battle (verified 2026-12-24), so only the first catch of all begins
        // with the first picture.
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
                                 .frame = running_->catching_field++ % pictures(kEffectField)});
                add(std::move(f));
            }
            pending_.push_back({.effect = Sound::field_4, .kind = audio::EffectOrder::Kind::fade});
            break;
        }
        // A hit: the shield lights up and the damage rises.
        case Kind::web_hit:
        case Kind::stack_hit: {
            TacticalVolley v = volley_of(event, state);
            v.to = beam_ship(*whole(state), event.ship);
            for (TacticalBeamFrame& beams : plan_stack_hit(v, beam_art_.get())) {
                TacticalFrame f = frame_of(state, kTick);
                if (flying_ < 0) {
                    over_stored(f);  // 0xa94a9
                    if (turned_ == event.ship) {
                        in_turn(f, state);
                    }
                }
                std::ranges::copy(beams.effects, std::back_inserter(pending_));
                f.beams = std::move(beams);
                add(std::move(f));
            }
            break;
        }
        // The fighters' beams, with the stack drawn apart while they fire.
        case Kind::fighter_attack: {
            const sim::RecordTable& K = state.combat.stacks;
            const int m = event.target;
            std::shared_ptr<const TacticalScene>
                older;  // the lists are drawn on the page behind: seen one picture later
            if (std::exchange(answered_, false) && before_fire_ && !bars_) {
                older = before_fire_;
                auto now = std::make_shared<TacticalScene>(*before_fire_);
                now->state.combat.ships = state.combat.ships;  // without the weapons it has lost since
                bars_ = std::exchange(before_fire_, std::move(now));
            }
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
                if (older) {
                    f.panel = std::exchange(older, nullptr);
                    f.status = nullptr;
                }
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

// A ship breaks up: its explosion, the ship still under it for the first half; monsters have own pictures.
void TacticalPlayer::record_break_up(const sim::TacticalEvent& event, const sim::TacticalState& state) {
    const sim::RecordTable& S = state.combat.ships;
    const int owner = S.u8(event.ship, sf::original_owner);
    const int hull = S.u8(event.ship, sf::hull_class);
    const render::Point cell{event.x - state.view_x * kTacticalCell, event.y - state.view_y * kTacticalCell};
    sim::TacticalState after = state;
    after.combat.ships.w8(event.ship, sf::removed, kGone);
    const auto gone = whole(after);
    const sim::EmpireLayout& layout = sim::layout_of(state.combat.players);
    const bool monster = layout.from_monsters(owner);
    // The whole screen has been drawn just before, the panel as well.
    const auto shown = monster ? gone : without(state, event.ship);
    const auto earlier = before_fire_ ? before_fire_ : whole(state);
    before_fire_ = shown;
    bars_.reset();
    int count = kMonsterFrames;
    Op op;
    op.ship = event.ship;
    if (monster) {
        const MonsterBreakUp look = monster_break_up(layout.monster_kind(owner));
        op.kind = Op::Kind::monster;
        op.entry = look.entry + (hull == 2 ? 1 : 0);
        op.at = cell;
        if (layout.monster(owner)) {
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
    // One frame for every picture of the explosion.
    for (int k = 0; k < count; k = next_picture(k, state, 2)) {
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

// 0x33f60: the bombs of one weapon slot fly to the planet, then they go off and the damage rises. The whole screen is
// made once before; every picture is drawn over it.
void TacticalPlayer::record_bombs(const sim::TacticalEvent& event, const sim::TacticalState& state) {
    const render::Point ship{event.x - state.view_x * kTacticalCell, event.y - state.view_y * kTacticalCell};
    const render::Point planet{event.x2 - state.view_x * kTacticalCell, event.y2 - state.view_y * kTacticalCell};
    const bool people = event.roll == 1;
    // The panel is made anew before the bombs fall.
    if (made_) {
        auto now = std::make_shared<TacticalScene>(TacticalScene{setup_of(state), state});
        now->setup.as_made = true;
        made_ = std::move(now);
        lists_.reset();
        stored_.reset();
        shot_ = false;
    }
    // The lists of the panel are made on the page behind: the first picture still has those from before.
    auto panel = std::exchange(before_fire_, std::make_shared<TacticalScene>(TacticalScene{setup_of(state), state}));
    auto bars = std::exchange(bars_, nullptr);
    const auto still = whole(state);
    std::int32_t still_tick = tick_;
    auto below = still;
    const auto next = [&](const std::shared_ptr<const TacticalScene>& scene) {
        TacticalFrame f = frame_of(state, kTick);
        f.scene = scene;
        f.under = below;
        f.under_tick = still_tick;
        if (panel) {
            f.panel = std::exchange(panel, nullptr);
            f.status = std::exchange(bars, nullptr);
        }
        f.effects = std::exchange(pending_, {});
        return f;
    };
    // A transport (at_stack): first the line to the point near the planet where its load leaves.
    render::Point from = ship;
    if (event.at_stack) {
        const auto near = [&](render::Point p) {
            const int d = sim::Combat::grid_distance(p.x, p.y, planet.x, planet.y);
            return d * d <= 2 * event.centre2 * event.centre2 + kTransportReach * kTransportReach;
        };
        while (!near(from)) {
            std::tie(from.x, from.y) =
                sim::TacticalBattle::interpolate(from.x, from.y, ship.x, ship.y, planet.x, planet.y, kTransportStep);
        }
        const auto apart = without(state, event.ship);
        use_colours(kEffectTransport);
        pending_.push_back({.effect = Sound::blast_20});
        // All pictures of the line and the first one after it have the lists from before; the ship goes by the tick
        // after the map's, and the stored screen is one without the ship from now on (recording of 2026-12-24).
        const auto old_panel = panel;
        const auto old_bars = bars;
        below = apart;
        for (int k = 0; k < kTransportFrames; ++k) {
            TacticalFrame f = next(apart);
            panel = old_panel;
            bars = old_bars;
            f.ops_tick = f.tick + 1;
            f.ops = {
                {.kind = Op::Kind::line,
                 .at = ship,
                 .to = from,
                 .entry = kEffectTransport,
                 .frame = k % std::max(1, pictures(kEffectTransport)),
                 .glass = Op::kOpaque},
                {.kind = Op::Kind::ship,
                 .at = {state.combat.ships.u8(event.ship, sf::grid_x) * kTacticalCell - state.view_x * kTacticalCell,
                        state.combat.ships.u8(event.ship, sf::grid_y) * kTacticalCell - state.view_y * kTacticalCell},
                 .ship = event.ship}};
            frames_.push_back(std::move(f));
        }
        pending_.push_back({.effect = Sound::blast_20, .kind = audio::EffectOrder::Kind::fade});
        still_tick = tick_;
    }
    // The bombs fly to the planet.
    const int facing = sim::TacticalBattle::facing16(from.x, from.y, planet.x, planet.y) & (kFacings - 1);
    const int entry = kBombPictures + facing + (people ? kFacings : 0);
    const int step = fast(state) ? kFastBombStep : half_pace_ ? kHalfFastBombStep : kBombStep;
    int shown = 0;  // drawing the bombs moves their picture on
    for (render::Point p = from; p != planet; ++shown) {
        std::tie(p.x, p.y) = sim::TacticalBattle::interpolate(p.x, p.y, from.x, from.y, planet.x, planet.y, step);
        TacticalFrame f = next(still);
        f.ops.push_back({.kind = Op::Kind::picture,
                         .at = {p.x - kBombMiddle, p.y - kBombMiddle},
                         .entry = entry,
                         .frame = shown % std::max(1, pictures(entry))});
        frames_.push_back(std::move(f));
    }
    // They go off; the damage number rises.
    pending_.push_back({.effect = Sound::explosion_small});
    const int blast = pictures(kEffectBombHit);
    for (int k = 0; k < blast || (event.damage > 0 && k < kNumberFrames); ++k) {
        TacticalFrame f = next(still);
        if (k < blast) {
            f.ops.push_back({.kind = Op::Kind::picture,
                             .at = {planet.x - kBombHitMiddle, planet.y - kBombHitMiddle},
                             .entry = kEffectBombHit,
                             .frame = k});
        }
        if (event.damage > 0 && k < kNumberFrames) {
            TacticalBeamOp op;
            op.kind = TacticalBeamOp::Kind::number;
            op.at = {planet.x + kNumberAside + k - (people ? kPeopleAside : 0), planet.y - kNumberAside - k};
            op.value = event.damage;
            op.killed = people;
            op.frame = k;
            f.beams->ops.push_back(std::move(op));
        }
        frames_.push_back(std::move(f));
    }
    pending_.push_back({.effect = Sound::explosion_small, .kind = audio::EffectOrder::Kind::fade});
}

// A blast: its sounds and map once, each step of the growing sphere, then the numbers of what it harmed.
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
                // The cry of a leader; the original asks for none on board.
                if (event.roll == 1 && (!state.true_signs || S.i16(event.ship, sf::leader) >= 0)) {
                    pending_.push_back({.effect = Sound::volume_sample});
                }
            } else if (event.sphere == 4) {
                pending_.push_back({.effect = Sound::blast_25});
                pending_.push_back({.effect = Sound::blast_8});
            } else {
                pending_.push_back({.effect = Sound::blast_20});
            }
            {
                auto map = std::make_shared<TacticalScene>(*without(state, event.ship));
                map->below = blast_stored_;  // a blast of a ship the last one destroyed: that map is still stored
                map->below_tick = blast_stored_tick_;
                blast_scene_ = std::move(map);
            }
            blast_tick_ = tick_++;
            break;
        // One step: the ship that goes off shrinks and turns, the harmed ships shake under the sphere.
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
            f.under = blast_scene_->below;
            f.under_tick = blast_scene_->below_tick;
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
        // The damage numbers over every harmed ship, each for nine pictures.
        case Kind::blast_harm: {
            const auto under = std::exchange(blast_scene_, nullptr);
            blast_stored_ = under;
            blast_stored_tick_ = blast_tick_;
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

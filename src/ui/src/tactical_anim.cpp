// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
#include "openmoo2/ui/tactical_anim.hpp"

#include <algorithm>
#include <array>
#include <iterator>
#include <span>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/ui/access.hpp"
#include "openmoo2/ui/battle_tiles_view.hpp"
#include "openmoo2/ui/battle_windows.hpp"
#include "openmoo2/ui/box_zoom.hpp"
#include "openmoo2/ui/soft_effects.hpp"
#include "openmoo2/ui/tactical_boarding.hpp"
#include "openmoo2/ui/wide_tactical.hpp"

namespace openmoo2::ui {
namespace {

using Kind = sim::TacticalEvent::Kind;
namespace sf = sim::sf;
namespace mf = sim::mf;

constexpr int kNobody = 0xFF;  // a ship without a tractor target
constexpr int kFacing = 0x23;  // combat ship record byte
constexpr int kTurnWait = 1;   // a turning step or a beam's frame stays for one timer tick
// Shield pictures by hull class and by planet size.
constexpr std::array<int, 6> kShieldSize{0, 1, 1, 2, 3, 3};
constexpr std::array<int, 5> kPlanetShieldSize{4, 5, 6, 7, 7};

// The ship is towed or tows another one.
bool held(const sim::TacticalState& state, int ship) {
    const sim::RecordTable& S = state.combat.ships;
    if (S.u8(ship, sf::tractor_target) != kNobody) {
        return true;
    }
    for (int k = 0; k < state.combat.count; ++k) {
        if (S.u8(k, sf::tractor_target) == ship && S.u8(k, sf::removed) == 0) {
            return true;
        }
    }
    return false;
}

}  // namespace

// The scene of a flight or turn: the state without one ship, which keeps its old facing in the panel.
std::shared_ptr<const TacticalScene> TacticalPlayer::scene(const sim::TacticalState& state, int hidden,
                                                           int panel_facing) {
    auto s = std::make_shared<TacticalScene>();
    s->state = state;
    s->state.combat.ships.w8(hidden, kFacing, panel_facing);
    s->setup = setup_of(s->state);
    s->setup.hidden = hidden;
    s->setup.stacks_apart = hidden == state.current;  // those aimed at another ship are drawn twice (0x3c3aa)
    return s;
}

// A copy of the stacks when any of them flies at the ship, else null.
std::shared_ptr<const sim::RecordTable> TacticalPlayer::attackers(const sim::TacticalState& state, int ship) {
    const sim::RecordTable& K = state.combat.stacks;
    for (int m = 0; m < std::min(sim::kTacticalStacks, K.count()); ++m) {
        if (K.i16(m, mf::weapon) > 0 && K.i16(m, mf::target) == ship) {
            return std::make_shared<const sim::RecordTable>(K);
        }
    }
    return nullptr;
}

std::vector<audio::EffectOrder> TacticalPlayer::take_fades() {
    const auto next = std::ranges::find_if(
        pending_, [](const audio::EffectOrder& order) { return order.kind != audio::EffectOrder::Kind::fade; });
    std::vector<audio::EffectOrder> fades(pending_.begin(), next);
    pending_.erase(pending_.begin(), next);
    return fades;
}

int TacticalPlayer::open_boxes() const noexcept {
    return static_cast<int>(std::ranges::count_if(frames_, [](const TacticalFrame& f) { return f.modal; }));
}

void TacticalPlayer::keep_boxes(int count) {
    std::erase_if(frames_, [](const TacticalFrame& f) { return !f.modal; });
    while (open_boxes() > std::max(count, 0)) {
        frames_.pop_front();
    }
}

// Drops every queued frame and everything remembered about the running animation.
void TacticalPlayer::clear() {
    if (!frames_.empty()) {
        frames_.clear();
    }
    pending_.clear();
    background_.reset();
    stored_.reset();
    made_.reset();
    lists_.reset();
    shot_ = false;
    before_turn_.reset();
    before_fire_.reset();
    bars_.reset();
    blast_scene_.reset();
    blast_stored_.reset();
    turning_ = -1;
}

// The facing kept for one ship's portrait.
std::optional<int> TacticalPlayer::portrait_facing(int ship) const {
    return old_facing_ && old_facing_->ship == ship ? std::optional<int>{old_facing_->facing} : std::nullopt;
}

// The screen's set-up for a state, with that facing.
TacticalSetup TacticalPlayer::setup_of(const sim::TacticalState& state) const {
    TacticalSetup setup = make_setup_(state);
    setup.portrait_facing = portrait_facing(state.current);
    return setup;
}

// All ships and stacks once more over those of the stored screen (0x124d41, 0x2f4ee).
void TacticalPlayer::over_stored(TacticalFrame& frame) const {
    if (flying_ < 0 && stored_) {
        frame.under = stored_;
        frame.under_tick = stored_tick_;
    }
}

// The still picture of a flight becomes the stored screen (0x3ee0f, 0x124dec): the radar on it has a pulse from now on.
void TacticalPlayer::keep_pulse() {
    for (std::shared_ptr<const TacticalScene>* panel : {&made_, &lists_}) {
        if (*panel) {
            auto now = std::make_shared<TacticalScene>(**panel);
            now->setup.pulse_kept = still_tick_;
            now->radar = background_;
            *panel = std::move(now);
        }
    }
}

namespace {

// The middle of a ship's picture on the battlefield: at its cell, or at pixel `corner` while it is on its way. Slot 0
// is the planet, which is as large as its size class.
audio::EffectSpot middle_of(const sim::TacticalState& state, int ship, int planet_size,
                            std::optional<render::Point> corner = {}) {
    constexpr std::array<int, 5> kPlanet{30, 40, 60, 70, 80};
    const sim::RecordTable& S = state.combat.ships;
    const int hull = S.u8(ship, sf::hull_class);
    const int half = ship == 0   ? kPlanet.at(static_cast<std::size_t>(std::clamp(planet_size, 0, 4)))
                     : hull == 0 ? 10
                     : hull < 3  ? 20
                                 : 30;
    const render::Point at =
        corner.value_or(render::Point{S.u8(ship, sf::grid_x) * kTacticalCell, S.u8(ship, sf::grid_y) * kTacticalCell});
    return {at.x + half, at.y + half};
}

// Where a sound of the event comes from: of the ship (or stack) that acts, or of what it reaches. `earlier`: so many
// sounds of the same kind the event had before it (the beam of a device, then its work on the target).
std::optional<audio::EffectSpot> spot_of(const sim::TacticalEvent& e, const sim::TacticalState& state,
                                         audio::Effect effect, int earlier, int planet_size) {
    using audio::Effect;
    const audio::EffectSpot from{e.x + e.centre, e.y + e.centre};
    const audio::EffectSpot to{e.x2 + e.centre2, e.y2 + e.centre2};
    switch (e.kind) {
        case Kind::volley:
        case Kind::fighter_attack:
            return at_the_target(effect) ? to : from;
        case Kind::device: {
            const bool works = effect == Effect::device_3 || effect == Effect::device_68 || earlier > 0;
            return works ? to : from;
        }
        case Kind::bombs:
            return effect == Effect::explosion_small ? to : from;
        case Kind::stack_field:
        case Kind::stack_hit:
        case Kind::web_hit:
        case Kind::leave:
            return from;
        case Kind::flight_begin:
        case Kind::break_up:
        case Kind::blast:
        case Kind::teleport:
            return middle_of(state, e.ship, planet_size, render::Point{e.x, e.y});
        case Kind::launch:
        case Kind::cloak:
            return middle_of(state, e.ship, planet_size);
        default:
            return std::nullopt;  // the boxes of a raid and of a boarding
    }
}

// Nobody shall hear where a ship is that he cannot see.
bool tells_a_secret(const sim::TacticalEvent& e, const sim::TacticalState& state, int viewer) {
    if (e.kind == Kind::cloak) {
        return !e.visible;  // the picture shows the ship appear or fade away at that very place
    }
    const bool stack_acts =
        e.kind == Kind::fighter_attack;  // `ship` is what it attacks, and its number that of a stack
    return ((!stack_acts || !e.at_stack) && battle_ship_cloaked(state, e.ship, viewer)) ||
           (!stack_acts && !e.at_stack && battle_ship_cloaked(state, e.target, viewer));
}

}  // namespace

void TacticalPlayer::place_sounds(const sim::TacticalEvent& event, const sim::TacticalState& state, std::size_t known,
                                  std::size_t waiting) {
    std::vector<audio::EffectOrder*> fresh;
    std::size_t passed = 0;
    const auto look = [&](std::vector<audio::EffectOrder>& orders) {
        for (audio::EffectOrder& order : orders) {
            if (passed++ >= waiting && order.kind == audio::EffectOrder::Kind::play) {
                fresh.push_back(&order);
            }
        }
    };
    for (std::size_t k = known; k < frames_.size(); ++k) {
        look(frames_[k].effects);
    }
    look(pending_);
    if (fresh.empty()) {
        return;
    }
    const TacticalSetup setup = make_setup_(state);
    if (tells_a_secret(event, state, setup.viewer)) {  // first of all, also before a place that a beam has named itself
        for (audio::EffectOrder* const order : fresh) {
            order->spot.reset();
        }
        return;
    }
    for (std::size_t i = 0; i < fresh.size(); ++i) {
        if (fresh[i]->spot) {
            continue;  // a beam on its way back
        }
        const auto same = [&](const audio::EffectOrder* o) { return o->effect == fresh[i]->effect; };
        const auto earlier = std::ranges::count_if(std::span{fresh}.first(i), same);
        fresh[i]->spot = spot_of(event, state, fresh[i]->effect, static_cast<int>(earlier), setup.planet_size);
    }
}

// Takes one event of the battle and queues the frames that show it.
void TacticalPlayer::record(const sim::TacticalEvent& event, const sim::TacticalState& state) {
    const std::size_t known = frames_.size();
    const std::size_t waiting = pending_.size();
    // The first panel of a battle names the ship of its first turn; the next one for another ship ends that turn.
    if (event.kind == Kind::panel) {
        if (first_ship_ < 0 && state.round == 0) {
            first_ship_ = state.current;
        } else if (state.current != first_ship_) {
            first_over_ = true;
        }
    }
    record_event(event, state);
    place_sounds(event, state, known, waiting);
    // The colours of the last beams stay for every picture after them: the glass over a ship uses them, too.
    for (std::size_t k = known; k < frames_.size(); ++k) {
        frames_[k].first_turn = !first_over_ && first_ship_ >= 0 && opened_;
        opened_ = true;  // the battle's first picture is shown before the buttons are made
        if (!frames_[k].beams) {
            frames_[k].beams = TacticalBeamFrame{.colours = beam_colours_, .balls = beam_balls_};
        }
    }
    OPENMOO2_LOG_TRACE("ui", "animation: event {} of ship {} gave {} frames", static_cast<int>(event.kind), event.ship,
                       frames_.size() - known);
}

// Frames by event kind; SCAN-like events only update what the panel remembers.
void TacticalPlayer::record_event(const sim::TacticalEvent& event, const sim::TacticalState& state) {
    if (event.kind == Kind::panel) {
        panel_drawn();
    } else if (event.kind == Kind::turn_step && state.order_snap != 0 && event.ship == state.current && !old_facing_) {
        old_facing_ = {.ship = event.ship, .facing = event.from};
    }
    if (!on_) {
        return;
    }
    // A queued frame takes the sounds waiting for it.
    const auto add = [&](TacticalFrame frame) {
        frame.effects = std::exchange(pending_, {});
        frames_.push_back(std::move(frame));
    };
    switch (event.kind) {
        case Kind::view:
        case Kind::fire_begin:
        case Kind::volley:
        case Kind::stack_field:
        case Kind::stack_hit:
        case Kind::fighter_attack:
            break;  // what comes with the stacks that follow the ship while it turns
        default:
            turned_ = -1;
    }
    // While the computer plays a ship only the making of the whole screen changes the panel, not each shot or step.
    const auto kept = [&] { return !event.computer ? nullptr : lists_ ? lists_ : made_; };
    switch (event.kind) {
        // A flight starts: the still picture without the ship is made once.
        case Kind::flight_begin:
            flying_ = event.ship;
            turning_ = -1;
            x_ = event.x;
            y_ = event.y;
            held_ = held(state, event.ship);
            pending_.push_back({.effect = audio::Effect::engine_start});
            start_facing_ = state.combat.ships.u8(event.ship, kFacing);
            background_ = scene(state, event.ship, start_facing_);
            still_tick_ = tick_++;
            keep_pulse();
            break;
        // A turn: remember what the panel showed before it.
        case Kind::turn_begin:
            turning_ = event.ship;
            before_turn_ = scene(state, event.ship, state.combat.ships.u8(event.ship, kFacing));
            break;
        case Kind::turn_step: {
            if (!event.visible) {
                break;
            }
            const bool flying = flying_ == event.ship;
            const int x = flying ? x_ : state.combat.ships.u8(event.ship, sf::grid_x) * kTacticalCell;
            const int y = flying ? y_ : state.combat.ships.u8(event.ship, sf::grid_y) * kTacticalCell;
            // A whole picture without the ship, then the ship with the next picture of its engine.
            TacticalFrame f;
            auto now = std::make_shared<TacticalScene>(*scene(state, event.ship, flying ? start_facing_ : event.from));
            now->setup.hidden_at = render::Point{state.combat.ships.u8(event.ship, sf::grid_x) * kTacticalCell,
                                                 state.combat.ships.u8(event.ship, sf::grid_y) * kTacticalCell};
            now->setup.stacks_apart = false;  // only the still picture of a flight leaves them out (word 0x191904)
            now->setup.arcs_facing = event.facing;  // the lines of the shield arcs turn with the ship
            f.scene = std::move(now);
            f.tick = tick_++;
            if (flying) {  // the original draws over the still background with the ships of its tick
                f.under = background_;
                f.under_tick = still_tick_;
                f.panel = background_;
            } else if (turning_ == event.ship) {
                f.panel = before_turn_;
            } else {  // a ship without a drive at the start of a round: the panel is not made again
                f.panel = lists_ ? lists_ : made_;
            }
            if (kept()) {
                f.panel = kept();
            }
            over_stored(f);  // a turn on the spot (0x3f7c0)
            turned_ = flying ? -1 : event.ship;
            f.mover = {event.ship, x, y, event.facing, tick_};
            f.attackers = attackers(state, event.ship);
            f.wait = kTurnWait;
            add(std::move(f));
            break;
        }
        // One step of a flight, over the still picture (held ships need the whole picture again).
        case Kind::flight_step: {
            x_ = event.x;
            y_ = event.y;
            TacticalFrame f;
            if (!background_) {
                background_ = scene(state, event.ship, start_facing_);
                still_tick_ = tick_++;
            }
            f.scene = background_;
            f.tick = still_tick_;
            if (held_) {  // the beam and all ships are drawn again over the still picture
                auto now = std::make_shared<TacticalScene>(*scene(state, event.ship, start_facing_));
                now->setup.hidden_at = render::Point{x_, y_};
                now->setup.hidden_flies = true;
                f.scene = std::move(now);
                f.tick = tick_++;
                f.under = background_;
                f.under_tick = still_tick_;
            }
            f.panel = kept();
            f.mover = {event.ship, x_, y_, event.facing, tick_};
            f.attackers = attackers(state, event.ship);
            add(std::move(f));
            ++tick_;
            break;
        }
        // The flight is over: its still picture becomes the stored screen.
        case Kind::flight_end:
            flying_ = -1;
            if (made_) {
                stored_ = background_;
                stored_tick_ = still_tick_;
            }
            background_.reset();
            break;
        // Shots follow: keep the panel as it is before them.
        case Kind::fire_begin:
            // The panel is drawn before the shots and shows the weapons as they were until the volley is over; point
            // defence shoots with the panel (and its radar) from before the stacks have started.
            if (event.answer && flying_ < 0 && before_fire_) {
                answered_ = event.ship == state.current;
                break;
            }
            before_fire_ = kept() ? kept() : whole(state);
            bars_ = kept() ? made_ : nullptr;
            shot_ = shot_ || (event.computer && event.ship == state.current);
            break;
        case Kind::view: {
            blast_stored_.reset();
            before_fire_ = std::make_shared<TacticalScene>(TacticalScene{setup_of(state), state});
            bars_.reset();
            TacticalFrame f;
            f.scene = before_fire_;
            f.tick = tick_++;
            add(std::move(f));
            break;
        }
        case Kind::raid_begin:  // the panel stays as it is now while the ship breaks up
            before_fire_ = std::make_shared<TacticalScene>(TacticalScene{setup_of(state), state});
            break;
        // The box after a raid or boarding, with its sound.
        case Kind::raid:
        case Kind::boarding: {
            auto box = std::make_shared<TacticalBoardingBox>();
            box->report = event.boarding;
            if (event.kind == Kind::raid) {
                box->raid = event.raid;
            }
            const sim::RecordTable& S = state.combat.ships;
            for (int k = 0; k < sim::sf::owner && S.u8(event.target, k) != 0; ++k) {
                box->name += static_cast<char>(S.u8(event.target, k));
            }
            TacticalFrame f;
            if (event.kind == Kind::boarding && event.boarding.result == 1) {
                // The panel was not drawn again: on its radar the captured ship still has its old side's colours.
                sim::TacticalState before = state;
                before.combat.ships.w8(event.target, sim::sf::owner, event.boarding.side);
                f.panel = std::make_shared<TacticalScene>(TacticalScene{setup_of(before), before});
            }
            f.scene = std::make_shared<TacticalScene>(TacticalScene{setup_of(state), state});
            f.tick = tick_++;
            // The original's box of a fight without orders goes after three seconds; "Messages wait for you" keeps it.
            f.modal = access_look().messages_stay || (box->raid ? box->raid->wait : box->report.wait);
            f.wait = f.modal ? 0 : kBoardingBoxTicks;
            f.boarding = std::move(box);
            pending_.push_back({.effect = audio::Effect::boarding});
            add(std::move(f));
            break;
        }
        case Kind::control: {  // the message box of a ship that a monster has taken
            auto box = std::make_shared<TacticalBoardingBox>();
            box->control = true;
            const sim::RecordTable& S = state.combat.ships;
            for (int k = 0; k < sim::sf::owner && S.u8(event.target, k) != 0; ++k) {
                box->name += static_cast<char>(S.u8(event.target, k));
            }
            TacticalFrame f;
            f.scene = whole(state);
            f.panel = kept();
            f.tick = tick_++;
            f.modal = true;
            f.boarding = std::move(box);
            add(std::move(f));
            break;
        }
        // Volleys, stack moves, explosions and devices have their own recorders.
        case Kind::volley:
            record_volley(event, state);
            break;
        case Kind::stacks_begin:
        case Kind::launch:
        case Kind::stacks_step:
        case Kind::stack_field:
        case Kind::stack_hit:
        case Kind::web_hit:
        case Kind::fighter_attack:
            record_stacks(event, state);
            break;
        case Kind::break_up:
            record_break_up(event, state);
            break;
        case Kind::blast:
        case Kind::blast_step:
        case Kind::blast_harm:
            record_blast(event, state);
            break;
        case Kind::bombs:
            record_bombs(event, state);
            break;
        case Kind::device:
            record_device(event, state);
            break;
        case Kind::cloak:
            if (event.visible) {
                record_cloak(event, state);
            }
            break;
        case Kind::teleport:
            record_teleport(event, state);
            break;
        case Kind::leave:
            record_leave(event, state);
            break;
        // The whole screen is made anew: forget the stored pictures.
        case Kind::panel: {
            auto now = std::make_shared<TacticalScene>(TacticalScene{setup_of(state), state});
            now->setup.as_made = true;
            made_ = std::move(now);
            lists_.reset();
            stored_.reset();
            blast_stored_.reset();
            break;
        }
        // One plain picture; after the computer's shots the lists are renewed one picture later.
        case Kind::drawn: {
            TacticalFrame f;
            f.scene = whole(state);
            f.panel = lists_ ? lists_ : made_;
            f.status = lists_ ? made_ : nullptr;
            f.tick = tick_++;
            over_stored(f);
            add(std::move(f));
            if (shot_ && made_) {  // drawn on the page behind: the next picture shows it
                auto now = std::make_shared<TacticalScene>(*made_);
                now->state.combat.ships = state.combat.ships;
                now->state.side_auto = state.side_auto;  // with AUTO just switched on no line is lit or dark
                lists_ = std::move(now);
            }
            shot_ = false;
            break;
        }
    }
}

// What the beam plan needs to know about the ship in a slot, from the scene's ships.
TacticalBeamShip TacticalPlayer::beam_ship(const TacticalScene& scene, int slot) {
    TacticalBeamShip out;
    for (const TacticalShip& s : scene.setup.ships) {
        if (s.slot == slot) {
            out = {.size = kShieldSize.at(static_cast<std::size_t>(std::clamp(s.hull, 0, 5))),
                   .hull = s.hull,
                   .owner = s.owner < scene.setup.others_from ? std::min(s.owner, 7) : 8,
                   .colour = scene.setup.sides.contains(s.owner) ? scene.setup.sides.at(s.owner) : 0,
                   .picture = s.picture,
                   .facing = s.facing};
        }
    }
    if (slot == 0) {
        out.edge = out.size;
        out.size = kPlanetShieldSize.at(static_cast<std::size_t>(std::clamp(scene.setup.planet_size, 0, 4)));
    }
    return out;
}

// The explosions' pictures bring the counters that run on from battle to battle.
void TacticalPlayer::set_effect_art(std::shared_ptr<const TacticalEffectArt> art) {
    effect_art_ = std::move(art);
    if (effect_art_) {
        running_ = effect_art_->running;
    }
}

// The event with the view, the random state and the colours the earlier beams left.
TacticalVolley TacticalPlayer::volley_of(const sim::TacticalEvent& event, const sim::TacticalState& state) const {
    TacticalVolley v;
    v.event = event;
    v.seed = state.combat.rng.seed();
    v.view_x = state.view_x * kTacticalCell;
    v.view_y = state.view_y * kTacticalCell;
    v.colours = beam_colours_;
    v.balls = beam_balls_;
    v.field_pictures = running_->reflecting_field;
    return v;
}

// One frame for every picture of the planned volley.
void TacticalPlayer::record_volley(const sim::TacticalEvent& event, const sim::TacticalState& state) {
    std::shared_ptr<const TacticalScene> still = whole(state);
    int lost = 0;
    TacticalVolley v = volley_of(event, state);
    v.from = beam_ship(*still, event.ship);
    if (!event.at_stack) {
        v.to = beam_ship(*still, event.target);
    }
    // What a beam that was thrown back did to the ship is on its bars from the second picture on.
    const bool thrown_back =
        event.ship == state.current && std::ranges::any_of(event.shots, &sim::TacticalShot::reflected);
    for (TacticalBeamFrame& beams : plan_beams(v, beam_art_.get())) {
        if (event.at_stack && beams.units_lost > lost) {  // they are gone from the picture after the hit on (0xa8f5d)
            lost = beams.units_lost;
            auto fewer = std::make_shared<TacticalScene>(*still);
            sim::RecordTable& K = fewer->state.combat.stacks;
            const int left = state.combat.stacks.i16(event.target, sim::mf::count) - lost;
            K.w16(event.target, sim::mf::count, std::max(left, 0));
            if (left <= 0) {
                K.w16(event.target, sim::mf::weapon, 0);
            }
            still = std::move(fewer);
        }
        TacticalFrame f;
        f.scene = still;
        const bool stored = flying_ < 0 && stored_;
        over_stored(f);  // each picture of the volley starts with the stored screen (0xa833a, 0xa8957)
        if (beams.unseen > 0 && stored) {
            tick_ += beams.unseen;
        } else if (beams.unseen > 0) {  // it is still there below the next one
            f.under = still;
            f.under_tick = tick_;
            tick_ += beams.unseen;
        }
        f.tick = tick_++;
        f.panel = before_fire_;
        f.status = bars_;
        if (thrown_back) {
            bars_ = still;
        }
        f.wait = kTurnWait;
        f.effects = std::exchange(pending_, {});
        std::ranges::copy(beams.effects, std::back_inserter(f.effects));
        beam_colours_ = beams.colours;
        beam_balls_ = beams.balls;
        running_->reflecting_field = beams.field_pictures;
        f.beams = std::move(beams);
        frames_.push_back(std::move(f));
    }
}

// Whether the panel has its tabs and a lit AUTO button in this picture.
TacticalAutoLook tactical_auto_look(const sim::TacticalState& now, const sim::TacticalState& known, bool as_made,
                                    int shown, int viewer) {
    const bool on = (as_made ? now : known).side_auto == 1;
    const bool computer = shown >= 0 && shown < known.combat.count && tactical_computer_plays(known, shown);
    if (on || (!as_made && !computer)) {
        return {.tabs = true, .pressed = on};
    }
    const bool attacks = viewer == (known.combat.attacker_player & 0xFFFF);
    return {.tabs = false, .pressed = (attacks ? known.auto_attacker : known.auto_defender) != 0};
}

namespace {
// The set-up of a recorded moment for the canvas of now: the window may have changed its size since.
TacticalSetup setup_now(const TacticalFrameArt& art, const TacticalScene& scene) {
    TacticalSetup setup = scene.setup;
    if (art.canvas.w > 0) {
        TacticalCamera::fit(setup, scene.state, art.canvas);
    }
    return setup;
}
}  // namespace

// Map, stacks and panel of one state; in_panel and status keep the panel as it was.
void draw_tactical_state(Surface& surface, const TacticalFrameArt& art, const TacticalSetup& setup,
                         const sim::TacticalState& state, int shown, const sim::TacticalBattle* battle,
                         TacticalTarget target, const TacticalScene* in_panel, const TacticalScene* status) {
    draw_tactical(surface, *art.map, setup);
    if (art.panel == nullptr || art.combat == nullptr) {
        return;
    }
    surface.set_clip(tactical_map_clip(surface));
    draw_tactical_stacks(surface, *art.panel, state, *art.combat, setup.tick, setup.stacks_apart ? setup.hidden : -1,
                         art.clock, render::Point{setup.view_x, setup.view_y});
    surface.clear_clip();
    // The panel may still show older facings and damage than the map.
    const sim::TacticalState& known = in_panel != nullptr ? in_panel->state : state;
    const sim::TacticalState& in_portrait = status != nullptr ? status->state : known;
    std::optional<std::int32_t> facing = (in_panel != nullptr ? in_panel->setup : setup).portrait_facing;
    if (!facing && in_panel != nullptr && shown >= 0 && shown < in_portrait.combat.count) {
        facing = in_portrait.combat.ships.u8(shown, kFacing);  // as the panel was last made, not as the ship is now
    }
    std::optional<sim::TacticalState> before{};  // the outlines of the shield follow the facing, too
    if (facing && shown >= 0 && shown < known.combat.count) {
        before = in_portrait;
        before->combat.ships.w8(shown, kFacing, *facing);
    }
    TacticalPanel panel = tactical_panel(known, battle, *art.combat, art.design, art.panel->texts, shown, art.specials,
                                         target.look_only ? TacticalTarget{} : target);
    panel.tab_specials = art.tab.value_or(art.specials);
    panel.shorten_names = art.shorten_names;
    if (status != nullptr) {
        panel.left = tactical_panel_ship(status->state, shown, art.design, art.combat);
    }
    const TacticalAutoLook look =
        tactical_auto_look(state, known, in_panel != nullptr && in_panel->setup.as_made, shown, setup.viewer);
    // The original's buttons are made before a battle's first ship is named, and again with the next ship: through the
    // first turn they stand there also for the computer, unless the AUTO of the viewer's side is on (0x465D0, #1781).
    const bool attacks = setup.viewer == (known.combat.attacker_player & 0xFFFF);
    const auto by_hand = [attacks](const sim::TacticalState& s) {
        return (attacks ? s.auto_attacker : s.auto_defender) == 0;
    };
    const bool computer = shown >= 0 && shown < known.combat.count && tactical_computer_plays(known, shown);
    panel.tabs = look.tabs || (art.first_turn && computer && by_hand(known) && by_hand(state));
    panel.pressed[static_cast<std::size_t>(TacticalButton::auto_play)] = look.pressed;
    const TacticalSetup framed = in_panel != nullptr ? setup_now(art, *in_panel) : setup;
    // A view larger than the field shows all of its columns or rows.
    panel.view = render::Point{std::max(framed.view_x, 0), std::max(framed.view_y, 0)};
    panel.view_cells = {
        std::min(surface.width() / kTacticalCell, sim::kTacticalGridW),
        std::min(
            kTacticalViewRows + ((art.canvas.h > 0 ? art.canvas.h : surface.height()) - kScreenSize.h) / kTacticalCell,
            sim::kTacticalGridH)};
    panel.viewer = setup.viewer;
    if (art.hide_cloaked) {
        hide_battle_turn(panel, known, shown, setup.viewer, art.windows.language);
    }
    // The computer's turn with a ship of a human player: the word that also stands for the missile warning is 2.
    const bool all = state.step_word == 2 && tactical_human_ship(state);
    const TacticalRadarNow radar_now{
        .state = in_panel != nullptr || all ? &state : nullptr,
        .all = all,
        .still = in_panel != nullptr && in_panel->radar ? &in_panel->radar->state : nullptr,
        .pulse_kept = in_panel != nullptr ? in_panel->setup.pulse_kept : std::nullopt};
    const TacticalPortrait portrait = [&](int ship) -> std::shared_ptr<const render::Sprite> {
        return tactical_portrait(*art.map, setup, ship, ship == shown ? facing : std::nullopt);
    };
    const sim::TacticalState& of_portrait = before ? *before : in_portrait;
    const auto draw_panel = [&](Surface& on, const TacticalPanel& of) {
        draw_tactical_panel(on, *art.panel, of, of_portrait, *art.combat, setup.tick, portrait, radar_now);
    };
    if (art.windows.plan == nullptr) {
        draw_on_tactical_panel(surface, [&](Surface& on) { draw_panel(on, panel); });
        return;
    }
    // Remake, wide canvas: the panel in tiles (#1015). Of the original's only the buttons and the radar are drawn: a
    // wide name would reach the plain columns the metal is made of.
    TacticalPanel middle = panel;
    middle.left = {};
    middle.instead.clear();
    middle.tabs = false;
    draw_between_tiles(surface, *art.windows.plan, [&](Surface& on) {
        draw_tactical_panel_frame(on, *art.map);
        draw_panel(on, middle);
    });
    draw_battle_tiles(surface,
                      {.plan = *art.windows.plan,
                       .tabs = *art.windows.tabs,
                       .map = *art.map,
                       .art = *art.panel,
                       .panel = panel,
                       .state = known,
                       .in_portrait = of_portrait,
                       .rules = *art.combat,
                       .design = art.design,
                       .battle = art.windows.battle,
                       .shown = shown,
                       .target = target,
                       .viewer = setup.viewer,
                       .language = art.windows.language,
                       .first_waiting = art.windows.first_waiting,
                       .first_special = art.windows.first_special,
                       .tick = setup.tick},
                      portrait);
}

namespace {
// The stored screen: a map, or a blast's map drawn over the one of the blast before it.
void draw_under(Surface& surface, const TacticalFrameArt& art, const TacticalScene& scene, std::int32_t tick) {
    TacticalSetup setup = setup_now(art, scene);
    if (scene.below) {
        draw_under(surface, art, *scene.below, scene.below_tick);
        setup.over_picture = true;
    }
    setup.tick = tick;
    draw_tactical_state(surface, art, setup, scene.state, scene.state.current, nullptr, {});
}
}  // namespace

// One queued frame: stored screen below, state, ship apart, effects, beams and the boarding box.
void draw_tactical_frame(Surface& surface, const TacticalFrameArt& given, const TacticalFrame& frame) {
    TacticalFrameArt art = given;
    art.first_turn = frame.first_turn;
    const TacticalScene& scene = *frame.scene;
    TacticalSetup setup = setup_now(art, scene);
    if (frame.under) {
        draw_under(surface, art, *frame.under, frame.under_tick);
        setup.over_picture = true;
    }
    setup.tick = frame.tick;
    setup.below = frame.below;
    if (frame.beams) {
        setup.later_colours = frame.beams->colours;
    }
    draw_tactical_state(surface, art, setup, scene.state, scene.state.current, nullptr, {}, frame.panel.get(),
                        frame.status.get());
    if (frame.list_empty && art.windows.plan != nullptr) {
        clear_battle_weapons(surface, *art.windows.plan, *art.windows.tabs);
    } else if (frame.list_empty) {
        draw_on_tactical_panel(surface, [](Surface& on) {
            for (std::int32_t y = kTacticalList.y1; y <= kTacticalList.y2; ++y) {
                for (std::int32_t x = kTacticalList.x1; x <= kTacticalList.x2; ++x) {
                    on.pixels().put({x, y}, 0);
                }
            }
        });
    }
    surface.set_clip(tactical_map_clip(surface));
    if (frame.mover.slot >= 0) {
        draw_tactical_mover(surface, *art.map, setup, frame.mover);
        if (frame.attackers && art.panel != nullptr && art.combat != nullptr) {
            draw_tactical_attackers(surface, *art.panel, scene.state, *frame.attackers, *art.combat, frame.mover.tick,
                                    frame.mover.slot, art.clock, render::Point{setup.view_x, setup.view_y});
        }
    }
    draw_tactical_effects(surface, *art.map, setup, frame.ops_tick, frame.ops);
    if (frame.fighter >= 0 && frame.fighters && art.panel != nullptr) {  // after the map, which counts the tick up
        draw_tactical_fighters(surface, *art.panel, scene.state, *frame.fighters, frame.tick + 1, frame.fighter,
                               render::Point{setup.view_x, setup.view_y});
    }
    if (frame.beams) {
        draw_beam_frame(surface, *art.map, art.panel, setup, *frame.beams);
    } else if (soft_effects()) {
        draw_soft_shields(surface, *art.map, setup, false);
        draw_soft_webs(surface, *art.map, setup, true);
    }
    surface.clear_clip();
    if (!given.box_apart) {
        draw_tactical_frame_box(surface, given, frame);
    }
}

// The boarding box of a frame, over everything else.
void draw_tactical_frame_box(Surface& surface, const TacticalFrameArt& art, const TacticalFrame& frame) {
    if (frame.boarding && art.panel != nullptr) {
        const auto box = [&](Surface& on) { draw_tactical_boarding(on, *art.panel, *frame.boarding); };
        draw_over(surface, art.boxes, [&](Surface& on) {
            if (access_look().large_boxes) {  // any click closes it, wherever it is
                static_cast<void>(draw_zoomed_box(on, box));
            } else {
                box(on);
            }
        });
    }
}

}  // namespace openmoo2::ui

// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tactical battle: the ship actions of the played game (docs/re/tactical-ai.md sections 9, 10): the view and its
// snap, the fire loop, destruction and explosions, flight with point defence, turning, turn start, boarding, repairs,
// self-destruct and retreat. The model is original/tools/tactical_play.py and the routines of combat.py it uses.
#include <algorithm>
#include <cstdlib>
#include <tuple>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/ground.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/sim/tactical_fighters.hpp"

namespace openmoo2::sim {

namespace {
constexpr int kSlot = 11;
// Byte offset of a field of weapon slot k in a ship record (8 slots of 11 bytes).
int slot_off(int k, int field) {
    return sf::weapon_base + kSlot * s16(k) + field;
}
constexpr int kFacing = 0x23, kSpecialSlotOk = 0xB8, kShipIndex = 0x1E, kSpTransporter = 0x23;
constexpr SpecialOwner kControlSide = SpecialOwner::monster_2;  // takes over ships without marines
constexpr int kSpRepair = 3, kSpFastMissiles = 12, kSpBeamRecharge = 16;
}  // namespace

// 0..5 from the officer's experience; 5 only for an empire with the trait byte +0x8BD.
int TacticalBattle::officer_level(int officer) const {
    const int lid = s16(officer);
    bool famous = false;
    if (lid != t_.no_famous_leader) {
        const int owner = s_.combat.leaders.i8(lid, lf::owner);
        famous = s_.combat.players.u8(owner, 0x8BD) != 0;
    }
    const int e = s_.combat.leaders.i16(lid, 0x24);
    int level = 4;
    for (int k = 0; k < 4; ++k) {
        if (e < t_.officer_level[static_cast<std::size_t>(k + 1)]) {
            level = k;
            break;
        }
    }
    if (level == 4 && e >= t_.officer_level[5] && famous) {
        level = 5;
    }
    return level;
}

// ---- the view (0x3d259, 0x339a7, 0x33b19, 0x49d09) -----------------------------------------------------------------
// The visibility tests of the 32 x 18 cell view: a cell; then a whole ship (planet and big hulls cover more cells);
// then any part of it.
int TacticalBattle::on_screen(int x, int y) const {
    x = s16(x);
    y = s16(y);
    return s_.view_x <= x && x < s_.view_x + 0x20 && s_.view_y <= y && y < s_.view_y + 0x12 ? 1 : 0;
}

int TacticalBattle::completely_on_screen(int i) const {
    i = s16(i);
    const int x = ships().u8(i, sf::grid_x);
    const int y = ships().u8(i, sf::grid_y);
    int v = on_screen(x, y);
    if (v == 0) {
        return 0;
    }
    if (i == 0) {
        const int size =
            layout_of(s_.combat.players).is(SpecialOwner::invaders, s_.combat.defender_player) ? 2 : planet_size();
        if (size <= 4) {
            static constexpr std::array<int, 5> kFar = {2, 3, 5, 6, 7};
            const int d = kFar[static_cast<std::size_t>(size)];
            v &= on_screen(x + d, y + d);
        }
    }
    const int hull = ships().u8(i, sf::hull_class);
    if (hull >= 1 && hull <= 2) {
        v &= on_screen(x + 1, y + 1);
    } else if (hull >= 3 && hull <= 5) {
        v = on_screen(x + 2, y + 2);
    }
    return v;
}

int TacticalBattle::partly_on_screen(int i) const {
    i = s16(i);
    const int x = ships().u8(i, sf::grid_x);
    const int y = ships().u8(i, sf::grid_y);
    const int v = on_screen(x, y);
    int d = 0;
    if (i == 0) {
        const int size =
            layout_of(s_.combat.players).is(SpecialOwner::invaders, s_.combat.defender_player) ? 2 : planet_size();
        if (size > 4) {
            return v;
        }
        static constexpr std::array<int, 5> kFar = {2, 3, 5, 6, 7};
        d = kFar[static_cast<std::size_t>(size)];
    } else {
        const int hull = ships().u8(i, sf::hull_class);
        if (hull >= 1 && hull <= 2) {
            d = 1;
        } else if (hull >= 3 && hull <= 5) {
            d = 2;
        } else {
            return v;
        }
    }
    return v | on_screen(x + d, y + d);
}

// Centres the view on cell (x, y) and moves the six screen layers with it.
void TacticalBattle::snap_view(int x, int y) {
    const int nx = std::min(std::max(s16(x - 0x10), 0), 0x31);
    const int ny = std::min(std::max(s16(y - 9), 0), 0x32);
    const int dx = s16(s_.view_x - nx);
    const int dy = s16(s_.view_y - ny);
    const std::array<std::pair<int, int>, 6> moves = {{{dx * 0xA0, 0x280},
                                                       {dy * 0xA0, 0x1E0},
                                                       {dx * 0x50, 0x280},
                                                       {dy * 0x50, 0x1E0},
                                                       {dx * 0x14, 0x280},
                                                       {dy * 0x14, 0x1E0}}};
    for (std::size_t k = 0; k < moves.size(); ++k) {
        int v = s16(s_.layer[k] - moves[k].first);
        while (v < 0) {
            v = s16(v + moves[k].second);
        }
        s_.layer[k] = v % moves[k].second;
    }
    s_.view_x = nx;
    s_.view_y = ny;
    if (!options_.screen_independent_rules) {
        screen_rebuild();               // Q9: the snap fills the move grid again for the current ship
    } else if (s_.fast_forward == 0) {  // the screen is made again all the same: what was stored shows the old view
        tell({.kind = TacticalEvent::Kind::panel, .ship = s_.current});
    }
}

// The calls below only tell the listener (the screen) what happened; none of them changes the battle.
void TacticalBattle::tell_drawn() const {
    if (effects_on()) {
        tell({.kind = TacticalEvent::Kind::drawn, .ship = s_.current});
    }
}

void TacticalBattle::screen_rebuild_shown() {
    screen_rebuild();
    if (computer_plays_) {  // else the next picture of the waiting screen shows it
        tell_drawn();
    }
}

void TacticalBattle::tell_redrawn(int i) const {
    if (effects_on()) {
        tell({.kind = TacticalEvent::Kind::view, .ship = i});
    }
}

void TacticalBattle::tell_energy(int a, int t, const ShipDamageResult& done) const {
    const RecordTable& S = s_.combat.ships;
    // The original swaps the two marks of the hit here: the shield lights up when the energy went through to the hull.
    tell({.kind = TacticalEvent::Kind::volley,
          .ship = a,
          .target = t,
          .x = S.u8(a, sf::grid_x) * 20,
          .y = S.u8(a, sf::grid_y) * 20,
          .x2 = S.u8(t, sf::grid_x) * 20,
          .y2 = S.u8(t, sf::grid_y) * 20,
          .centre = center_offsets(a).first,
          .centre2 = center_offsets(t).first,
          .bearing = bearing(a, t),
          .shots = {{.weapon = kShotStoredEnergy,
                     .count = 1,
                     .damage = done.damage,
                     .absorbed = done.absorbed,
                     .shield_hit = (done.flags & 2) != 0,
                     .hull_hit = (done.flags & 1) != 0}}});
}

// 0xacb4a. The original does not ask for the effects switch when a ship cloaks at the end of a turn.
void TacticalBattle::tell_cloak(int i, int change, int target) const {
    if (listener_ && s_.fast_forward == 0) {
        tell({.kind = TacticalEvent::Kind::cloak,
              .ship = i,
              .target = target,
              .visible = partly_on_screen(i) != 0,
              .roll = change});
    }
}

void TacticalBattle::tell_device(const DeviceUse& use) const {
    const RecordTable& S = s_.combat.ships;
    if (!use.done) {
        tell({.kind = TacticalEvent::Kind::device,
              .ship = use.ship,
              .target = use.target,
              .x = S.u8(use.ship, sf::grid_x) * 20,
              .y = S.u8(use.ship, sf::grid_y) * 20,
              .x2 = S.u8(use.target, sf::grid_x) * 20,
              .y2 = S.u8(use.target, sf::grid_y) * 20,
              .centre = center_offsets(use.ship).first,
              .centre2 = center_offsets(use.target).first,
              .weapon = use.weapon,
              .roll = use.spin});
    } else if (use.weapon == kWeaponSlowing) {
        tell_redrawn(use.ship);
    } else {
        tell({.kind = TacticalEvent::Kind::blast_harm,
              .ship = use.ship,
              .harm = {{use.target, use.damage, use.absorbed}}});
    }
}

// ---- the fire loop (0x38b5e with the effects on, 0x3b332) ----------------------------------------------------------
// The slot of a special is the number of the ones the ship has before it.
bool TacticalBattle::energy_would_go(int ship, int target) const {
    if (ship < 0 || ship >= count() || target < 0 || target >= count()) {
        return false;
    }
    int slot = 0;
    for (int b = 0; b < sp::energy_store; ++b) {
        slot += (ships().u8(ship, sf::specials + (b >> 3)) >> (b & 7)) & 1;
    }
    return s16(range_to_ship(ship, target)) < 8 && ships().i16(ship, sf::absorbed_energy) > 0 &&
           ships().u8(ship, kSpecialSlotOk + slot) == 1;
}

// Special weapons that go off before the guns: the energy store gives back what it absorbed (range under 8).
void TacticalBattle::pre_weapon_specials(int i, int t, int flag) {
    if (s16(flag) != 0) {  // at a stack the range is taken but nothing discharges
        return;
    }
    if (energy_would_go(i, t)) {
        c_.energy_discharge(i, t);
    }
}

// Fires every slot of ship i that is on, bears and reaches, at ship t (flag 0) or missile / fighter stack t (flag 1).
// (dx, dy) and (x, y) are the firer's and the target's pixels. 1 = the last weapon tried did something.
int TacticalBattle::fire_ship(int i, int dx, int dy, int t, int x, int y, int flag) {
    RecordTable& S = ships();
    i = s16(i);
    t = s16(t);
    flag = s16(flag);
    const bool screen = effects_on();
    const bool fx = rules_effects();
    const bool blasts = options_.screen_independent_rules || s_.effects == 1;  // in the super-fast mode, too
    int arc = flag != 0 ? arc_of_bearing(bearing_xy(i, stacks().i16(t, mf::x), stacks().i16(t, mf::y)))
                        : arc_of_bearing(bearing(i, t));
    if (arc_mask_effects() == 0) {
        arc = 0xF;  // Q9: with the effects off every slot fires in every direction
    }
    int acted = 0;
    int done = 0;
    // The beam animation (0xa8197), not the fire loop, takes the units hit off the stack, all slots together; so with
    // the effects off a beam leaves the stack as it is (Q17).
    std::array<int, 8> beam_kills{};  // not an empire's: per weapon slot
    const auto apply_beam_kills = [&] {
        for (int& kills : beam_kills) {
            if (kills > 0) {
                stacks().w16(t, mf::count, stacks().i16(t, mf::count) - kills);
                if (stacks().i16(t, mf::count) <= 0) {
                    kill_missile(t);
                }
            }
            kills = 0;
        }
    };
    std::vector<TacticalShot> shots;  // of the volley that is shown next
    const auto tell_volley = [&] {
        if (!shots.empty()) {
            tell({.kind = TacticalEvent::Kind::volley,
                  .ship = i,
                  .target = t,
                  .at_stack = flag != 0,
                  .x = s16(dx),
                  .y = s16(dy),
                  .x2 = s16(x),
                  .y2 = s16(y),
                  .centre = center_offsets(i).first,
                  .centre2 = flag != 0 ? 0 : center_offsets(t).first,
                  .bearing = flag != 0 ? bearing_xy(i, x, y) : bearing(i, t),
                  .shots = std::exchange(shots, {})});
        }
    };
    tell(
        {.kind = TacticalEvent::Kind::fire_begin, .ship = i, .target = t, .at_stack = flag != 0, .answer = defending_});
    OPENMOO2_LOG_TRACE("sim", "fire: ship {} at {} {} ({},{} -> {},{}), arcs {:#x}", i, flag != 0 ? "stack" : "ship", t,
                       dx, dy, x, y, arc);
    pre_weapon_specials(i, t, flag);
    bool ok = false;
    if (flag == 1 || !c_.in_stasis(t)) {
        ok = (flag != 0 && stacks().i16(t, mf::count) > 0) || (flag == 0 && c_.is_dead(t) == 0);
    }
    if (ok) {
        int k = 0;
        // Slot by slot, until the target is dead or the firer is.
        while (k < 8 && done == 0 && c_.is_dead(i) == 0 && !stopped()) {
            int total = 0;
            const int wid = S.i16(i, slot_off(k, sf::w_id));
            if (wid != 0) {
                const int kind = w_kind(wid);
                acted = 0;
                const int ammo = S.i16(i, slot_off(k, sf::w_ammo));
                const int mods = S.u16(i, slot_off(k, sf::w_mods));
                if (S.u8(i, slot_off(k, sf::w_state)) == 1 && (S.u8(i, slot_off(k, sf::w_arc)) & arc) != 0 &&
                    ((kind != 2 && ammo != 0) || (kind == 2 && ammo == 0)) && weapon_in_range(k, i, t, flag, 0) != 0 &&
                    target_legal(wid, mods, t, flag) != 0) {
                    if (S.u8(i, slot_off(k, sf::w_shots)) == 0 && S.u8(i, slot_off(k, sf::w_fired)) == 1) {
                        S.w8(i, slot_off(k, sf::w_fired), 0);
                        S.w8(i, slot_off(k, sf::w_shots), S.u8(i, slot_off(k, sf::w_count)));
                    }
                    if (const int cloak = S.u8(i, sf::cloak_state); screen && (cloak == 1 || cloak == 4)) {
                        tell_cloak(i, cloak == 1 ? 2 : 5, t);
                    }
                    if (S.u8(i, sf::cloak_state) == 1) {
                        S.w8(i, sf::cloak_state, 2);
                    } else if (S.u8(i, sf::cloak_state) == 4) {
                        S.w8(i, sf::cloak_state, 6);
                    }
                    if (screen && kind == 0) {
                        if (flag != 0) {
                            if (on_screen(s16(x) / 20, s16(y) / 20) == 0) {
                                snap_view(s16(x) / 20, s16(y) / 20);
                                tell({.kind = TacticalEvent::Kind::view, .ship = i, .target = t, .at_stack = true});
                            }
                        } else if (completely_on_screen(t) == 0) {
                            snap_view(S.u8(t, sf::grid_x), S.u8(t, sf::grid_y));
                            tell({.kind = TacticalEvent::Kind::view, .ship = i, .target = t});
                            // Firing lifts the cloak for this turn.
                        }
                    }
                    if (kind != 0) {
                        tell_volley();
                        apply_beam_kills();  // the beams fired so far are shown first
                        if (options_.fighters_own_target && flag != 0 && stacks().i16(t, mf::weapon) == 0) {
                            // 1.31 lets the fighters start all the same; they get the free record of their target and
                            // aim at themselves.
                            OPENMOO2_LOG_DEBUG("sim", "fire: ship {}: stack {} is shot down, slot {} keeps its shots",
                                               i, t, k);
                            acted = 1;
                            break;
                        }
                    }
                    int more = 1;
                    TacticalShot shot{.weapon = wid, .mods = mods};
                    TacticalShot thrown_back{.weapon = wid, .mods = mods, .reflected = true};
                    while (done == 0 && S.u8(i, slot_off(k, sf::w_shots)) != 0 && more == 1 && !stopped()) {
                        if (c_.is_dead(i) != 0) {
                            break;
                        }
                        if (kind == 0) {
                            const BeamResult b = c_.beam_fire(i, t, wid, mods, flag);
                            if (s16(b.reflected) > 0) {
                                const int fac = Combat::facing_shield(bearing(i, t));  // of the firer
                                const ShipDamageResult back =
                                    c_.ship_damage(i, b.reflected, fac, 0, w_flags(wid), 0, 0, 0);
                                thrown_back.damage += back.damage;
                                thrown_back.absorbed += back.absorbed;
                                ++thrown_back.count;
                            }
                            ++shot.count;
                            shot.damage += b.total;
                            shot.absorbed += b.shield;
                            // One pass per shot (beams) or one for the whole slot (missiles, bombs, specials).
                            shot.shield_hit = shot.shield_hit || (b.flags & 1) != 0;
                            shot.hull_hit = shot.hull_hit || (b.flags & 2) != 0;
                            total = s16(total + b.total);
                            S.w8(i, slot_off(k, sf::w_shots), S.u8(i, slot_off(k, sf::w_shots)) - 1);
                        } else if (kind == 1 || kind == 2 || kind == 4) {
                            launch_missile(i, t, k, flag);
                            S.w16(i, slot_off(k, sf::w_ammo),
                                  kind == 2 ? r_.weapon(wid).reload : S.i16(i, slot_off(k, sf::w_ammo)) - 1);
                            S.w8(i, slot_off(k, sf::w_shots), 0);
                        } else if (kind == 3) {
                            total = s16(planet_salvo(i, k));
                            S.w8(i, slot_off(k, sf::w_shots), 0);
                            S.w16(i, slot_off(k, sf::w_ammo), S.i16(i, slot_off(k, sf::w_ammo)) - 1);
                        } else if (kind == 5) {
                            if (blasts && (wid == 0xD || wid == 0x24 || wid == 0x2C)) {
                                sphere_fx(i, dx, dy,
                                          wid == 0x2C   ? 0
                                          : wid == 0x24 ? 1
                                                        : 2,
                                          S.u8(i, slot_off(k, sf::w_shots)));
                            }
                            if (wid == 0x26 && flag == 0 && screen && completely_on_screen(t) == 0) {
                                snap_view(S.u8(t, sf::grid_x), S.u8(t, sf::grid_y));  // 0xad98a with the effects on
                            }
                            // 2: fewer frames at the faster flight, which turn the target of weapon 0x22 less (Q9)
                            const int frames = fast_steps() ? 2 : 1;
                            const int before = S.u8(i, slot_off(k, sf::w_shots));
                            c_.special_weapon(i, dx, dy, t, k, flag, fx ? frames : 0);
                            if (wid == kWeaponFreeze ||
                                (r_.fixes.one_shot_each && (wid == kWeaponVortex || wid == 0x26) &&
                                 S.u8(i, slot_off(k, sf::w_shots)) != before)) {
                                more = 0;
                            } else if (S.u8(i, slot_off(k, sf::w_shots)) == before) {
                                // The weapon did nothing and kept its shots: the original tries again for ever (L11).
                                OPENMOO2_LOG_WARN("sim",
                                                  "ship {} slot {}: weapon {} cannot hit {} {}, its {} shots are lost: "
                                                  "the original would not end here",
                                                  i, k, wid, flag != 0 ? "stack" : "ship", t, before);
                                S.w8(i, slot_off(k, sf::w_shots), 0);
                            }
                        }
                        acted = 1;
                        s_.fired = 1;
                        if (S.u8(i, slot_off(k, sf::w_fired)) == 2) {
                            S.w8(i, slot_off(k, sf::w_fired), 0);
                        }
                        if (flag != 0) {
                            if (s16(stacks().i16(t, mf::count) - total) <= 0 || stacks().i16(t, mf::weapon) == 0) {
                                done = 1;
                            }
                        } else {
                            done = c_.is_dead(t) & 0xFF;
                        }
                    }
                    if (S.u8(i, sf::cloak_state) == 3) {
                        S.w8(i, sf::cloak_state, 2);
                    }
                    if (S.u8(i, sf::cloak_state) == 7) {
                        S.w8(i, sf::cloak_state, 6);
                    }
                    if (screen && kind == 3 && acted == 1) {
                        if (completely_on_screen(i) == 0) {
                            snap_view(S.u8(i, sf::grid_x), S.u8(i, sf::grid_y));
                        }
                        tell({.kind = TacticalEvent::Kind::bombs,
                              .ship = i,
                              .target = t,
                              .at_stack = c_.has_special(i, 0x23) != 0,
                              .x = S.u8(i, sf::grid_x) * 20 + center_offsets(i).first,
                              // What the screen is told about this slot's beams; the reflected part comes back as a
                              // volley of its own.
                              .y = S.u8(i, sf::grid_y) * 20 + center_offsets(i).second,
                              .x2 = S.u8(t, sf::grid_x) * 20 + center_offsets(t).first,
                              .y2 = S.u8(t, sf::grid_y) * 20 + center_offsets(t).second,
                              .centre2 = center_offsets(t).first,
                              .weapon = wid,
                              .damage = total,
                              .roll = (w_flags(wid) & 0x80) != 0 ? 1 : 0});
                    }
                    if (screen && listener_ && shot.count > 0) {
                        shots.push_back(shot);
                        if (thrown_back.damage > 0 || thrown_back.absorbed > 0) {
                            thrown_back.shield_hit = thrown_back.absorbed > 0;
                            thrown_back.hull_hit = thrown_back.damage > 0;
                            shots.push_back(thrown_back);
                        }
                    }
                    OPENMOO2_LOG_DEBUG("sim",
                                       "fire: ship {} slot {} weapon {} kind {}: damage {}, {} shots left, done {}", i,
                                       k, wid, kind, total, S.u8(i, slot_off(k, sf::w_shots)), done);
                    if (kind == 0 && flag != 0 && fx) {
                        beam_kills.at(static_cast<std::size_t>(k)) = total;
                    }
                }
            }
            ++k;
        }
    }
    tell_volley();
    apply_beam_kills();
    const int dead = s16(c_.is_dead(i));
    if (dead > 0) {
        destroy_ship(i, dx, dy, dead);
    }
    if (done != 0 && flag == 0 && S.u8(t, sf::removed) == 0) {
        destroy_ship(t, x, y, done);
    }
    OPENMOO2_LOG_DEBUG("sim", "fire: ship {} at {} {}: acted {}, firer dead {}, target dead {}", i,
                       flag != 0 ? "stack" : "ship", t, acted, dead, done);
    s_.fire_word = -1;
    return acted;
}

// ---- stacks (0x3891e, 0x3bc80, 0x3ddd8, 0x3ceb7) -------------------------------------------------------------------
// Ship i is gone: its own point-defence stacks die, the others aimed at it look for a new target.
void TacticalBattle::retarget_missiles_at(int i) {
    i = s16(i);
    for (int k = 0; k < kTacticalStacks; ++k) {
        const RecordTable& K = stacks();
        if (K.i16(k, mf::weapon) > 0 && K.u8(k, mf::target_is_stack) == 0) {
            if (K.i16(k, mf::ship) == i && K.i16(k, mf::target) == i) {
                kill_missile(k);
            } else if (K.i16(k, mf::target) == i) {
                retarget_missile(k);
            }
        }
    }
}

// Frees stack m; stacks aimed at it look for a new target.
void TacticalBattle::kill_missile(int m) {
    for (int j = 0; j < kCombatStackRecord; ++j) {
        stacks().w8(m, j, 0);
    }
    for (int j = 0; j < kTacticalStacks; ++j) {
        if (stacks().i16(j, mf::target) == m && stacks().u8(j, mf::target_is_stack) == 1) {
            retarget_missile(j);
        }
    }
}

// A new target for stack m: fighters and some empires take the nearest legal enemy ship; fighters without one
// go home, everything else dies.
void TacticalBattle::retarget_missile(int m) {
    RecordTable& K = stacks();
    const RecordTable& S = ships();
    const int weapon = K.i16(m, mf::weapon);
    const int owner = c_.stack_side(m);
    int best = -1;
    if (w_kind(weapon) == 4 ||
        (!layout_of(s_.combat.players).special(owner) && s_.combat.players.u8(owner, pf::mode_145) == 3)) {
        int bestd = 30000;
        const int other = owner == s_.combat.attacker_player ? s_.combat.defender_player : s_.combat.attacker_player;
        for (int j = 0; j < count(); ++j) {
            if (s16(target_legal(weapon, 0, j, 0)) != 0 && (j != 0 || colony_defences() != 0)) {
                if (S.u8(j, sf::owner) == other && S.u8(j, sf::departed) == 0 && S.u8(j, sf::cloak_state) != 4 &&
                    S.u8(j, sf::stasis_by) == 0xFF && S.u8(j, sf::removed) == 0 && j != K.i16(m, mf::target) &&
                    (j != K.i16(m, mf::ship) || !r_.fixes.captured_carrier_fighters)) {  // the launcher means "home"
                    const int d = s16(range_to_stack(j, m));
                    if (d < bestd) {
                        bestd = d;
                        best = j;
                    }
                }
            }
        }
    }
    if (best == -1) {
        if (w_kind(weapon) != 4 || S.u8(K.i16(m, mf::ship), sf::removed) != 0 ||
            S.u8(K.i16(m, mf::ship), sf::owner) != owner) {  // the last only with fix.combat.captured_carrier_fighters
            kill_missile(m);
            return;
        }
        best = K.i16(m, mf::ship);
    }
    OPENMOO2_LOG_TRACE("sim", "stack {}: new target ship {}", m, best);
    K.w8(m, mf::target_is_stack, 0);
    K.w16(m, mf::target, best);
}

// One step of stack m towards (x, y); stacks chasing it follow. Not 0 = it has arrived.
int TacticalBattle::move_missile(int m, int x, int y, int step) {
    RecordTable& K = stacks();
    x = s16(x);
    y = s16(y);
    step = s16(step);
    const int weapon = K.i16(m, mf::weapon);
    // 1.31 lets fighters aim to the right of the target's middle (fix.combat.fighter_aim_point: at the middle).
    if (w_kind(weapon) == 4 && K.u8(m, mf::target_is_stack) == 0 && !r_.fixes.fighter_aim_point) {
        const int hull = ships().u8(K.i16(m, mf::target), sf::hull_class);
        x = s16(x + t_.hit_radius[static_cast<std::size_t>(std::min(hull, 8))] / 2);
    }
    if (x == K.i16(m, mf::x) && y == K.i16(m, mf::y)) {
        return 1;
    }
    int hit = 0;
    if (weapon > 0) {
        if (K.i16(m, mf::flight) < step) {
            step = K.i16(m, mf::flight);
        }
        if (step > 255) {
            const int mods = K.u16(m, mf::mods), owner = K.i16(m, mf::owner);
            if (c_.missile_speed(weapon, mods, owner) != c_.missile_speed(weapon, mods, owner, true)) {
                step = 255;
            }
        }
        const int mx = K.i16(m, mf::x);
        const int my = K.i16(m, mf::y);
        const int sy = s16(y - my);
        const int sx = s16(x - mx);
        int ddx = 0;
        int ddy = 0;
        if (std::abs(sx) < std::abs(sy)) {
            ddy = s16((sy >= 0 ? 1 : -1) * (step & 0xFF));
            ddx = s16(ddy * sx / sy);
        } else if (sx != 0) {
            ddx = s16((sx >= 0 ? 1 : -1) * (step & 0xFF));
            ddy = s16(ddx * sy / sx);
        } else {
            ++faults_;  // the original divides by zero here
        }
        K.w16(m, mf::x, K.i16(m, mf::x) + ddx);
        K.w16(m, mf::y, K.i16(m, mf::y) + ddy);
        for (int j = 0; j < kTacticalStacks; ++j) {
            if (K.i16(j, mf::weapon) > 0 && K.u8(j, mf::target_is_stack) == 1 && K.i16(j, mf::target) == m) {
                if ((move_missile(j, K.i16(m, mf::x), K.i16(m, mf::y), step) & 0xFF) != 0) {
                    resolve_stack(j, K.i16(m, mf::x), K.i16(m, mf::y));
                }
            }
        }
        if (ddx > 0 && K.i16(m, mf::x) > x - 3) {
            K.w16(m, mf::x, x - 3);
        }
        if (ddx < 0 && K.i16(m, mf::x) < x + 3) {
            K.w16(m, mf::x, x + 3);
        }
        if (ddy > 0 && K.i16(m, mf::y) > y - 3) {
            K.w16(m, mf::y, y - 3);
        }
        if (ddy < 0 && K.i16(m, mf::y) < y + 3) {
            K.w16(m, mf::y, y + 3);
        }
        const std::int64_t ex = s16(x) - K.i16(m, mf::x);
        const std::int64_t ey = s16(y) - K.i16(m, mf::y);
        const std::int64_t d2 = ex * ex + ey * ey;
        std::int64_t lim = 0x40;
        if (K.u8(m, mf::target_is_stack) != 1) {
            const int hull = ships().u8(K.i16(m, mf::target), sf::hull_class);
            const std::int64_t r = t_.hit_radius[static_cast<std::size_t>(std::min(hull, 8))];
            lim = r * r;
        }
        hit = static_cast<std::int32_t>(d2) < lim ? 1 : 0;
        K.w16(m, mf::flight, K.i16(m, mf::flight) - step);
        K.w8(m, mf::facing, facing16(K.i16(m, mf::x), K.i16(m, mf::y), x, y) & 0xFF);
    }
    // Torpedoes of types 0x14 and 0x28 lose strength with the way and die when nothing is left.
    const int w = K.i16(m, mf::weapon);
    if ((w == 0x14 || w == 0x28) && hit == 0 && (K.u16(m, mf::mods) & 0x20) == 0) {
        if (r_.has_own_dissipation(w)) {
            const bool spent = c_.torpedo_damage_left(m) == 0;
            if (spent) {
                kill_missile(m);
            }
            // With a higher loss the whole way counts as well, below: else it would outlive the original's (#3035).
            if (spent || r_.dissipation_change(w) < 0) {
                return hit;
            }
        }
        const int sp = c_.missile_speed(w, K.u16(m, mf::mods), K.i16(m, mf::owner));
        const int remaining = s16(s16((K.u8(m, mf::shots) + 1) * sp * 20) - K.i16(m, mf::flight));
        int pct = ordnance(K.i16(m, mf::owner));
        if ((K.u16(m, mf::mods) & 0x4000) != 0) {
            pct += 0x32;
        }
        const int dmg = s16(static_cast<std::int64_t>(w_dmax(w)) * s16(pct) / 100);
        const int cost = remaining / 20 * r_.dissipation(w);
        if (s16(dmg - cost) <= 0) {
            kill_missile(m);
        }
    }
    return hit;
}

// ---- destruction and explosions (0x39e15, 0xaec7b, 0x38656, 0xade18) -----------------------------------------------
// Ship i dies at pixel (x, y); `how` is the kind of death (1 small, others explosions, combat.md 7d).
void TacticalBattle::destroy_ship(int i, int x, int y, int how) {
    RecordTable& S = ships();
    i = s16(i);
    OPENMOO2_LOG_DEBUG("sim", "destroy: ship {} at {},{}, kind {}", i, x, y, how);
    const int other = S.u8(i, sf::owner) == (s_.combat.attacker_player & 0xFFFF) ? s_.combat.defender_player
                                                                                 : s_.combat.attacker_player;
    S.w8(i, sf::retreating, 0);
    retarget_missiles_at(i);
    end_held_effects(i);
    if (rules_effects()) {
        if (S.u8(i, sf::removed) == 0) {
            destroy_fx(i, x, y, how);
        }
    } else {
        S.w8(i, sf::removed, 5);
    }
    // Without the controlling monster the ships it took go back.
    const EmpireLayout& lay = layout_of(s_.combat.players);
    if (lay.is(kControlSide, S.u8(i, sf::original_owner))) {
        for (int j = 1; j < count(); ++j) {
            if (lay.is(kControlSide, S.u8(j, sf::owner)) && j != i) {
                S.w8(j, sf::owner, other);
            }
        }
    }
    if (options_.screen_independent_rules) {
        fill_grid(s_.current);  // Q9 fix: a destroyed ship's cells are free at once
    }
}

// The death of the ship as the rules and the screen see it: a small break-up, or the blast on its neighbours.
void TacticalBattle::destroy_fx(int i, int x, int y, int how) {
    RecordTable& S = ships();
    if (effects_on() && completely_on_screen(i) == 0) {
        snap_view(s16(x) / 20, s16(y) / 20);
        tell({.kind = TacticalEvent::Kind::view, .ship = i});
    }
    if (layout_of(s_.combat.players).from_monsters(S.u8(i, sf::original_owner))) {
        // a monster breaks up in its own picture whatever destroyed it: no draws and no blast at its neighbours
        S.w16(i, sf::web_damage, 0);
        if (effects_on()) {
            tell({.kind = TacticalEvent::Kind::break_up, .ship = i, .x = s16(x), .y = s16(y)});
        }
        S.w8(i, sf::removed, 5);
        screen_rebuild();
        tell_redrawn(i);
        return;
    }
    if (s16(how) == 1) {
        S.w16(i, sf::web_damage, 0);
        // Q8: the sound of the small explosion is picked from the game's stream
        const int sound = options_.explosion_draws ? 1 : rnd(3);
        if (effects_on()) {
            tell({.kind = TacticalEvent::Kind::break_up, .ship = i, .x = s16(x), .y = s16(y), .roll = sound});
        }
        S.w8(i, sf::removed, 5);
        screen_rebuild();
        tell_redrawn(i);
        return;
    }
    sphere_fx(i, x, y, s16(how), explosion_shots(i));
    S.w8(i, sf::removed, 5);
}

// Strength of the blast of a ship: 5 x its hull value, three times with the death blast special.
int TacticalBattle::explosion_shots(int i) const {
    const int hull = ships().u8(i, sf::hull_class);
    const int base = hull < 9 ? t_.hull_tactical[static_cast<std::size_t>(hull)][1] : 0;
    const int v = kept16(c_.stops_sums(), base * 5);
    return c_.has_special(i, sp::death_blast) != 0 ? kept16(c_.stops_sums(), v * 3) : v;
}

// A blast around ship a at pixel (x, y): kinds 0..2 are the sphere weapons, 3 and 4 an exploding ship. It hits the
// ships and stacks within their separate radii.
void TacticalBattle::sphere_fx(int a, int x, int y, int kind, int shots) {
    RecordTable& S = ships();
    a = s16(a);
    if (effects_on() && completely_on_screen(a) == 0) {
        snap_view(S.u8(a, sf::grid_x), S.u8(a, sf::grid_y));
        tell({.kind = TacticalEvent::Kind::view, .ship = a});
    }
    const auto [ox, oy] = center_offsets(a);
    const int cx = s16(s16(x + ox) - s16(s_.view_x * 20));
    const int cy = s16(s16(y + oy) - s16(s_.view_y * 20));
    const int sound = kind == 3 ? rnd(10) : 0;
    const bool shown = listener_ && effects_on();
    const EffectPicture pic = kind >= 0 && kind <= 4 ? pictures_[static_cast<std::size_t>(kind)] : EffectPicture{};
    const std::int64_t ship_radius = s16(blast_radius(kind, false));
    const std::int64_t stack_radius = s16(blast_radius(kind, true));
    const std::int64_t ship_radius_sq = ship_radius * ship_radius;
    const std::int64_t stack_radius_sq = stack_radius * stack_radius;
    struct Hit {
        int ship;
        std::int64_t d2;
        int stage;
    };
    std::vector<Hit> hits;
    // The ships inside the radius, with their ring (stage) for the shaking.
    for (int i = 1; i < count(); ++i) {
        if (S.u8(i, sf::removed) == 0 && !c_.in_stasis(i) && i != a && S.u8(i, sf::removed) != 5 && !out_of_reach(i)) {
            const auto [ox2, oy2] = center_offsets(i);
            const int px = s16((S.u8(i, sf::grid_x) - s_.view_x) * 20 + ox2);
            const int py = s16((S.u8(i, sf::grid_y) - s_.view_y) * 20 + oy2);
            const int ax = std::abs(s16(px - cx));
            const int ay = std::abs(s16(py - cy));
            const std::int64_t d2 = static_cast<std::int32_t>(static_cast<std::int64_t>(s16(ax)) * s16(ax) +
                                                              static_cast<std::int64_t>(s16(ay)) * s16(ay));
            if (d2 <= ship_radius_sq) {
                hits.push_back({i, d2, (ax != ay ? std::max(ax, ay) : ax) / 20});
            }
        }
    }
    OPENMOO2_LOG_DEBUG("sim", "blast around ship {}: kind {}, strength {}, {} ships in reach", a, kind, shots,
                       hits.size());
    if (shown) {
        std::vector<TacticalHarm> reached;
        for (const Hit& h : hits) {
            reached.push_back({h.ship, 0, 0});
        }
        tell({.kind = TacticalEvent::Kind::blast,
              .ship = a,
              .x = s16(x),
              .y = s16(y),
              .roll = sound,
              .sphere = kind,
              .harm = std::move(reached)});
    }
    if (rules_effects()) {
        if (options_.explosion_draws) {
            // Q8 fix: no shaking draws; the exploding ship is gone before its blast hits (the end of the animation)
            for (int f = 0; shown && f <= s16(pic.frames); f += s_.network != 0 || s_.super_fast == 1 ? 2 : 1) {
                if (!half_pace_ || s_.super_fast == 1 || shown_at_half_pace(f, 2)) {
                    tell({.kind = TacticalEvent::Kind::blast_step, .ship = a, .frame = f});
                }
            }
            if (kind == 3 || kind == 4) {
                S.w8(a, sf::removed, 5);
            }
        } else {
            s_.moving = a;
            const int step = s_.network != 0 || fast_steps() ? 2 : 1;
            for (int f = 0; f <= s16(pic.frames); f += step) {
                if ((kind == 3 || kind == 4) && S.u8(a, sf::removed) != 5) {
                    // the exploding ship fades out; at 1 % or less it is removed during the animation
                    const int pct = s16(kind == 3 ? 100 - 10 * f : 100 - 8 * (f - 4));
                    if (std::min(pct, 99) <= 1) {
                        S.w8(a, sf::removed, 5);
                    }
                }
                const std::int64_t r =
                    kind >= 0 && kind <= 4 && f < 25
                        ? t_.explosion_front[static_cast<std::size_t>(kind)][static_cast<std::size_t>(f)]
                        : 0;
                const std::int64_t rr = static_cast<std::int32_t>(r * r);
                std::vector<TacticalShake> shaken;
                for (const Hit& h : hits) {
                    const int hull = S.u8(h.ship, sf::hull_class);
                    bool shake = false;
                    if (kind >= 0 && kind <= 2) {
                        shake = (f < 5 && h.stage == 1) || (f > 0 && f < 7 && h.stage == 2) ||
                                (f > 4 && f < 13 && h.stage == 3) || (f > 8 && h.stage == 4);
                    }
                    if (!shake && kind != 0 && kind != 1) {
                        shake = h.d2 <= rr + hull * 25 && (r <= 0x54 || h.d2 <= rr - 625);
                    }
                    if (shake) {
                        const int dx = rnd(5) - 3;
                        shaken.push_back({h.ship, dx, rnd(5) - 3});
                    }
                }
                if (shown && (half_pace_ && s_.super_fast != 1 ? shown_at_half_pace(f, 2) : step_shown(f + 1, 2))) {
                    tell({.kind = TacticalEvent::Kind::blast_step, .ship = a, .frame = f, .shaken = std::move(shaken)});
                }
            }
            s_.moving = -1;
        }
    }
    // Damage at squared distance d2, and the percent lost with the distance.
    // the rules part (combat.md 7d)
    static constexpr std::array<int, 3> kSphereWeapon = {0x2C, 0x24, 0x0D};
    const auto damage = [&](std::int64_t d2, std::int64_t radius_sq) -> std::pair<int, int> {
        if (kind < 3) {
            const CombatWeapon wp = r_.weapon(kind >= 0 ? kSphereWeapon[static_cast<std::size_t>(kind)] : 0);
            int tot = 0;
            for (int n = 0; n < s16(shots); ++n) {
                tot = s16(tot + rnd(wp.dmax - wp.dmin + 1) + wp.dmin - 1);
            }
            return {s16(static_cast<std::int64_t>(s16(ordnance(S.u8(a, sf::owner)))) * tot / 100), 0};
        }
        if (radius_sq == 0) {
            ++faults_;  // the original divides by zero
            return {s16(shots), 0};
        }
        return {s16(shots), s16(d2 * 100 / radius_sq)};
    };
    // Missile and fighter stacks in reach lose units.
    for (int j = 0; j < kTacticalStacks; ++j) {
        RecordTable& K = stacks();
        const int mw = K.i16(j, mf::weapon);
        if (mw > 0 && w_kind(mw) != 2) {
            if (w_kind(mw) == 4 && rnd(2) == 1) {
                continue;
            }
            const int mx = s16(s16(K.i16(j, mf::x) - s16(s_.view_x * 20)) - cx);
            const int my = s16(s16(K.i16(j, mf::y) - s16(s_.view_y * 20)) - cy);
            const std::int64_t d2 = static_cast<std::int64_t>(s16(std::abs(mx))) * s16(std::abs(mx)) +
                                    static_cast<std::int64_t>(s16(std::abs(my))) * s16(std::abs(my));
            if (d2 <= stack_radius_sq) {
                const auto [dmg, loss] = damage(d2, stack_radius_sq);
                const std::int64_t eff = static_cast<std::int64_t>(dmg) * (100 - s16(loss)) / 100;
                const auto hp = c_.stack_hits(j, K.i16(j, mf::owner));
                if (!hp) {
                    unsupported("a blast at a stack whose hit points the original leaves undefined");
                    return;
                }
                const std::int64_t chance = s16(eff) * 0x19 / s16(*hp);
                const int n = s16(K.i16(j, mf::count));
                for (int u = 0; u < n; ++u) {
                    if (rnd(100) <= s16(chance)) {
                        K.w16(j, mf::count, K.i16(j, mf::count) - 1);
                    }
                }
                if (K.i16(j, mf::count) == 0) {
                    kill_missile(j);
                }
            }
        }
    }
    // The ships in reach, one hit per hull class + 1.
    std::vector<TacticalHarm> harm;
    for (const Hit& h : hits) {
        const auto [dmg, loss] = damage(h.d2, ship_radius_sq);
        int dd = static_cast<int>(static_cast<std::int64_t>(dmg) * (100 - s16(loss)) / 100);
        if (dd < 2) {
            dd = 1;
        }
        int tot = 0;
        for (int n = 0; n < S.u8(h.ship, sf::hull_class) + 1; ++n) {
            const int first = rnd(s16(dd));
            const int v = first < 2 ? 1 : rnd(s16(dd));
            tot = s16(tot + v);
        }
        if (kind == 2) {
            S.w16(h.ship, sf::structure_damage, S.i16(h.ship, sf::structure_damage) + s16(dd));
            harm.push_back({h.ship, s16(dd), 0});
        } else {
            const int fac = Combat::facing_shield(bearing(h.ship, a));
            const ShipDamageResult r = c_.ship_damage(h.ship, tot, fac, 0, 0, 0, 0, 0);
            harm.push_back({h.ship, r.damage, r.absorbed});
        }
        OPENMOO2_LOG_DEBUG("sim", "blast: ship {} takes {} (absorbed {})", h.ship, harm.back().damage,
                           harm.back().absorbed);
    }
    if (shown) {
        tell({.kind = TacticalEvent::Kind::blast_harm, .ship = a, .harm = std::move(harm)});
    }
    for (const Hit& h : hits) {
        if (S.u8(h.ship, sf::removed) == 0) {
            const int dead = c_.is_dead(h.ship);
            if (dead != 0) {
                destroy_ship(h.ship, S.u8(h.ship, sf::grid_x) * 20, S.u8(h.ship, sf::grid_y) * 20, dead);
            }
        }
    }
    if (rules_effects()) {
        screen_rebuild();
        tell_redrawn(a);
    }
}

// Releases what ship i holds: frozen ships, black hole, pulled ships.
void TacticalBattle::end_held_effects(int i) {
    RecordTable& S = ships();
    for (int j = 0; j < count(); ++j) {
        if (S.u8(j, sf::stasis_by) == (i & 0xFFFF)) {
            c_.release_stasis(j);
        }
        if (S.u8(j, sf::black_hole_by) == (i & 0xFFFF)) {
            S.w8(j, sf::vortex_turns, 0);
            S.w8(j, sf::black_hole_by, 0xFF);
        }
        if (S.u8(j, sf::tractor_target) == (i & 0xFFFF)) {
            S.w8(j, sf::tractor_target, 0xFF);
        }
    }
}

// Ship i leaves the battle: it turns to its side's edge under point defence fire, then is taken off the map.
void TacticalBattle::retreat_ship(int i) {
    RecordTable& S = ships();
    i = s16(i);
    const int side = S.u8(i, sf::owner);
    OPENMOO2_LOG_DEBUG("sim", "retreat: ship {} leaves the map", i);
    if (rules_effects()) {
        // the flight off the map: the ship turns towards its side's edge with the enemies' point defence firing
        const bool played = std::exchange(computer_plays_, true);
        if (effects_on()) {
            if (partly_on_screen(i) == 0) {
                snap_view(S.u8(i, sf::grid_x), S.u8(i, sf::grid_y));
                tell_drawn();
            }
            snap_view(S.u8(i, sf::grid_x), S.u8(i, sf::grid_y));
            tell_drawn();
        }
        const int facing = S.u8(i, sf::owner) == (s_.combat.attacker_player & 0xFFFF) ? 8 : 0;
        if (S.u8(i, kFacing) != facing) {
            const int px = s16(S.u8(i, sf::grid_x) * 20 - s16(s_.view_x * 20));
            const int py = s16(S.u8(i, sf::grid_y) * 20 - s16(s_.view_y * 20));
            rotate(i, facing, px, py);
        }
        // Taken on the way, or blown up by its own device when it was taken. A missing order says neither: a ship that
        // was only shot to a standstill has none any more, and leaves (#988).
        if (options_.captured_retreat && (S.u8(i, sf::owner) != side || S.u8(i, sf::removed) != 0)) {
            OPENMOO2_LOG_DEBUG("sim", "retreat: ship {} does not leave: side {}, removed {}", i, S.u8(i, sf::owner),
                               S.u8(i, sf::removed));
            computer_plays_ = played;
            return;
        }
        if (c_.is_dead(i) == 0) {
            s_.moving = i;
            if (effects_on()) {
                tell({.kind = TacticalEvent::Kind::leave,
                      .ship = i,
                      .x = S.u8(i, sf::grid_x) * 20,
                      .y = S.u8(i, sf::grid_y) * 20,
                      .centre = center_offsets(i).first,
                      .facing = facing});
            }
        }
        computer_plays_ = played;
    }
    if (c_.is_dead(i) == 0) {
        S.w8(i, sf::removed, 5);
        S.w8(i, sf::retreating, 2);
        retarget_missiles_at(i);
        end_held_effects(i);
    }
}

// ---- small checks of the ship turn (0x294df, 0x2864a, 0x285c6) -----------------------------------------------------
// 1 = no weapon of ship i can still do anything (bombs count only for the attacker).
int TacticalBattle::out_of_ammo(int i) {
    const RecordTable& S = ships();
    i = s16(i);
    if (c_.has_special(i, 0x25) != 0 || c_.has_special(i, 0x26) != 0) {
        return 0;
    }
    int out = 1;
    for (int k = 0; k < 8 && out == 1; ++k) {
        const int w = S.i16(i, slot_off(k, sf::w_id));
        if (w == 0 || S.u8(i, slot_off(k, sf::w_count)) == 0) {
            continue;
        }
        const int kind = w_kind(w);
        const int ammo = S.i16(i, slot_off(k, sf::w_ammo));
        if (kind == 1 || (kind == 5 && w == 0x21)) {
            if (ammo > 0) {
                out = 0;
            }
        } else if (kind == 3) {
            if (ammo > 0 && S.u8(i, sf::owner) == (s_.combat.attacker_player & 0xFFFF)) {
                out = 0;
            }
        } else if (kind == 4) {
            if (ammo > 0 || launched_fighters(i) != 0) {
                out = 0;
            }
        } else if (kind == 0 || kind == 2 || kind == 5) {
            out = 0;
        }
    }
    return out;
}

// Enemies of `side` that are not held in stasis; if none is left the smallest held one is released.
int TacticalBattle::stasis_count(int side) {
    const RecordTable& S = ships();
    side = s16(side);
    const int enemy = side == s_.combat.attacker_player ? s_.combat.defender_player : s_.combat.attacker_player;
    int n = 0;
    int held = 0;
    for (int j = s16(colony_defences()) > 0 ? 0 : 1; j < count(); ++j) {
        if (S.u8(j, sf::removed) == 0 && S.u8(j, sf::departed) == 0 && S.u8(j, sf::owner) != (side & 0xFFFF)) {
            ++n;
            if (c_.in_stasis(j)) {
                ++held;
            }
        }
    }
    if (s16(n) - s16(held) < 1) {
        release_smallest(enemy);
    }
    return s16(n - held);
}

// Releases the smallest hull of `owner` that is in stasis.
void TacticalBattle::release_smallest(int owner) {
    const RecordTable& S = ships();
    int best = -1;
    int low = 100;
    for (int j = 1; j < count(); ++j) {
        if (S.u8(j, sf::removed) == 0 && S.u8(j, sf::departed) == 0 && S.u8(j, sf::owner) == (owner & 0xFFFF) &&
            c_.in_stasis(j) && S.u8(j, sf::hull_class) < low) {
            low = S.u8(j, sf::hull_class);
            best = j;
        }
    }
    if (best != -1) {
        c_.release_stasis(best);
    }
}

// ---- movement: flight (0x3ee0f), turning (0x3fa61, 0x3f628) --------------------------------------------------------
// Move points per 1/16 turn: 0, 1 or 2 by the ship's specials.
int TacticalBattle::turn_cost(int i) const {
    return c_.has_special(i, 0x12) != 0 ? 1 : c_.has_special(i, 0x11) != 0 ? 0 : 2;
}

// Whether stack k flies at this ship. 1.31 compares only the number, which can be that of another stack as well: then
// fighters on their way to missiles follow a ship that has nothing to do with them (fix.combat.fighters_own_target).
bool TacticalBattle::stack_aims_at(int k, int ship) const {
    const RecordTable& K = stacks();
    return K.i16(k, mf::weapon) > 0 && K.i16(k, mf::target) == ship &&
           (!options_.fighters_own_target || K.u8(k, mf::target_is_stack) == 0);
}

// Moves the stacks aimed at ship i while it flies or turns; returns those that have arrived.
std::vector<int> TacticalBattle::stacks_follow(int i, int cx, int cy, int base_step) {
    std::vector<int> hit;
    for (int k = 0; k < kTacticalStacks; ++k) {
        if (stack_aims_at(k, i)) {
            const int speed = ships().i16(i, sf::speed);
            int stp = speed != 0 ? base_step * stacks().u8(k, mf::speed) / speed : 5;
            stp = std::max(s16(stp), 2);
            if ((move_missile(k, cx, cy, stp) & 0xFF) != 0) {
                hit.push_back(k);
            }
        }
    }
    return hit;
}

// Turns ship i to `facing` in 1/16 steps; stacks follow and point defence fires at every step.
void TacticalBattle::rotate(int i, int facing, int px, int py) {
    RecordTable& S = ships();
    i = s16(i);
    facing = s16(facing);
    int f = S.i8(i, kFacing);
    const int before = f;
    const auto [ox, oy] = center_offsets(i);
    const int cx = s16(ox + S.u8(i, sf::grid_x) * 20);
    const int cy = s16(oy + S.u8(i, sf::grid_y) * 20);
    const int d = turn_direction(f, facing);
    const int saved = s_.moving;
    s_.moving = i;
    for (int guard = 0; S.u8(i, kFacing) != (facing & 0xFFFF) && S.u8(i, sf::removed) == 0; ++guard) {
        if (guard > 64 || stopped()) {
            unsupported("a turn to a facing outside 0..15");
            break;
        }
        f = f + d;
        if (f < 0) {
            f += 16;
        }
        f = f - 16 * (f / 16);
        S.w8(i, kFacing, f);
        const std::vector<int> arrived = stacks_follow(i, cx, cy, 5);
        if (listener_ && s_.fast_forward == 0) {
            tell({.kind = TacticalEvent::Kind::turn_step,
                  .ship = i,
                  .visible = partly_on_screen(i) != 0,
                  .facing = f,
                  .from = before});
        }
        for (const int k : arrived) {
            if (S.u8(i, sf::removed) == 0 && stacks().i16(k, mf::target) == i) {
                resolve_stack(k, cx, cy);
            }
        }
        if (c_.is_dead(i) == 0) {
            // 1.31 adds the view of now to a place on the screen from before the turn: once a shot has moved the view,
            // the defensive fire looks for the ship elsewhere. With fix.combat.screen_independent_rules: where it is.
            const bool own_place = options_.screen_independent_rules;
            const int x = own_place ? S.u8(i, sf::grid_x) * 20 : s16(s_.view_x * 20 + px);
            const int y = own_place ? S.u8(i, sf::grid_y) * 20 : s16(s_.view_y * 20 + py);
            overwatch(i, x, y, x, y);
        }
    }
    s_.moving = saved;
}

// Turns ship i towards cell (x, y), as far as its move points pay for.
void TacticalBattle::turn_to_face(int i, int x, int y) {
    RecordTable& S = ships();
    i = s16(i);
    if (S.i16(i, sf::moves_left) == 0) {
        return;
    }
    if (s_.fast_forward == 0) {
        tell({.kind = TacticalEvent::Kind::turn_begin, .ship = i});
    }
    turn_to_facing(i, facing16(S.u8(i, sf::grid_x), S.u8(i, sf::grid_y), s16(x), s16(y)));
}

// The turn itself: pays for the steps to facing f, or for as many as the move points allow.
void TacticalBattle::turn_to_facing(int i, int f) {
    RecordTable& S = ships();
    const int per = turn_cost(i);
    const int cur = S.u8(i, kFacing);
    const int d = turn_direction(cur, f);
    int n = s16(cur - f);
    if (n < 0) {
        n += 16;
    }
    if (n > 8) {
        n = 16 - n;
    }
    const int left = S.i16(i, sf::moves_left);
    if (left < n * per) {
        int v = 0;
        if (per == 0) {
            ++faults_;  // the original divides by zero (only with negative move points)
        } else {
            v = (left + per - 1) / per * d + cur;
        }
        if (s16(v) < 0) {
            v += 16;
        }
        v = s16(v);
        f = v - 16 * (v / 16);
        S.w16(i, sf::moves_left, 0);
    } else {
        S.w16(i, sf::moves_left, left - n * per);
    }
    rotate(i, f, (S.u8(i, sf::grid_x) - s_.view_x) * 20, (S.u8(i, sf::grid_y) - s_.view_y) * 20);
    OPENMOO2_LOG_DEBUG("sim", "turn: ship {} to facing {}, {} move points left", i, f, S.i16(i, sf::moves_left));
    fill_grid(i);
    screen_rebuild_shown();
}

// Flies ship i to cell (x, y) and returns the move points it cost. Devices that jump do so at once; otherwise the
// ship turns first and flies under point defence fire.
int TacticalBattle::move_ship(int i, int x, int y) {
    RecordTable& S = ships();
    i = s16(i);
    x = s16(x);
    y = s16(y);
    const bool warn = s_.step_word > 0;
    const int saved_cc = s_.saved_cc;
    int ex = s16(x * 20);
    int ey = s16(y * 20);
    if ((c_.has_special(i, 0x21) != 0 || c_.has_special(i, 0x16) != 0) && flag48(i, 0) == 0 && jump_reaches(i, x, y)) {
        // The ship appears at the target cell and pays nothing. From farther away than the device reaches (only
        // special 0x16 shows such cells) it still gets there and the device stays unused, as in the original.
        if (range_to_xy(i, ex, ey) < 0x15) {
            set_flag48(i, 0);
            if (s_.fast_forward == 0) {
                if (on_screen(x, y) == 0) {
                    snap_view(x, y);
                    tell({.kind = TacticalEvent::Kind::view, .ship = i});
                }
                tell({.kind = TacticalEvent::Kind::teleport,
                      .ship = i,
                      .x = S.u8(i, sf::grid_x) * 20,
                      .y = S.u8(i, sf::grid_y) * 20,
                      .x2 = ex,
                      .y2 = ey});
                // Q8: the animation (ten frames, every second one at the faster flight) dissolves the ship at both
                // places; every partly dissolved picture takes a draw from the game's stream.
                for (int frame = 0; frame < 10 && !options_.explosion_draws; frame += fast_steps() ? 2 : 1) {
                    if (frame > 0) {
                        (void)rnd(1000);
                        (void)rnd(1000);
                    }
                }
            }
        }
        S.w8(i, sf::grid_x, x & 0xFF);
        S.w8(i, sf::grid_y, y & 0xFF);
        s_.moving = -1;
        s_.current = i;
        release_far_beams(i);
        OPENMOO2_LOG_DEBUG("sim", "move: ship {} jumps to {},{}", i, x, y);
        return 0;
    }
    // Ships whose pull may break by this move (the mover and those holding it).
    const auto [ox, oy] = center_offsets(i);
    std::vector<int> held;
    if (S.u8(i, sf::tractor_target) != 0xFF) {
        held.push_back(i);
    }
    for (int j = 0; j < count(); ++j) {
        if (S.u8(j, sf::tractor_target) == (i & 0xFFFF) && S.u8(j, sf::removed) == 0) {
            held.push_back(j);
        }
    }
    s_.saved_cc = 0;
    if (grid(x, y) != kGridLegal) {
        return 0;
    }
    const int sx = s16(S.u8(i, sf::grid_x) * 20);
    const int sy = s16(S.u8(i, sf::grid_y) * 20);
    const int step = s_.network != 0 ? 6 : fast_steps() ? 12 : 2;
    s_.moving = i;
    // Flight states of the screen loop that the rules keep.
    if (s_.fast_forward == 0) {  // the screen pass before the flight leaves these two words set
        s_.fire_word = 0x29A;
        s_.moved_word = 1;
        tell({.kind = TacticalEvent::Kind::flight_begin, .ship = i, .x = sx, .y = sy, .x2 = ex, .y2 = ey});
    }
    int facing = S.u8(i, kFacing);
    int impact = 0;
    // The missile impact test (a warning of the human's move): it may shorten the way. The switch is the player's own:
    // for a ship the computer steers it counts only without screen_independent_rules, with it such a ship always looks.
    const bool looks = s_.impact_test == 1 || (options_.screen_independent_rules && computer_plays_);
    if (looks && s_.move_c2 == 0 && s_.step_word != 2) {
        // The trial puts back only the stacks that follow the ship; fighters behind those have flown for good in 1.31.
        const Impact r = options_.fighters_own_target ? try_flight(i, ex, ey) : impact_test(i, ex, ey);
        impact = r.stopped;
        ex = r.x;
        ey = r.y;
        facing = r.facing;
        if (impact == 1 || ex != s16(x * 20) || ey != s16(y * 20)) {
            s_.step_word = 1;
        }
    }
    const int cost = impact != 0 ? s16(turn_cost(i) * ((s16(facing) + 0x10 - S.u8(i, kFacing)) % 16))
                                 : s16(move_cost(i, ex / 20, ey / 20));
    if (cost > 0) {
        facing = facing16(S.u8(i, sf::grid_x), S.u8(i, sf::grid_y), ex / 20, ey / 20);
        if (warn) {
            s_.step_word = 0;
        }
    }
    if (S.u8(i, kFacing) != (facing & 0xFFFF)) {
        rotate(i, facing, s16(sx - s_.view_x * 20), s16(sy - s_.view_y * 20));
    }
    // The flight, step by step: stacks follow, point defence fires every third step.
    if (S.u8(i, sf::removed) == 0 && impact == 0 && (sx != ex || sy != ey)) {
        int cx = sx;
        int cy = sy;
        for (int n = 0; cx != ex || cy != ey; ++n) {
            if (c_.is_dead(i) != 0 || stopped()) {
                break;
            }
            std::tie(cx, cy) = interpolate(cx, cy, sx, sy, ex, ey, step);
            const std::vector<int> arrived = stacks_follow(i, s16(cx + ox), s16(cy + oy), step);
            if (listener_ && s_.fast_forward == 0 && (step_shown(n, 6) || (cx == ex && cy == ey))) {
                tell({.kind = TacticalEvent::Kind::flight_step,
                      .ship = i,
                      .x = cx,
                      .y = cy,
                      .facing = S.u8(i, kFacing)});
            }
            for (const int k : arrived) {
                if (S.u8(i, sf::removed) == 0 && stacks().i16(k, mf::target) == i) {
                    // fix.combat.defence_range_at_moment: point defence and the shield side go by where it is now.
                    in_flight_ = r_.fixes.defence_range_at_moment;
                    while_at(i, cx, cy, [&] { resolve_stack(k, s16(cx + ox), s16(cy + oy)); });
                    in_flight_ = false;
                }
            }
            if (c_.is_dead(i) == 0 && S.u8(i, sf::cloak_state) != 4 && n % 3 == 0) {
                overwatch_flight(i, cx, cy, ex, ey);
            }
        }
    }
    if (s_.fast_forward == 0) {
        tell({.kind = TacticalEvent::Kind::flight_end, .ship = i, .x = ex, .y = ey});
    }
    S.w8(i, sf::grid_x, (ex / 20) & 0xFF);
    S.w8(i, sf::grid_y, (ey / 20) & 0xFF);
    s_.moving = -1;
    s_.current = i;
    s_.saved_cc = saved_cc;
    for (const int j : held) {
        if (S.u8(j, sf::removed) == 0 && s16(range_to_ship(j, S.u8(j, sf::tractor_target))) > r_.tractor_reach[0]) {
            S.w8(j, sf::tractor_target, 0xFF);
        }
    }
    OPENMOO2_LOG_DEBUG("sim", "move: ship {} from {},{} to {},{} cost {}, impact {}", i, sx / 20, sy / 20, ex / 20,
                       ey / 20, cost, impact);
    return cost;
}

// ---- turn start and point defence (0x42b70, 0x37173, 0x36ed1) ------------------------------------------------------
// Start of ship i's turn: a retreating ship leaves; the others get move points, shots and reloads.
void TacticalBattle::turn_start(int i) {
    RecordTable& S = ships();
    i = s16(i);
    const int capt = s16(being_captured(i));
    S.w8(i, sf::flag_48, 0);
    OPENMOO2_LOG_DEBUG("sim", "turn start: ship {}, retreating {}, departed {}, being captured {}", i,
                       S.u8(i, sf::retreating), S.u8(i, sf::departed), capt);
    if (capt != 0) {
        S.w8(i, sf::flag_48, S.u8(i, sf::flag_48) | 0x10);
    }
    S.w8(i, sf::flag_49, 0);
    if (options_.black_hole_retreat && S.u8(i, sf::retreating) == 1) {
        c_.current_speed(i);  // takes the order back when the ship cannot move
    }
    if (S.u8(i, sf::retreating) == 1) {
        if (s_.network != 0 && s_.initiative != 0) {
            unsupported("network battles");
            return;
        }
        retreat_ship(i);
        // Taken and still here: with ship initiative it acts in this very turn, so it starts it like the others.
        if (options_.captured_retreat && s_.initiative != 0 && S.u8(i, sf::removed) == 0 &&
            S.u8(i, sf::retreating) == 0) {
            turn_start(i);
        }
    } else if (S.u8(i, sf::departed) == 1) {
        S.w16(i, sf::moves_left, 0);
        S.w8(i, sf::cloak_state, 2);
        for (int k = 0; k < 8; ++k) {
            S.w8(i, slot_off(k, sf::w_shots), 0);
            S.w8(i, slot_off(k, sf::w_fired), 0);
        }
    } else {
        // `held`: ships this one keeps frozen; each needs one of its devices, which then cannot fire.
        int held = 0;
        for (int j = 1; j < count(); ++j) {
            if (S.u8(j, sf::stasis_by) == (i & 0xFFFF)) {
                ++held;
            }
        }
        const int spd = s16(c_.current_speed(i));
        S.w16(i, sf::speed, spd);
        S.w16(i, sf::moves_left, spd);
        if (S.u8(i, sf::cloak_state) == 2) {
            S.w8(i, sf::cloak_state, 3);
        }
        if (S.u8(i, sf::cloak_state) == 6) {
            S.w8(i, sf::cloak_state, 7);
        }
        for (int k = 0; k < 8; ++k) {
            const int w = S.i16(i, slot_off(k, sf::w_id));
            const int cnt = S.u8(i, slot_off(k, sf::w_count));
            if (w == kWeaponFreeze) {
                if (cnt < s16(held)) {
                    S.w8(i, slot_off(k, sf::w_shots), 0);
                    held -= cnt;
                } else {
                    S.w8(i, slot_off(k, sf::w_shots), (cnt - capt) & 0xFF);
                }
            } else {
                S.w8(i, slot_off(k, sf::w_shots), cnt);
            }
            if (S.i8(i, slot_off(k, sf::w_state)) >= 0) {  // held: on again; off stays off
                S.w8(i, slot_off(k, sf::w_state), 1);
            }
            const int kind = w_kind(w);
            if (c_.has_special(i, kSpBeamRecharge) != 0 && kind == 0 && S.u8(i, slot_off(k, sf::w_fired)) != 1) {
                S.w8(i, slot_off(k, sf::w_fired), 2);
            }
            if (c_.has_special(i, kSpFastMissiles) != 0 && kind == 1 && S.u8(i, slot_off(k, sf::w_fired)) != 1) {
                S.w8(i, slot_off(k, sf::w_fired), 2);
            }
            if (w > 0 && kind == 2 && S.i16(i, slot_off(k, sf::w_ammo)) > 0) {
                S.w16(i, slot_off(k, sf::w_ammo), S.i16(i, slot_off(k, sf::w_ammo)) - 1);
            }
        }
    }
}

// Range at which the ship answers moving enemies: 24 with a beam ready, less when an enemy is slower away; -1 none.
int TacticalBattle::max_defence_range(int i) {
    const RecordTable& S = ships();
    int best = -1;
    for (int k = 0; k < 8; ++k) {
        const int w = S.i16(i, slot_off(k, sf::w_id));
        const int mods = S.u16(i, slot_off(k, sf::w_mods));
        if (w > 0 && w_kind(w) == 0 && (mods & 2) == 0 && (mods & 4) == 0 && S.u8(i, slot_off(k, sf::w_shots)) > 0) {
            best = 3 * r_.reach[0];
        }
    }
    if (best > 0) {
        for (int j = 1; j < count(); ++j) {
            if (S.u8(i, sf::owner) != S.u8(j, sf::owner) && S.u8(j, sf::departed) == 0 && S.u8(j, sf::removed) == 0) {
                int d = move_cost(j, S.u8(i, sf::grid_x), S.u8(i, sf::grid_y)) - c_.current_speed(j);
                if (s16(d) <= 0) {
                    d = 1;
                }
                if (s16(d) < s16(best)) {
                    best = d;
                }
            }
        }
    }
    return best;
}

// Point defence: ships of the other side may fire a beam at the mover on its way from (x1, y1) to (x2, y2).
void TacticalBattle::overwatch(int mover, int x1, int y1, int x2, int y2) {
    RecordTable& S = ships();
    mover = s16(mover);
    if (S.u8(mover, sf::cloak_state) == 4) {
        return;
    }
    const int limit = r_.reach[0] + 1;
    const bool own_reach = r_.reach[0] != battle_rule_defaults::reach.values[0];
    for (int si = 0; si < count(); ++si) {
        if (c_.is_dead(mover) != 0 || stopped()) {
            return;
        }
        const int reach = S.u8(si, sf::defence_range);
        if (S.u8(si, sf::owner) != S.u8(mover, sf::owner) && c_.functional(si) != 0 && S.u8(si, sf::cloak_state) != 1 &&
            S.u8(si, sf::cloak_state) != 4 && reach > 0 && !(own_reach && reach == 0xFF)) {
            const auto [ox, oy] = center_offsets(mover);
            int d1 = s16(range_to_xy(si, s16(x1 + ox), s16(y1 + oy)));
            const int d2 = s16(range_to_xy(si, s16(x2 + ox), s16(y2 + oy)));
            d1 = std::max(d1, 1);
            // In beam range and leaving or holding this distance: the chance falls with the distance.
            if (d1 < limit && d1 <= d2) {
                const int band = (reach + 2) / 3;
                const int k = own_reach ? std::min(band, r_.reach[0]) : band;
                if (limit - k == 0) {
                    ++faults_;  // the original divides by zero
                    continue;
                }
                const int chance = s16((limit - d1) * 100 / (limit - k));
                if (rnd(100) <= chance) {
                    OPENMOO2_LOG_DEBUG("sim", "overwatch: ship {} fires at moving ship {}, distance {}", si, mover, d1);
                    std::array<int, 8> saved{};  // not an empire's: per weapon slot
                    for (int k2 = 0; k2 < 8; ++k2) {
                        const int st = S.i8(si, slot_off(k2, sf::w_state));
                        saved[static_cast<std::size_t>(k2)] = st & 0xFF;
                        const int w = S.i16(si, slot_off(k2, sf::w_id));
                        const int mods = S.u16(si, slot_off(k2, sf::w_mods));
                        if (w_kind(w) == 0 && st >= 0 && (mods & 2) == 0 && (mods & 4) == 0) {
                            S.w8(si, slot_off(k2, sf::w_state),
                                 s16(expected_slot_damage(si, k2, mover, 0, d1)) > 0 ? 1 : 0xFF);
                        } else {
                            S.w8(si, slot_off(k2, sf::w_state), 0xFF);
                        }
                    }
                    (void)fire_ship(si, S.u8(si, sf::grid_x) * 20, S.u8(si, sf::grid_y) * 20, mover, x1, y1, 0);
                    S.w8(si, sf::defence_range, max_defence_range(si));
                    for (int k2 = 0; k2 < 8; ++k2) {
                        S.w8(si, slot_off(k2, sf::w_state), saved[static_cast<std::size_t>(k2)]);
                    }
                }
            }
        }
    }
}

// ---- the planet slot (0x3a3c3, 0x3a6ca; docs/re/combat.md 7a) -------------------------------------------------------
// A hit on the planet slot: biological weapons kill population, others wear the shield, the defence buildings and
// then the colony. Returns the damage done and 1 if a shield stands.
std::pair<int, int> TacticalBattle::planet_damage(int dmg, int mods, int wflags) {
    RecordTable& S = ships();
    (void)mods;
    const int di = s16(armour_bonus(best_armour(S.u8(0, sf::owner))) + 100);
    int d = s16(dmg);
    if ((wflags & 0x80) != 0) {
        s_.bio_hit = 1;
        s_.bio_flag = 1;
        if (S.u8(0, sf::shield_type) == 0x17) {
            return {0, 0};
        }
        const int def = s16(s_.combat.defender_player);
        if (s_.combat.players.u8(def, 0x182) == 3) {
            d = d / 2;
        } else if (s_.combat.players.u8(def, 0x1D8) == 3) {
            d = d / 4;
        }
        if (rnd(100) > d) {
            return {0, 0};
        }
        s_.bio_flag = 1;
        // 32,767 hits are far more than a colony has people; one more is below zero in the original (#1790).
        s_.bio_count = r_.whole_numbers ? std::min(s_.bio_count + 1, 0x7FFF) : s16(s_.bio_count + 1);
        if (s_.effects != 0 && s16(s_.combat.colony_slot) != -1) {
            (void)strike_colony(0, 1);
        }
        return {1, 0};
    }
    if (c_.has_special(0, sp::damage_quarter) == 1) {
        d = s16(d / 4 - 1);
    }
    int si = 0;
    int bx = 0;
    int flag = 0;
    if (s16(colony_defences()) > 0) {
        si = s16(d - S.i16(0, sf::shield_facing));
    } else {
        bx = (d - S.i16(0, sf::shield_facing + 2)) & 0xFFFF;
    }
    if (S.u8(0, sf::shield_type) > 0) {
        flag = 1;
    }
    // Damage on the defences first; every `di` points of it cost one building.
    if (si > 0 && (wflags & 8) == 0) {
        if ((wflags & 0x20) != 0) {
            si = s16(si * 2);
        }
        S.w16(0, sf::structure_damage, S.i16(0, sf::structure_damage) + si);
        if (di < S.i16(0, sf::structure_damage)) {
            lose_defences(S.i16(0, sf::structure_damage) / di);
            S.w16(0, sf::structure_damage, S.i16(0, sf::structure_damage) % di);
        }
    } else {
        si = 0;
    }
    // What is left over hurts the colony.
    if (s16(bx) <= 0) {
        bx = 0;
    } else if (s16(s_.combat.colony_slot) == -1) {
    } else if ((wflags & 8) != 0) {
        bx = 0;
    } else {
        if ((wflags & 0x20) != 0) {
            bx = (bx * 2) & 0xFFFF;
        }
        if (S.i16(0, sf::structure_max) < 0x7D00) {
            S.w16(0, sf::structure_max, S.i16(0, sf::structure_max) + s16(bx));
        }
        if (S.i16(0, sf::structure_max) > 100) {
            s_.bomb_flag = 1;
            if (s_.effects != 0) {
                const int hits = strike_colony(S.i16(0, sf::structure_max) / 100, 0);
                S.w16(0, sf::structure_max, S.i16(0, sf::structure_max) - hits * 100);
            }
        }
    }
    return {s16(si + bx), flag};
}

// 0x3a19e: the colony loses up to n of its ground defence buildings (a random pick each) and the planet slot the
// weapons that stood for them.
void TacticalBattle::lose_defences(int n) {
    RecordTable& S = ships();
    const int colony = s16(s_.combat.colony_slot);
    if (colony == -1) {
        return;
    }
    // building id, the weapon kinds it stands for (-1: none)
    // The planet's four defences (ids are building ids).
    constexpr std::array<std::array<int, 3>, 4> kDefences{{{0x1A, 1, 2}, {0x1B, 0, -1}, {0x2A, 5, -1}, {0x2F, 4, -1}}};
    std::vector<std::array<int, 3>> standing;
    for (const auto& d : kDefences) {
        if (s_.combat.colony_tab.u8(colony, 0x136 + d[0]) != 0) {
            standing.push_back(d);
        }
    }
    n = std::min(s16(n), static_cast<int>(standing.size()));
    for (; n > 0; --n) {
        const auto pick = standing.begin() + (rnd(static_cast<int>(standing.size())) - 1);
        const std::array<int, 3> lost = *pick;
        s_.combat.colony_tab.w8(colony, 0x136 + lost[0], 0);  // 0x145EA does nothing else for these kinds
        OPENMOO2_LOG_DEBUG("sim", "planet: colony {} loses defence building {}", colony, lost[0]);
        for (int k = 0; k < 8; ++k) {
            const int kind = w_kind(S.i16(0, slot_off(k, sf::w_id)));
            if (kind == lost[1] || kind == lost[2]) {
                S.w16(0, slot_off(k, sf::w_id), 0);
                S.w8(0, slot_off(k, sf::w_count), 0);
            }
        }
        standing.erase(pick);
    }
}

// Bomb and biological hits strike the colony at once (the record's results: the hits used up, a destroyed planetary
// shield, which the planet slot loses too). Returns the bomb hits used up.
int TacticalBattle::strike_colony(int bombs, int biological) {
    if (!colony_hits_) {
        unsupported("colony damage records of planet-slot hits");
        return 0;
    }
    RecordTable& S = ships();
    BombRecord rec{};
    rec[0] = static_cast<std::uint8_t>(s_.combat.attacker_player & 0xFF);
    set_bombed_colony(rec, s_.combat.colony_slot);
    rec[2] = bombs > 0 ? 1 : 0;
    rec[3] = static_cast<std::uint8_t>(bombs & 0xFF);
    rec[4] = static_cast<std::uint8_t>((bombs >> 8) & 0xFF);
    rec[5] = biological > 0 ? 1 : 0;
    rec[6] = static_cast<std::uint8_t>(biological & 0xFF);
    colony_hits_(s_, rec);
    OPENMOO2_LOG_DEBUG("sim", "planet: hits on colony {}: bombs {}, biological {}", s_.combat.colony_slot, bombs,
                       biological);
    if (bombs <= 0) {
        return 0;
    }
    constexpr std::array<int, 3> kShields{0x1C, 0x17, 0x18};  // the order the original asks in
    for (std::size_t k = 0; k < kShields.size(); ++k) {
        if (rec.at(0xEU + static_cast<std::size_t>(kShields.at(k))) != 0) {
            const int points = t_.planet_shield.at(k);
            S.w8(0, sf::shield_type, 0);
            S.w16(0, sf::shield_facing, S.i16(0, sf::shield_facing) - points);
            S.w16(0, sf::shield_facing + 2, S.i16(0, sf::shield_facing + 2) - points);
            break;
        }
    }
    return rec[0x45] | rec[0x46] << 8;
}

// ---- the bombardment with Tactical Combat on (0x42781) -------------------------------------------------------------
// Ten rounds in which every ship fires everything at the planet slot (ships reloaded before each round).
void TacticalBattle::bombard_planet() {
    RecordTable& S = ships();
    // The original bombards with the effects off: stacks hit at once, weapons fire in every direction. The switch for
    // battles would let them fly the steps of a launch only, too short for a large planet (#987).
    full_strength_ = std::exchange(options_.screen_independent_rules, false);
    OPENMOO2_LOG_TRACE("sim", "bombardment of the planet slot: {} records", count());
    for (int volley = 0; volley < 10 && !stopped(); ++volley) {
        for (int i = 0; i < count(); ++i) {
            for (int k = 0; k < 8; ++k) {
                S.w8(i, slot_off(k, sf::w_state), 1);
                S.w8(i, slot_off(k, sf::w_shots), S.u8(i, slot_off(k, sf::w_count)));
                const int w = S.i16(i, slot_off(k, sf::w_id));
                // Counting down is the reloading of the weapons of kind 2. The original takes the loads of bombs and
                // fighters with it, which firing uses up as well (fix.combat.bombing_loads).
                const bool counts = r_.fix_bombing_loads ? w_kind(w) == 2 : w_kind(w) != 1;
                if (w > 0 && counts && S.i16(i, slot_off(k, sf::w_ammo)) > 0) {
                    S.w16(i, slot_off(k, sf::w_ammo), S.i16(i, slot_off(k, sf::w_ammo)) - 1);
                }
            }
        }
        for (int i = 1; i < count() && !stopped(); ++i) {
            (void)fire_ship(i, 0, 0, 0, 0, 0, 0);
            for (int left = single_shots(i), was = left + 1; left > 0 && left < was && !stopped();) {
                (void)fire_ship(i, 0, 0, 0, 0, 0, 0);
                was = std::exchange(left, single_shots(i));
            }
        }
    }
    options_.screen_independent_rules = std::exchange(full_strength_, false);
}

// The bombs of one slot on the planet slot: a random damage per shot between the weapon's limits.
int TacticalBattle::planet_salvo(int a, int slot) {
    RecordTable& S = ships();
    const int w = S.i16(a, slot_off(slot, sf::w_id));
    const CombatWeapon wp = r_.weapon(w);
    const std::int64_t pct = ordnance(S.u8(a, sf::owner));
    const std::int64_t lo = wp.dmin * pct / 100;
    const std::int64_t span = wp.dmax * pct / 100 - lo;
    std::int64_t total = 0;
    for (int done = 0; S.u8(a, slot_off(slot, sf::w_shots)) > done && !stopped(); ++done) {
        const std::int64_t r = s16(rnd(100));
        const std::int64_t d = r * s16(span) / 100 + lo;
        const int res = planet_damage(static_cast<int>(d), 0, wp.flags).first;
        total += (d & ~0xFFFFLL) | (res & 0xFFFF);  // the routine overwrites only the low word of the damage
    }
    OPENMOO2_LOG_TRACE("sim", "planet: ship {} slot {} drops weapon {}, result {}", a, slot, w, total);
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint64_t>(total) & 0xFFFFFFFFULL));
}

// ---- boarding (0x2c129, 0x2bf73, 0x38312) --------------------------------------------------------------------------
// Ground combat strength of a marines and of b marines with their bonuses.
std::pair<int, int> TacticalBattle::boarding_strengths(int a_player, int a_count, int a_bonus, int b_player,
                                                       int b_count, int b_bonus) const {
    const auto [sa, sb] = ground::board_setup(r_, s_.combat.players, s_.combat.ground_level, a_player, a_count, a_bonus,
                                              b_player, b_count, b_bonus);
    return {s16(sa[4] | sa[5] << 8), s16(sb[4] | sb[5] << 8)};
}

// Whether ship a would board ship t: 0 not, 1 raid, 2 capture (by the odds of one marine against one).
int TacticalBattle::board_kind(int a, int t) {
    const EmpireLayout& lay = layout_of(s_.combat.players);
    RecordTable& S = ships();
    a = s16(a);
    t = s16(t);
    if (t == -1) {
        return 0;
    }
    const int rng = s16(range_to_ship(a, t));
    const int reach = c_.has_special(a, kSpTransporter) != 0 ? 4 : 1;
    const int cur = s_.current;
    bool ok = !(lay.from_guardian(S.u8(t, sf::owner)) || lay.from_guardian(S.u8(a, sf::owner)) ||
                c_.functional(t) == 0 || S.u8(t, sf::cloak_state) == 4 || flag48(a, 1) != 0 || t == 0 ||
                S.u8(t, sf::owner) == S.u8(cur, sf::owner) || rng > reach);
    if (ok && reach != 4 && s16(c_.current_speed(t)) > 0) {
        ok = false;
    }
    if (ok && S.u8(cur, sf::marines) == 0) {
        ok = false;
    }
    if (ok && reach == 4 && !(rng == 1 && S.i16(t, sf::speed) <= 0)) {
        const int f = Combat::facing_shield(bearing(t, a));
        if (S.i16(t, sf::shield_facing + 2 * f) > 0 || c_.has_special(t, sp::shield_hard) != 0) {
            ok = false;
        }
    }
    if (!ok) {
        return 0;
    }
    const int own = S.u8(a, sf::owner);
    const int enemy =
        own == (s_.combat.attacker_player & 0xFFFF) ? s_.combat.defender_player : s_.combat.attacker_player;
    if (lay.from_guardian(s_.combat.attacker_player) || lay.from_guardian(s_.combat.defender_player) ||
        flag48(a, 1) != 0) {
        return 0;
    }
    if (lay.is(SpecialOwner::invaders, own)) {
        return 1;
    }
    const auto [mine, theirs] = boarding_strengths(own, 1, 0, enemy, 1, 0);
    const int ours = kept16(c_.stops_sums(), mine + c_.fleet_leader_bonus(own, true) + c_.crew_boarding_bonus(a));
    const int defence = s16(c_.fleet_leader_bonus(enemy, true) + c_.fleet_leader_bonus(enemy, false) +
                            c_.has_special(t, sp::security) * 0x14 + c_.crew_boarding_bonus(t) + theirs);
    OPENMOO2_LOG_DEBUG("sim", "board: ship {} against {}: ours {} defence {}", a, t, ours, defence);
    if (ours <= defence - 20) {
        return 0;
    }
    if (s_.combat.players.u8(own, 0x8B8) != 0) {
        return 2;
    }
    if (S.u8(a, sf::marines) < S.u8(t, sf::marines) || ours <= defence - 10) {
        return 1;
    }
    return 2;
}

// The computer boards with half its marines: raid (kind 1) or capture (kind 2).
void TacticalBattle::ai_board(int a, int t, int kind) {
    RecordTable& S = ships();
    a = s16(a);
    t = s16(t);
    kind = s16(kind);
    if (kind == 0) {
        return;
    }
    const int rng = s16(range_to_ship(a, t));
    const int tp = c_.has_special(a, 0x23) != 0 ? 4 : 1;
    int n = s16(S.u8(a, sf::marines) / 2);
    if (n == 0) {
        n = 1;
    }
    S.w8(a, sf::marines, (S.u8(a, sf::marines) - n) & 0xFF);
    if (tp == 4 && !(rng == 1 && S.i16(t, sf::speed) <= 0) && c_.has_special(t, sp::damage_quarter) != 0) {
        n = n / 3;
        if (n <= 0) {
            kind = 0;
        }
    }
    if (s_.network != 0 && (kind == 1 || kind == 2)) {
        unsupported("network battles");
        return;
    }
    OPENMOO2_LOG_DEBUG("sim", "board: ship {} {} ship {} with {} marines", a,
                       kind == 2   ? "captures"
                       : kind == 1 ? "raids"
                                   : "loses its way to",
                       t, n);
    if (kind == 1) {
        set_flag48(a, 1);
        n = c_.resolve_raid(a, t, n);
        S.w8(a, sf::marines, (S.u8(a, sf::marines) + n) & 0xFF);
    } else if (kind == 2) {
        set_flag48(a, 1);
        set_flag48(t, 4);
        c_.resolve_capture(a, t, n, S.u8(t, sf::grid_x) * 20, S.u8(t, sf::grid_y) * 20);
    }
    s_.boarding = 0;
    if (s_.network != 0) {
        unsupported("network battles");
    }
}

// The control step of side 11 after it fired at a ship (0x29790): a target without marines changes sides and fights on.
void TacticalBattle::monster_control(int t) {
    RecordTable& S = ships();
    t = s16(t);
    if (t == 0 || S.u8(t, sf::removed) != 0 || S.u8(t, sf::marines) != 0) {
        return;
    }
    take_ship(t, S.u8(t, sf::grid_x) * 20, S.u8(t, sf::grid_y) * 20);
    S.w8(t, sf::departed, 0);
    if (listener_) {
        box_closed_ = true;
        tell({.kind = TacticalEvent::Kind::control, .ship = s_.current, .target = t});
    }
    screen_rebuild_shown();
}

// Ship t changes sides: its officer leaves, it may blow up instead, and it gets a place in the turn order.
void TacticalBattle::take_ship(int t, int x, int y) {
    RecordTable& S = ships();
    RecordTable& L = s_.combat.leaders;
    RecordTable& CS = s_.combat.ship_tab;
    t = s16(t);
    OPENMOO2_LOG_DEBUG("sim", "take: ship {} is taken (officer {}) at {},{}", t, ships().i16(t, sf::leader), x, y);
    const int ld = S.i16(t, sf::leader);
    if (ld > -1) {
        const int place = L.i16(ld, lf::ship);
        if (place > -1) {
            if (L.u8(ld, 0x23) == 1) {
                unsupported("a governor as a ship officer");
                return;
            }
            CS.w16(place, 0x74, 0xFFFF);
        }
        L.w8(ld, 0x39, 0xFE);
        L.w8(ld, lf::unavailable, 0);
        L.w16(ld, lf::ship, 0xFFFF);
        S.w16(t, sf::leader, 0xFFFF);
        const int cs = S.i16(t, kShipIndex);
        if (cs != -1) {
            CS.w16(cs, 0x74, 0xFFFF);
        }
    }
    S.w8(t, sf::flag_48, S.u8(t, sf::flag_48) & ~0x10);
    if (c_.has_special(t, sp::death_blast) != 0 && rnd(10) < 6) {
        destroy_ship(t, s16(x), s16(y), 4);
        return;
    }
    const int nw = S.u8(t, sf::owner) == (s_.combat.attacker_player & 0xFFFF) ? s_.combat.defender_player
                                                                              : s_.combat.attacker_player;
    S.w8(t, sf::owner, nw);
    retarget_missiles_at(t);
    end_held_effects(t);
    if (layout_of(s_.combat.players).special(s16(nw)) || s_.combat.players.u8(s16(nw), 0x8B8) == 0) {
        S.w8(t, sf::departed, 1);
    }
    S.w8(t, sf::retreating, 0);
    S.w8(t, sf::tractor_target, 0xFF);
    turn_list_up();
    s_.taken = s16(s_.taken + 1);
}

// After a capture the turn order moves up by one, with a done entry in front. Without room for its end mark (198 ships
// and twelve captures in one turn) the original writes behind the list, over other values of the battle; here the entry
// of a ship that is done is closed instead, and the ships still to move keep their order.
void TacticalBattle::turn_list_up() {
    int last = 0;
    while (last < kTacticalTurnList && s_.turn_list[static_cast<std::size_t>(last)] != kTurnListEnd) {
        ++last;
    }
    if (last + 1 >= kTacticalTurnList) {
        do {
            --last;
        } while (last >= 0 && turn_entry(last) != kTurnListDone);
        OPENMOO2_LOG_DEBUG("sim", "turn order: full, the done entry {} is closed", last);
        if (last < 0) {
            return;  // every ship is still to move: the taken one is not functional and is passed over
        }
        --last;
        if (s_.turn_ptr > last) {
            --s_.turn_ptr;  // behind the closed entry nothing moves
        }
    }
    for (int d = last; d >= 0; --d) {
        set_turn_entry(d + 1, turn_entry(d));
    }
    set_turn_entry(0, kTurnListDone);
    s_.turn_ptr = s16(s_.turn_ptr + 1);
}

// ---- repairs (0x35e0c, 0x4cfe7, 0x35821) ---------------------------------------------------------------------------
// Best engineer bonus among the side's ships in the battle.
int TacticalBattle::engineer_bonus(int side) const {
    const RecordTable& S = ships();
    int best = 0;
    for (int j = 0; j < count(); ++j) {
        if (S.u8(j, sf::owner) == (side & 0xFFFF) && S.u8(j, sf::departed) == 0 && S.u8(j, sf::removed) == 0 &&
            S.i16(j, sf::leader) > -1) {
            const int v = s16(c_.leader_engineer(S.i16(j, sf::leader)));
            best = std::max(best, v);
        }
    }
    return best;
}

// End-of-round repairs: the repair special, the engineer officers and an empire trait.
void TacticalBattle::repair_all() {
    const EmpireLayout& lay = layout_of(s_.combat.players);
    const RecordTable& S = ships();
    const int att = s_.combat.attacker_player;
    const int dfd = s_.combat.defender_player;
    int pa = engineer_bonus(att);
    int pd = engineer_bonus(dfd);
    if (!lay.special(att) && s_.combat.players.u8(att, pf::f8b0) != 0) {
        pa += 10;
    }
    if (!lay.special(dfd) && s_.combat.players.u8(dfd, pf::f8b0) != 0) {
        pd += 10;
    }
    OPENMOO2_LOG_TRACE("sim", "repairs: side {} bonus {}, side {} bonus {}", att, pa, dfd, pd);
    for (int i = 0; i < count(); ++i) {
        if (S.u8(i, sf::removed) != 0 || S.u8(i, sf::departed) != 0 || c_.in_stasis(i)) {
            continue;
        }
        int b = c_.has_special(i, kSpRepair) != 0 ? 20 : 0;
        b = s16(b + (S.u8(i, sf::owner) == (att & 0xFFFF) ? pa : pd));
        if (b > 0) {
            repair_ship(i, b);
        }
    }
}

// Repairs pct percent of structure, then armour, then of the damaged systems in their order.
void TacticalBattle::repair_ship(int i, int pct) {
    RecordTable& S = ships();
    const auto structure = [this](int hull) {
        if (hull < 0 || hull >= 9) {
            ++faults_;
            return 0;
        }
        return s16(t_.hull_tactical[static_cast<std::size_t>(hull)][0]);
    };
    if (i == 0) {
        for (const int off : {sf::structure_damage, sf::structure_max}) {
            const int v = S.i16(0, off);
            if (v > 0) {
                const int d = std::max(pct * v / 100, 1);
                S.w16(0, off, v - d);
                return;
            }
        }
        return;
    }
    // The full structure: from the campaign design if the ship has one, else from the hull (bases by their type).
    const int cs = S.i16(i, kShipIndex);
    int total = S.i16(i, sf::structure_max);
    const int arm = armour_bonus(S.u8(i, sf::armour_type));
    int cx = 0;
    if (cs > -1) {
        const RecordTable& CS = s_.combat.ship_tab;
        const int hp = structure(CS.u8(cs, 0x10));
        const int a2 = armour_bonus(CS.u8(cs, 0x16));
        cx = kept16(c_.stops_sums(), a2 * hp / 100 + hp);
        if (((CS.u8(cs, 0x18) >> 6) & 1) != 0) {
            cx = kept16(c_.stops_sums(), cx * 3);
        }
    } else {
        if (S.u8(i, sf::drive) == 0) {
            const int hull = S.u8(i, sf::hull_class);
            const int base = structure(6);
            if (hull == 2) {
                cx = arm * base / 100 + base;
            } else if (hull == 3) {
                cx = arm * base / 100 + structure(7);
            } else if (hull == 4) {
                cx = arm * base / 100 + structure(8);
            } else {
                cx = i;  // the original leaves the caller's register (the ship index)
            }
        } else {
            const int hp = structure(S.u8(i, sf::hull_class));
            cx = arm * hp / 100 + hp;
        }
        if (c_.has_special(i, sp::pierce_immune) != 0) {
            cx *= 3;
        }
        cx = s16(cx);
    }
    total = s16(total + cx);
    int d = s16(pct * total / 100);
    if (d < 1) {
        d = 1;
    }
    OPENMOO2_LOG_DEBUG("sim", "repair: ship {} structure +{} ({} percent)", i, d, pct);
    S.w16(i, sf::structure_damage, S.i16(i, sf::structure_damage) - d);
    if (S.i16(i, sf::structure_damage) < 0) {
        const int over = S.i16(i, sf::structure_damage);
        S.w16(i, sf::structure_damage, 0);
        S.w16(i, sf::armour, S.i16(i, sf::armour) - over);
        if (cx < S.i16(i, sf::armour)) {
            S.w16(i, sf::armour, cx);
        }
    }
    // Half of pct of the systems' points, spent on drive, computer, weapons, shields and specials.
    std::int64_t space = S.i16(i, sf::drive_max) / 2 + S.i16(i, sf::computer_max) + S.i16(i, sf::shield_hp_max);
    for (int k = 0; k < 8; ++k) {
        space += S.i16(i, 0xCE + 2 * k) + S.i16(i, 0xEE + 2 * k);
    }
    int left = static_cast<int>(static_cast<std::int64_t>(pct) * s16(space) / 200);
    if (left <= 1) {
        left = 1;
    }
    left = s16(left);
    const auto fix = [&](int cur, int mx, bool full) {
        const int hp = S.i16(i, cur);
        const int top = S.i16(i, mx);
        if (hp < top) {
            int c = s16(top - hp);
            c = std::min(c, left);
            left = s16(left - c);
            S.w16(i, cur, full ? top : hp + c);
        }
    };
    const Combat::WeaponPoints weapons = c_.weapon_points(i);
    if (left > 0) {
        fix(sf::drive_hp, sf::drive_max, false);
    }
    if (left > 0) {
        fix(sf::computer_hp, sf::computer_max, false);
    }
    for (int k = 0; k < 8 && left > 0; ++k) {
        fix(sf::weapon_hp + 2 * k, 0xCE + 2 * k, false);
    }
    if (left > 0) {
        fix(sf::shield_hp, sf::shield_hp_max, false);
    }
    for (int k = 0; k < 8 && left > 0; ++k) {
        fix(sf::special_hp + 2 * k, 0xEE + 2 * k, true);
    }
    c_.parts_repaired(i, weapons);
}

// ---- self-destruct (0x28168) ---------------------------------------------------------------------------------------
// 1 = the computer blows ship i up: a random chance that grows with the enemies and missiles around and with the
// odds of being captured.
int TacticalBattle::self_destruct(int i) {
    const RecordTable& S = ships();
    i = s16(i);
    // Without a drive there is nothing to blow up, whether the record is a base or a ship.
    if (layout_of(s_.combat.players).from_guardian(S.u8(i, sf::owner)) || i == 0 || S.u8(i, sf::drive) == 0) {
        return 0;
    }
    const int own = S.u8(i, sf::owner);
    const int enemy =
        own == (s_.combat.attacker_player & 0xFFFF) ? s_.combat.defender_player : s_.combat.attacker_player;
    std::int64_t theirs = 0;
    std::int64_t mine = 0;
    const int n_players = s_.n_players;
    if (s16(enemy) < n_players) {
        const int bonus_e = s16(c_.fleet_leader_bonus(enemy, true));
        const int bonus_o = s16(c_.fleet_leader_bonus(own, true) + c_.fleet_leader_bonus(own, false) +
                                c_.has_special(i, sp::security) * 0x14 + c_.crew_boarding_bonus(i));
        const auto [t0, m0] = boarding_strengths(enemy, 5, bonus_e, own, 5, bonus_o);
        theirs = t0;
        mine = m0;
    }
    std::int64_t near_own = 0;
    std::int64_t near_enemy = 0;
    std::int64_t marines = 0;
    const int kind = c_.has_special(i, sp::death_blast) != 0 ? 4 : 3;
    const auto blast = static_cast<std::size_t>(kind);
    const bool ship_radius_set = r_.blast_ships[blast] != 0;
    const bool stack_radius_set = r_.blast_stacks[blast] != 0;
    const bool explodes = (ship_radius_set || stack_radius_set) && rules_effects() &&
                          !layout_of(s_.combat.players).from_monsters(S.u8(i, sf::original_owner));
    // What stands near: own and enemy ships, and enemy marines that could board.
    for (int j = 1; j < count(); ++j) {
        if (S.u8(j, sf::removed) != 0 || j == i || c_.in_stasis(j)) {
            continue;
        }
        const int r = s16(range_to_ship(i, j));
        theirs += c_.crew_boarding_bonus(j);
        const bool reached =
            ship_radius_set ? explodes && !out_of_reach(j) && in_blast_radius(kind, i, j, false) : r <= 2;
        const int weight = reached ? (r <= 1 ? 2 : 1) : 0;
        if (S.u8(j, sf::owner) == own) {
            near_own += weight;
            continue;
        }
        near_enemy += weight;
        const int tp = c_.has_special(j, 0x23) & 0xFF;
        if (r <= 2) {
            if (tp == 0 && S.i16(i, sf::speed) != 0) {
                continue;
            }
        } else if (r >= 7 || tp == 0) {
            continue;
        }
        marines += S.u8(j, sf::marines) / 2;
    }
    // Missiles and fighters close enough to be hit by the blast.
    std::int64_t mis_own = 0;
    std::int64_t fig_own = 0;
    std::int64_t mis_enemy = 0;
    std::int64_t fig_enemy = 0;
    for (int k = 0; k < kTacticalStacks; ++k) {
        const RecordTable& K = stacks();
        const int w = K.i16(k, mf::weapon);
        if (w <= 0 || w_kind(w) == 2) {
            continue;
        }
        const bool reached = stack_radius_set ? explodes && in_blast_radius(kind, i, k, true)
                                              : s16(range_to_xy(i, K.i16(k, mf::x), K.i16(k, mf::y))) < 3;
        if (!reached) {
            continue;
        }
        const int n = K.u16(k, mf::count);
        const bool fighters = w_kind(w) == 4;
        if (K.u16(k, mf::owner) == own) {
            (fighters ? fig_own : mis_own) += n;
        } else {
            (fighters ? fig_enemy : mis_enemy) += n;
        }
    }
    std::int64_t score = mis_enemy + fig_enemy * 5 - fig_own * 5 - mis_own + near_enemy * 20 - near_own * 10;
    if (marines > 0 && s16(enemy) < n_players) {
        const int diff = s16(theirs - mine);
        std::int64_t mine_m = S.u8(i, sf::marines);
        if (diff > 50) {
            marines *= 10;
        } else if (diff >= 40) {
            marines *= 7;
        } else if (diff >= 30) {
            marines *= 4;
        } else if (diff >= 20) {
            marines *= 3;
        } else if (diff >= 10) {
            marines *= 2;
        } else if (diff < -50) {
            mine_m *= 10;
        } else if (diff <= -40) {
            mine_m *= 7;
        } else if (diff <= -30) {
            mine_m *= 4;
        } else if (diff <= -20) {
            mine_m *= 3;
        } else if (diff <= -10) {
            mine_m *= 2;
        }
        if (marines > s16(mine_m)) {
            score += (marines - mine_m) * (s_.combat.players.u8(s16(enemy), 0x8B8) != 0 ? 10 : 5);
        }
    }
    const int sc = s16(score);
    OPENMOO2_LOG_DEBUG("sim", "self-destruct check: ship {}: score {}", i, sc);
    if (sc > 0 && rnd(100) < sc && S.i16(i, sf::speed) == 0) {
        return 1;
    }
    return 0;
}

// ---- stack flight of a side (0x44ea4) ------------------------------------------------------------------------------
// The stacks that move in this side's turn fly until each has arrived or cannot go on.
void TacticalBattle::move_stacks(int side) {
    RecordTable& K = stacks();
    const RecordTable& S = ships();
    side = s16(side);
    const int side16 = side & 0xFFFF;
    const int defender = s_.combat.defender_player;
    OPENMOO2_LOG_DEBUG("sim", "stacks of side {} fly", side);
    bool settled = false;
    if (effects_on()) {
        tell({.kind = TacticalEvent::Kind::stacks_begin});
    }
    for (int guard = 0; !settled && !stopped(); ++guard) {
        if (guard > 100000) {
            unsupported("an endless stack flight");
            return;
        }
        settled = true;
        bool seen = false;  // one of them is on the screen
        std::vector<std::pair<int, int>> arrived;
        for (int k = 0; k < kTacticalStacks; ++k) {
            const int tgt = K.i16(k, mf::target);
            if (!(K.i16(k, mf::weapon) > 0 && K.i16(k, mf::flight) > 0 && K.u8(k, mf::target_is_stack) == 0)) {
                continue;
            }
            const bool fly = s_.initiative != 0
                                 ? K.u8(k, mf::shots) != 0xFF
                                 : (S.u8(tgt, sf::owner) == side16 || (side == defender && K.i16(k, mf::ship) == tgt &&
                                                                       S.u8(K.i16(k, mf::ship), sf::owner) != side16));
            if (!fly) {
                continue;
            }
            const auto [ox, oy] = center_offsets(tgt);
            const int x = s16(ox + S.u8(tgt, sf::grid_x) * 20);
            const int y = s16(oy + S.u8(tgt, sf::grid_y) * 20);
            const std::array<int, 3> before{K.i16(k, mf::x), K.i16(k, mf::y), K.i16(k, mf::flight)};
            const int hit = move_missile(k, x, y, K.u8(k, mf::speed)) & 0xFF;
            seen = seen || on_screen(K.i16(k, mf::x) / 20, K.i16(k, mf::y) / 20) != 0;
            const bool arrives = hit == 1 && (w_kind(K.i16(k, mf::weapon)) != 4 || K.u8(k, mf::state) == 1);
            // 1.31 waits for ever for fighters that have struck in this turn and stand at their point of aim, beside
            // the middle of the ship (original-bugs.md L17); nothing about them changes any more.
            const bool flies = before != std::array<int, 3>{K.i16(k, mf::x), K.i16(k, mf::y), K.i16(k, mf::flight)};
            if ((x != K.i16(k, mf::x) || y != K.i16(k, mf::y)) && (flies || arrives)) {
                settled = false;
            }
            if (arrives) {
                arrived.emplace_back(k, K.i16(k, mf::target));
            }
        }
        if (effects_on()) {
            tell({.kind = TacticalEvent::Kind::stacks_step, .visible = seen});
        }
        for (std::size_t c = 0; c < arrived.size() && !stopped(); ++c) {
            const auto [k, tgt] = arrived[c];
            const int t = K.i16(k, mf::target);
            if (t != tgt) {
                continue;
            }
            if (S.u8(t, sf::removed) != 0 || (K.i16(k, mf::owner) == S.u8(t, sf::owner) && t != K.i16(k, mf::ship))) {
                kill_missile(k);
                continue;
            }
            int x = 0;
            int y = 0;
            if (K.u8(static_cast<int>(c), mf::target_is_stack) == 0) {  // the note's index, not the stack's (quirk)
                const auto [ox, oy] = center_offsets(t);
                x = s16(ox + S.u8(t, sf::grid_x) * 20);
                y = s16(oy + S.u8(t, sf::grid_y) * 20);
            } else {
                x = K.i16(t, mf::x);
                y = K.i16(t, mf::y);
            }
            resolve_stack(k, x, y);
        }
    }
    // One volley more used for the stacks that flew.
    for (int k = 0; k < kTacticalStacks; ++k) {
        const int w = K.i16(k, mf::weapon);
        const int tgt = K.i16(k, mf::target);
        if (w > 0 && w_kind(w) != 4 && K.u8(k, mf::shots) != 0xFF && K.u8(k, mf::target_is_stack) == 0) {
            if (s_.initiative != 0 || S.u8(tgt, sf::owner) == side16) {
                K.w8(k, mf::shots, K.u8(k, mf::shots) + 1);
            } else if (side == defender && K.i16(k, mf::ship) == tgt && S.u8(K.i16(k, mf::ship), sf::owner) != side16) {
                K.w8(k, mf::shots, K.u8(k, mf::shots) + 1);
            }
        } else if (K.u8(k, mf::shots) == 0xFF) {
            K.w8(k, mf::shots, 0);
        }
    }
}

// ---- stacks of the played game: launch, launch animation, volley, point defence (0x3c892, 0xaf37e, 0x3d2df) ------
// Whether the target of stack m is still there.
int TacticalBattle::target_alive(int m) const {
    const RecordTable& K = stacks();
    if (K.u8(m, mf::target_is_stack) != 0) {
        return K.i16(K.i16(m, mf::target), mf::count) > 0 ? 1 : 0;
    }
    const int t = K.i16(m, mf::target);
    return t == 0 || c_.is_dead(t) == 0 ? 1 : 0;
}

// 1 = fighters of ship i are out.
int TacticalBattle::launched_fighters(int i) const {
    for (int k = 0; k < kTacticalStacks; ++k) {
        if (stacks().i16(k, mf::ship) == s16(i) && w_kind(stacks().i16(k, mf::weapon)) == 4 &&
            c_.stack_side(k) == ships().u8(i, sf::owner)) {
            return 1;
        }
    }
    return 0;
}

// Puts a new stack for weapon slot k of ship a on the map; equal stacks at the same place are merged.
void TacticalBattle::launch_missile(int a, int t, int k, int flag) {
    RecordTable& K = stacks();
    const RecordTable& S = ships();
    a = s16(a);
    t = s16(t);
    flag = s16(flag);
    int m = -1;
    for (int j = 0; j < kTacticalStacks; ++j) {
        if (K.i16(j, mf::weapon) == 0) {
            m = j;
            break;
        }
    }
    if (m == -1) {
        return;
    }
    for (int j = 0; j < kCombatStackRecord; ++j) {
        K.w8(m, j, 0);
    }
    const int owner = S.u8(a, sf::owner);
    const int w = S.i16(a, slot_off(k, sf::w_id));
    const int mods = S.u16(a, slot_off(k, sf::w_mods));
    K.w16(m, mf::ship, a);
    K.w16(m, mf::owner, owner);
    K.w16(m, mf::weapon, w);
    K.w16(m, mf::count, S.u8(a, slot_off(k, sf::w_count)));
    K.w16(m, mf::mods, mods);
    K.w16(m, mf::target, t);
    const auto [ox, oy] = center_offsets(a);
    K.w16(m, mf::x, ox + S.u8(a, sf::grid_x) * 20);
    K.w16(m, mf::y, oy + S.u8(a, sf::grid_y) * 20);
    int tx = 0;
    int ty = 0;
    if (flag != 0) {
        tx = K.i16(t, mf::x);
        ty = K.i16(t, mf::y);
    } else {
        const auto [tox, toy] = center_offsets(t);
        tx = s16(tox + S.u8(t, sf::grid_x) * 20);
        ty = s16(toy + S.u8(t, sf::grid_y) * 20);
    }
    K.w8(m, mf::facing, facing16(K.i16(m, mf::x), K.i16(m, mf::y), tx, ty));
    K.w8(m, mf::shots, s_.initiative != 0 ? 0xFF : 0);
    const int sp = c_.missile_speed(w, mods, owner);
    OPENMOO2_LOG_DEBUG("sim", "launch: ship {} slot {} weapon {} x{} at {} {}", a, k, w, K.i16(m, mf::count),
                       flag != 0 ? "stack" : "ship", t);
    K.w8(m, mf::speed, sp);
    K.w16(m, mf::flight, (sp & 0xFF) * 20);
    K.w8(m, mf::state, 1);
    K.w8(m, mf::target_is_stack, flag);
    if (w_kind(w) == 4) {
        K.w16(m, mf::count, c_.fighters_aboard(a, k));  // all, or those that came home
        c_.bays_full(a, k);
        if (w >= 0x1C && w <= 0x1F) {
            K.w8(m, mf::shots, r_.fighter_shots[static_cast<std::size_t>(w - 0x1C)]);
        }
    }
    // The original sets this during the shown launch (D33). An explicit loss uses the full budget in either view.
    if (w == 0x28 && (full_strength_ || r_.has_own_dissipation(w))) {
        K.w16(m, mf::flight, 10000);
    }
    const bool anim =
        options_.screen_independent_rules || (s_.effects == 1 && (s_.fast_forward == 0 || (w != 0x13 && w != 0x28)));
    if (anim) {
        launch_fx(m, tx, ty, flag);
    } else {
        resolve_stack(m, tx, ty);
    }
    if (K.i16(m, mf::weapon) > 0) {
        for (int j = 0; j < kTacticalStacks; ++j) {
            if (K.i16(j, mf::weapon) == K.i16(m, mf::weapon) && K.u16(j, mf::mods) == K.u16(m, mf::mods) &&
                K.i16(j, mf::target) == K.i16(m, mf::target) && K.i16(j, mf::x) == K.i16(m, mf::x) &&
                K.i16(j, mf::y) == K.i16(m, mf::y) && K.u8(j, mf::target_is_stack) == K.u8(m, mf::target_is_stack) &&
                j != m) {
                K.w16(j, mf::count, K.i16(j, mf::count) + K.i16(m, mf::count));
                kill_missile(m);
            }
        }
    }
}

// The first steps of a new stack while the launch is shown (and, for weapons 0x13 and 0x28, its whole way).
void TacticalBattle::launch_fx(int m, int x, int y, int flag) {
    RecordTable& K = stacks();
    const int first = K.i16(m, mf::target);
    const int step = fast_steps() || s_.network != 0 ? 9 : 3;
    int limit = 8;
    const int w = K.i16(m, mf::weapon);
    if (w == 0x13 || w == 0x28) {
        limit = 10000;
        K.w16(m, mf::flight, 10000);
    }
    if (effects_on()) {
        tell({.kind = TacticalEvent::Kind::launch, .ship = K.i16(m, mf::ship), .weapon = w});
    }
    int hit = 0;
    for (int i = 0; s16(i) < limit && hit == 0 && !stopped(); i += step) {
        hit = move_missile(m, x, y, step * 4) & 0xFF;
        if (effects_on() && (hit != 0 || step_shown(i / step, 3))) {
            tell({.kind = TacticalEvent::Kind::stacks_step});
        }
        if (s16(flag) == 1) {
            if (K.i16(first, mf::count) <= 0) {
                retarget_missile(m);
                hit = 0;
            }
        } else if (ships().u8(K.i16(m, mf::target), sf::removed) != 0) {
            retarget_missile(m);
            hit = 0;
        }
        if (hit != 0) {
            resolve_stack(m, x, y);
        }
    }
}

// Stack m has arrived: fighters land, attack or capture; missiles roll to hit and do damage.
void TacticalBattle::resolve_stack(int m, int x, int y) {
    RecordTable& K = stacks();
    RecordTable& S = ships();
    s_.step_word = 0;
    if (K.u8(m, mf::state) != 1) {
        return;
    }
    const int t = K.i16(m, mf::target);
    OPENMOO2_LOG_DEBUG("sim", "stack {} arrives: weapon {} x{} from ship {}, target {}, at stack {}", m,
                       K.i16(m, mf::weapon), K.i16(m, mf::count), K.i16(m, mf::ship), K.i16(m, mf::target),
                       K.u8(m, mf::target_is_stack));
    const int w = K.i16(m, mf::weapon);
    // Fighters back at their ship refill the empty slots.
    if (K.i16(m, mf::ship) == t && K.u8(m, mf::target_is_stack) == 0) {
        c_.fighters_home(m);
        kill_missile(m);
        return;
    }
    if (target_alive(m) == 0) {
        return;
    }
    const int flag = K.u8(m, mf::target_is_stack);
    const bool fighter = w_kind(w) == 4;
    int ev = 0;
    int facing = 0;
    int from = 0;  // where the stack comes from, as a facing
    // Against a ship: the missile field, point defence, then the shield facing and the evasion.
    if (flag == 0) {
        if (c_.has_special(t, sp::missile_field) != 0) {
            c_.thin_out_stack(m);
            if (effects_on()) {
                c_.hooks.show_ship(t, false);
                tell({.kind = TacticalEvent::Kind::stack_field,
                      .ship = t,
                      .x = x,
                      .y = y,
                      .x2 = K.i16(m, mf::x),
                      .y2 = K.i16(m, mf::y)});
            }
        }
        point_defence(t, x, y, m);
        from = ((bearing_xy(t, K.i16(m, mf::x), K.i16(m, mf::y)) * 2 + 22) / 45 + S.u8(t, kFacing)) % 16;
        if (fighter) {
            facing = c_.weakest_shield(t);
        } else {
            facing = Combat::facing_shield(bearing_xy(t, K.i16(m, mf::x), K.i16(m, mf::y)));
            ev = c_.missile_evasion(t, K.i16(m, mf::owner), K.u16(m, mf::mods), K.i16(m, mf::weapon));
        }
    }
    if (K.i16(m, mf::count) <= 0) {
        kill_missile(m);
        return;
    }
    if ((K.u16(m, mf::mods) & 0x200) != 0) {
        K.w16(m, mf::count, K.i16(m, mf::count) << 2);
    }
    int done = 0;
    int shield_done = 0;
    if (fighter) {
        fighter_attack(m, t, x, y, facing);
    } else {
        const int dmg = c_.missile_damage_per_hit(m);
        // A roll per missile; a hit goes to one shield facing, or to all four.
        const int mods = s16(K.u16(m, mf::mods));
        const int drive_first = K.u16(m, mf::mods) & 0x2000;
        for (int i = 0; i < K.i16(m, mf::count) && !stopped(); ++i) {
            int roll = rnd(100);
            if (c_.has_special(t, sp::miss_chance) != 0 && rnd(100) < 30) {
                roll = -1000;
            }
            if (S.u8(t, sf::cloak_state) == 1 && rnd(100) < 50) {
                roll = -1000;
            }
            if (s16(roll) > ev) {
                const bool all = (K.u16(m, mf::mods) & 0x100) != 0;
                for (int f = all ? 0 : facing; f <= (all ? 3 : facing); ++f) {
                    const ShipDamageResult r = c_.ship_damage(t, dmg, f, mods, 0, 0, 0, drive_first);
                    done = s16(done + r.damage);
                    shield_done = s16(shield_done + r.absorbed);
                }
            }
        }
        kill_missile(m);
        OPENMOO2_LOG_DEBUG("sim", "stack {}: ship {} takes {} (absorbed {}), evasion {}", m, t, done, shield_done, ev);
    }
    if (done + shield_done > 0 && flag == 0 && effects_on() && completely_on_screen(t) == 0) {
        snap_view(s16(x) / 20, s16(y) / 20);
        tell({.kind = TacticalEvent::Kind::view, .ship = t});
    }
    if (done + shield_done > 0 && flag == 0 && effects_on()) {
        tell({.kind = TacticalEvent::Kind::stack_hit,
              .ship = t,
              .target = t,
              .x = s16(x),
              .y = s16(y),
              .facing = from,
              .damage = done,
              .absorbed = shield_done});
    }
    if (flag == 0) {
        const int dead = c_.is_dead(t);
        if (dead != 0) {
            const auto [ox, oy] = center_offsets(t);
            destroy_ship(t, s16(x - ox), s16(y - oy), dead);
        }
    }
    // Fighters with attacks left stay; spent ones fly home or are gone.
    if (fighter) {
        if (K.u8(m, mf::shots) == 0) {
            const int sh = K.i16(m, mf::ship);
            if (S.u8(sh, sf::owner) == (K.i16(m, mf::owner) & 0xFFFF) && c_.functional(sh) != 0 &&
                K.i16(m, mf::weapon) != 0x1C) {
                K.w8(m, mf::target_is_stack, 0);
                K.w8(m, mf::state, 1);
                K.w16(m, mf::target, sh);
                return;
            }
            kill_missile(m);
        } else if (K.i16(m, mf::target) == 0 && K.u8(m, mf::target_is_stack) == 0 && s16(colony_defences()) == 0) {
            retarget_missile(m);
        }
    }
}

// One attack of a fighter stack: capture (type 0x1C), else beams and/or bombs; each uses up one attack.
void TacticalBattle::fighter_attack(int m, int t, int x, int y, int facing) {
    RecordTable& K = stacks();
    const int w = K.i16(m, mf::weapon);
    K.w8(m, mf::state, 0);
    if (w == 0x1C) {
        c_.stack_boards(m, t, x, y);
        K.w8(m, mf::shots, K.u8(m, mf::shots) - 1);
        return;
    }
    int damage = 0;
    int absorbed = 0;
    if (w != 0x1E) {
        const auto [d, a] = c_.fighter_beam(m, facing, K.u8(m, mf::target_is_stack));
        damage = s16(damage + d);
        absorbed = s16(absorbed + a);
        if (w != 0x1D) {
            K.w8(m, mf::shots, K.u8(m, mf::shots) - 1);
        }
    }
    if (K.u8(m, mf::shots) != 0 && w != 0x1F) {
        const auto [d, a] = c_.fighter_bomb(m, facing);
        damage = s16(damage + d);
        absorbed = s16(absorbed + a);
        K.w8(m, mf::shots, K.u8(m, mf::shots) - 1);
    }
    if (effects_on()) {  // 0x3e1a4: the attack animation first centres the view on the target
        const int tt = K.i16(m, mf::target);
        const bool at_stack = K.u8(m, mf::target_is_stack) != 0;
        bool snapped = false;
        if (!at_stack) {
            if (completely_on_screen(tt) == 0) {
                snap_view(ships().u8(tt, sf::grid_x), ships().u8(tt, sf::grid_y));
                snapped = true;
            }
        } else {
            const int gx = K.i16(tt, mf::x) / 20;
            const int gy = K.i16(tt, mf::y) / 20;
            if (on_screen(gx, gy) == 0) {
                snap_view(gx, gy);
                snapped = true;
            }
        }
        if (snapped) {  // the screen is drawn once with the new view
            tell({.kind = TacticalEvent::Kind::view, .ship = tt});
        }
        tell({.kind = TacticalEvent::Kind::fighter_attack,
              .ship = tt,
              .target = m,
              .at_stack = at_stack,
              .x = K.i16(m, mf::x),
              .y = K.i16(m, mf::y),
              .x2 = s16(x),
              .y2 = s16(y),
              .weapon = c_.fighter_beam_weapon(K.i16(m, mf::owner)),
              .damage = damage,
              .absorbed = absorbed});
        if (!options_.explosion_draws) {  // the last picture may not put the random state back (Q8)
            const int draws = fighter_attack_draws({.weapon = c_.fighter_beam_weapon(K.i16(m, mf::owner)),
                                                    .count = K.i16(m, mf::count),
                                                    .facing = K.u8(m, mf::facing),
                                                    .odd_date = s_.stardate % 2 == 1,
                                                    .x = K.i16(m, mf::x),
                                                    .y = K.i16(m, mf::y),
                                                    .target_x = s16(x),
                                                    .target_y = s16(y)});
            for (int k = 0; k < draws; ++k) {
                (void)rnd(3);
            }
        }
    }
}

// Ship i fires its point defence slots at stack m as seen from (x, y); the slot switches are put back.
void TacticalBattle::point_defence(int i, int x, int y, int m) {
    RecordTable& S = ships();
    const RecordTable& K = stacks();
    i = s16(i);
    m = s16(m);
    const auto [ox, oy] = center_offsets(i);
    if (will_damage(i, m) == 0) {
        return;
    }
    if (w_kind(K.i16(m, mf::weapon)) == 2 || K.i16(m, mf::count) <= 0) {
        return;
    }
    OPENMOO2_LOG_DEBUG("sim", "point defence: ship {} against stack {}", i, m);
    std::array<int, 8> saved{};  // not an empire's: per weapon slot
    for (int k = 0; k < 8; ++k) {
        saved[static_cast<std::size_t>(k)] = s8(S.u8(i, slot_off(k, sf::w_state)));
        S.w8(i, slot_off(k, sf::w_state), 0xFF);
    }
    for (int k = 0; k < 8 && K.i16(m, mf::weapon) > 0 && !stopped(); ++k) {
        if (saved[static_cast<std::size_t>(k)] == kWeaponShut && by_hand(i)) {
            continue;  // switched off in every way; 1.31 fires whatever the switch says
        }
        const int w = S.i16(i, slot_off(k, sf::w_id));
        const bool sphere = w == 0xD && saved[static_cast<std::size_t>(k)] >= 0 && sphere_safe(i, w);
        S.w8(i, slot_off(k, sf::w_state), 1);
        if ((w_kind(w) == 0 && (S.u16(i, slot_off(k, sf::w_mods)) & 4) != 0) || sphere || w == 0x21) {
            const int px = s16(x - ox);
            const int py = s16(y - oy);
            // the sphere weapon only where the ship stands, not at a point of its way
            if (w != 0xD || (!in_flight_ && px == S.u8(i, sf::grid_x) * 20 && py == S.u8(i, sf::grid_y) * 20)) {
                defending_ = true;
                (void)fire_ship(i, px, py, m, K.i16(m, mf::x), K.i16(m, mf::y), 1);
                defending_ = false;
            }
        }
        S.w8(i, slot_off(k, sf::w_state), 0xFF);
    }
    for (int k = 0; k < 8; ++k) {
        S.w8(i, slot_off(k, sf::w_state), saved[static_cast<std::size_t>(k)] & 0xFF);
    }
}

// ---- the missile impact test of a move (0x3eaa5, 0x3e7a9, 0x3ea09) -------------------------------------------------
// Whether a ship flying towards (ex, ey) may stop at pixel (x, y).
int TacticalBattle::legal_square(int ship, int x, int y, int ex, int ey) const {
    x = s16(x);
    y = s16(y);
    const int gx = (x > s16(ex) ? x + 20 : x) - x % 20;
    const int gy = (y > s16(ey) ? y + 20 : y) - y % 20;
    const int v = grid(s16(gx) / 20, s16(gy) / 20);
    return v == kGridLegal || v == s16(ship) ? 1 : 0;
}

// Like stacks_follow() for a trial move: remembers each stack first. 1 = one would arrive and do damage.
int TacticalBattle::follow_saved(int i, int cx, int cy, int base, std::vector<SavedStack>& saved) {
    RecordTable& K = stacks();
    const int speed = ships().i16(i, sf::speed);
    int hit = 0;
    for (int k = 0; k < kTacticalStacks; ++k) {
        if (stack_aims_at(k, i) && K.i16(k, mf::ship) != i) {
            int stp = speed != 0 ? s16(base * K.u8(k, mf::speed) / speed) : 5;
            stp = std::max(stp, 2);
            auto& sv = saved[static_cast<std::size_t>(k)];
            if (!sv.saved) {
                sv = {K.i16(k, mf::x), K.i16(k, mf::y), K.i16(k, mf::flight), true};
            }
            if ((move_missile(k, cx, cy, stp) & 0xFF) != 0 && will_damage(i, k) != 0 && K.u8(k, mf::state) == 1) {
                hit = 1;
            }
        }
    }
    return hit;
}

void TacticalBattle::restore_saved(const std::vector<SavedStack>& saved) {
    RecordTable& K = stacks();
    for (int k = 0; k < kTacticalStacks; ++k) {
        const auto& sv = saved[static_cast<std::size_t>(k)];
        if (sv.saved) {
            K.w16(k, mf::x, sv.x);
            K.w16(k, mf::y, sv.y);
            K.w16(k, mf::flight, sv.flight);
        }
    }
}

// Trial turn to facing f: {1, last safe facing} if a stack would hit on the way, else {0, f}.
std::pair<int, int> TacticalBattle::rotate_until_impact(int i, int f) {
    const RecordTable& S = ships();
    i = s16(i);
    int cur = S.i8(i, kFacing);
    const auto [ox, oy] = center_offsets(i);
    const int cx = s16(ox + S.u8(i, sf::grid_x) * 20);
    const int cy = s16(oy + S.u8(i, sf::grid_y) * 20);
    const int d = s16(cur - f);
    const int dr = d < 0 ? (std::abs(d) <= 8 ? 1 : -1) : (d > 8 ? 1 : -1);
    std::vector<SavedStack> saved(kTacticalStacks);
    int hit = 0;
    for (int guard = 0; cur != s16(f) && hit == 0; ++guard) {
        if (guard > 64) {
            unsupported("a turn to a facing outside 0..15");
            break;
        }
        cur = s8(cur + dr);
        if (cur < 0) {
            cur += 16;
        }
        cur %= 16;
        hit = follow_saved(i, cx, cy, 5, saved);
    }
    if (hit != 0) {
        cur -= dr;
        if (cur < 0) {
            cur += 16;
        }
        cur %= 16;
        f = cur;
    }
    restore_saved(saved);
    return {hit, f};
}

// Trial flight of ship i to (ex, ey) with the stacks moving: {turn hit, x, y, facing}; the first cell before an
// impact. The stacks are put back.
TacticalBattle::Impact TacticalBattle::impact_test(int i, int ex, int ey) {
    const RecordTable& S = ships();
    i = s16(i);
    ex = s16(ex);
    ey = s16(ey);
    const auto [ox, oy] = center_offsets(i);
    const int sx = s16(S.u8(i, sf::grid_x) * 20);
    const int sy = s16(S.u8(i, sf::grid_y) * 20);
    const int step = fast_steps() || s_.network != 0 ? 12 : 2;
    int cx = sx;
    int cy = sy;
    int f = facing16(sx, sy, ex, ey);
    int impact = 0;
    int ret = 0;
    if (f != S.u8(i, kFacing)) {
        std::tie(impact, f) = rotate_until_impact(i, f);
        ret = impact;
    }
    int lx = cx;
    int ly = cy;
    std::vector<SavedStack> saved(kTacticalStacks);
    while (impact == 0 && (cx != ex || cy != ey) && !stopped()) {
        if (legal_square(s_.current, cx, cy, ex, ey) != 0) {
            lx = cx;
            ly = cy;
        }
        std::tie(cx, cy) = interpolate(cx, cy, sx, sy, ex, ey, step);
        if (follow_saved(i, s16(cx + ox), s16(cy + oy), step, saved) != 0) {
            impact = 1;
        }
    }
    if (impact != 0) {
        if (lx == sx && ly == sy) {
            cx = lx;
            cy = ly;
        } else {
            cx = s16((lx > ex ? lx + 20 : lx) - lx % 20);
            cy = s16((ly > ey ? ly + 20 : ly) - ly % 20);
        }
    }
    restore_saved(saved);
    OPENMOO2_LOG_TRACE("sim", "impact test: ship {}: turn hit {}, way hit {}, stops at {},{}", i, ret, impact, cx, cy);
    return {ret, cx, cy, f};
}

}  // namespace openmoo2::sim

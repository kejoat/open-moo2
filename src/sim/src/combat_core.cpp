// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Combat: helpers, side bonuses, speed and turn effects (docs/re/combat.md sections 2, 3, 6). Each routine follows
// the model original/tools/combat.py, which is checked against the original routine by the routine oracle.
#include <algorithm>
#include <array>
#include <cstdlib>
#include <utility>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/combat.hpp"
#include "openmoo2/sim/empire_layout.hpp"

namespace openmoo2::sim {

Combat::Combat(CombatState& state, const CombatRules& rules) : s_(state), r_(rules) {
    note_devices();
    // The defaults of the hooks that are rules of this file (the tests replace them with stand-ins).
    hooks.missile_defence = [this](int weapon, int owner, int mods) { return missile_dcv(weapon, owner, mods); };
    hooks.missile_damage = [this](int m, int dmg, int, int) { return missile_hit(m, dmg); };
    hooks.capture = [this](int ship, int target, int boarders, int x, int y) {
        resolve_capture(ship, target, boarders, x, y);
    };
    hooks.auto_words = [this]() {
        const auto global = [this](std::uint32_t addr) {
            const auto it = s_.extra.find(addr);
            return it == s_.extra.end() ? 0 : it->second.second;
        };
        return std::array<int, 3>{global(0x18AB10), global(0x18AB12), global(0x191900)};
    };
}

// All reads and writes outside a table that the rules met so far.
std::uint32_t Combat::faults() const noexcept {
    return faults_ + s_.ships.faults() + s_.stacks.faults() + s_.players.faults() + s_.leaders.faults() +
           s_.q.faults() + s_.ship_tab.faults() + s_.colony_tab.faults();
}

// Division as IDIV does it; by 0 counts as a fault.
std::int64_t Combat::tdiv(std::int64_t a, std::int64_t b) const {
    if (b == 0) {
        fault();  // the original raises a divide error
        return 0;
    }
    return a / b;  // C division truncates toward zero, like IDIV
}

std::int64_t Combat::tmod(std::int64_t a, std::int64_t b) {
    return a - tdiv(a, b) * b;
}

// A value of a rule table; an index outside it counts as a fault.
int Combat::rule_at(const std::int32_t* table, std::size_t n, int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= n) {
        fault();
        return 0;
    }
    return table[index];
}

// Bit n of the bit field at byte `off` of a record.
bool Combat::bit(const RecordTable& t, int rec, int off, int n) const {
    return ((t.u8(rec, off + (n >> 3)) >> (n & 7)) & 1) != 0;
}

void Combat::set_bit(RecordTable& t, int rec, int off, int n) {
    t.w8(rec, off + (n >> 3), t.u8(rec, off + (n >> 3)) | (1 << (n & 7)));
}

// The original's distance estimate: the longer side plus half the shorter one.
int Combat::grid_distance(int x1, int y1, int x2, int y2) noexcept {
    const int dx = std::abs(s16(x2 - x1));
    const int dy = std::abs(s16(y2 - y1));
    return dx > dy ? s16(dx + dy / 2) : s16(dy + dx / 2);
}

// Range band: squares of 3.
int Combat::range_band(int distance) noexcept {
    return (s16(distance) + 2) / 3;
}

// Shield facing hit from a bearing: 0 front, 1 right, 2 rear, 3 left.
int Combat::facing_shield(int bearing) noexcept {
    const int b = s16(bearing);
    if (b > 315 || b <= 45) {
        return 0;
    }
    if (b <= 135) {
        return 3;
    }
    if (b <= 225) {
        return 2;
    }
    return 1;
}

// The ship has the special and it is not destroyed.
int Combat::has_special(int i, int special) const {
    return bit(s_.ships, i, sf::specials, special) && !bit(s_.ships, i, sf::damaged_specials, special) ? 1 : 0;
}

// Frozen by a ship's device / caught in a black hole.
bool Combat::in_stasis(int i) const {
    return s_.ships.u8(i, sf::stasis_by) != 0xFF;
}
bool Combat::in_black_hole(int i) const {
    return s_.ships.u8(i, sf::black_hole_by) != 0xFF;
}

// Still takes part in the fight.
int Combat::functional(int i) const {
    return s_.ships.u8(i, sf::removed) == 0 && s_.ships.u8(i, sf::departed) == 0 && !in_stasis(i) ? 1 : 0;
}

// The ship fights for this owner.
bool Combat::on_side(int j, int owner) const {
    return s_.ships.u8(j, sf::owner) == (owner & 0xFFFF) && s_.ships.u8(j, sf::departed) == 0 &&
           s_.ships.u8(j, sf::removed) == 0;
}

// ---- current speed (0x4528f) ---------------------------------------------------------------------------------------
// Slot 0 is the planet; a ship has a record of the campaign, a base has none. Only the ships that an empire has built
// are told apart: a guard monster has no drive in its campaign record either, and one that an empire has taken stays
// what it is for the original.
bool counts_as_base(const CombatState& state, int i) {
    constexpr int kCampaignShip = 0x1E;
    return state.ships.u8(i, sf::drive) == 0 &&
           !(state.fast_without_drive && i != 0 && state.ships.i16(i, kCampaignShip) != -1 &&
             !layout_of(state.players).special(state.ships.u8(i, sf::original_owner)));
}

int base_row(const CombatState& state) {
    constexpr int kBuildings = 0x136;
    constexpr std::array<std::pair<int, int>, 3> kBases{{{40, 6}, {8, 7}, {41, 8}}};  // building, hull row
    if (state.colony_slot >= 0 && state.colony_slot < state.colony_tab.count()) {
        for (const auto& [building, row] : kBases) {
            if (state.colony_tab.u8(state.colony_slot, kBuildings + building) != 0) {
                return row;
            }
        }
    }
    return -1;
}

bool Combat::is_base(int i) const {
    return counts_as_base(s_, i);
}

// A ship without a drive that the bonus of its race moves.
static bool ship_drifts(const CombatState& state, int i) {
    const int owner = state.ships.u8(i, sf::owner);
    return state.ships.u8(i, sf::drive) == 0 && !counts_as_base(state, i) && !layout_of(state.players).special(owner) &&
           state.players.u8(owner, pf::fast_ships) != 0;
}

bool Combat::drifts(int i) const {
    return ship_drifts(s_, i);
}

// Combat speed: drive damage, bonuses and slowing beams (0 without a drive or in a black hole).
int combat_speed(const CombatState& state, int i, std::uint32_t* faults) {
    const auto div = [faults](std::int64_t a, std::int64_t b) -> std::int64_t {
        if (b == 0) {
            if (faults != nullptr) {
                ++*faults;  // the original raises a divide error
            }
            return 0;
        }
        return a / b;
    };
    const auto has = [&](int at, int special) {
        return ((state.ships.u8(i, at + special / 8) >> (special % 8)) & 1) != 0;
    };
    const EmpireLayout& lay = layout_of(state.players);
    const RecordTable& S = state.ships;
    if ((S.u8(i, sf::drive) != 0 || ship_drifts(state, i)) && S.u8(i, sf::black_hole_by) == 0xFF) {
        int base = S.u8(i, sf::base_speed);
        if (has(sf::specials, sp::speed_plus5) && !has(sf::damaged_specials, sp::speed_plus5)) {
            base += 5;
        }
        std::int64_t v = 0;
        const int owner = S.u8(i, sf::owner);
        const int drive_hp = S.i16(i, sf::drive_hp);
        const int drive_max = S.i16(i, sf::drive_max);
        if (S.u8(i, sf::drive) == 0) {
            v = 0;  // the race's bonus alone, whatever its engine device adds
        } else if (!lay.from_monsters(owner)) {
            // A damaged drive loses speed; players' ships stop at half damage.
            const int half = static_cast<int>(div(drive_max, 2));
            v = div(static_cast<std::int64_t>(drive_hp - half) * s16(base), drive_max - half);
        } else {
            v = div(static_cast<std::int64_t>(s16(base)) * drive_hp, drive_max);
        }
        if (s16(v) < 0) {
            v = 0;
        }
        if (!lay.special(owner) && state.players.u8(owner, pf::fast_ships) != 0) {
            v += 4;
        }
        v = s16(v);
        // Each slowing beam on the ship takes a share; hull class + 1 of them hold it.
        if (v >= 1) {
            int beams = 0;
            for (int j = 0; j < state.count; ++j) {
                if (S.u8(j, sf::tractor_target) == i && S.u8(j, sf::removed) == 0 && S.u8(j, sf::departed) == 0 &&
                    S.u8(j, sf::stasis_by) == 0xFF) {
                    for (int k = 0; k < 8; ++k) {
                        if (S.i16(j, sf::weapon(k, sf::w_id)) == kWeaponSlowing) {
                            beams += S.u8(j, sf::weapon(k, sf::w_count));
                        }
                    }
                }
            }
            const int need = S.u8(i, sf::hull_class) + 1;
            if (s16(beams) < need) {
                v = s16(v - div(static_cast<std::int64_t>(s16(beams)) * v, need));
                if (v < 1) {
                    v = 1;
                }
            } else {
                v = 0;
            }
        }
        return s16(v);
    }
    return 0;
}

int Combat::speed_now(int i) const {
    return combat_speed(s_, i, &faults_);
}

// Speed now; a ship that cannot move stops retreating.
int Combat::current_speed(int i) {
    const int v = speed_now(i);
    // 1.31 also takes the mark "got away" (2) from a ship that has left, and the end of the battle then loses it.
    const bool away = s_.ships.u8(i, sf::removed) != 0 && s_.ships.u8(i, sf::retreating) == 2;
    if (v < 1 && !(away && r_.fix_fled_ship_saved)) {  // a ship that cannot move does not retreat any more
        s_.ships.w8(i, sf::retreating, 0);
    }
    OPENMOO2_LOG_TRACE("sim", "ship {}: speed {}", i, v);
    return v;
}

// ---- beam attack, beam and missile defence, initiative (0x36266 ... 0x42e66) ---------------------------------------
// Percent bonus of an officer's skill (0..3): level + 1 times 5, or 7.5 when improved.
int Combat::leader_skill(int officer, int skill) const {
    static constexpr int kField[4] = {lf::skills_a, lf::skills_b, lf::skills_a, lf::skills_a};
    static constexpr int kNormal[4] = {0x40, 0x40, 0x10, 0x04};
    static constexpr int kImproved[4] = {0x80, 0x80, 0x20, 0x08};
    const int bits = s_.leaders.u8(officer, kField[skill]);
    if ((bits & kNormal[skill]) != 0) {
        return s16((hooks.officer_level(officer) + 1) * 5);
    }
    if ((bits & kImproved[skill]) != 0) {
        return s16(((s16(hooks.officer_level(officer)) + 1) * 15) / 2);
    }
    return 0;
}

// Attack bonus of the side: station, best officers, the special of computer-only fights.
int Combat::fleet_attack_bonus(int owner) const {
    const EmpireLayout& lay = layout_of(s_.players);
    const bool nonplayer = lay.from_guardian(s_.attacker_player) || lay.from_guardian(s_.defender_player);
    int station = 0, best_w = 0, best_l = 0, extra = 0;
    for (int j = 0; j < s_.count; ++j) {
        if (!on_side(j, owner)) {
            continue;
        }
        if (is_base(j)) {
            const int h = s_.ships.u8(j, sf::hull_class);
            station = h == 2 ? 0 : h == 3 ? 10 : h == 4 ? 20 : station;
        }
        const int leader = s_.ships.i16(j, sf::leader);
        if (leader > -1) {
            int v = leader_skill(leader, 1);
            if (s16(v) > s16(best_w)) {
                best_w = v;
            }
            if (nonplayer) {
                v = leader_skill(leader, 2);
                if (s16(v) > s16(best_l)) {
                    best_l = v;
                }
            }
        }
        if (nonplayer && has_special(j, sp::nonplayer_bonus) != 0 && !devices_rest(j)) {
            extra = 20;
        }
    }
    return s16(station + best_w + best_l + extra);
}

// Defence bonus of the side's officers and, against missiles, its jammer: {bonus, jammer part}.
std::pair<int, int> Combat::fleet_defence_bonus(int owner, int missile) const {
    int best = 0, jam = 0;
    for (int j = 0; j < s_.count; ++j) {
        if (!on_side(j, owner)) {
            continue;
        }
        if (missile == 1 && has_special(j, sp::jammer_c) != 0 && !devices_rest(j)) {
            jam = 70;
        }
        const int leader = s_.ships.i16(j, sf::leader);
        if (leader > -1) {
            const int v = leader_skill(leader, 0);
            if (s16(v) > s16(best)) {
                best = v;
            }
        }
    }
    if (missile != 1) {
        return {s16(best), jam};
    }
    return {s16(s16(best) / 2 + jam), jam};
}

// Defence bonus of the ship's own devices: {bonus, jammer part}.
std::pair<int, int> Combat::specials_defence_bonus(int i, int missile) const {
    int v = (s_.ships.u8(i, sf::cloak_state) == 1 && missile == 0) ? 80 : 0;
    int jam = 0;
    static constexpr int kJammer[3][2] = {{sp::jammer_c, 130}, {sp::jammer_b, 100}, {sp::jammer_a, 70}};
    for (const auto& j : kJammer) {
        if (has_special(i, j[0]) != 0) {
            if (missile == 1) {
                v += j[1];
                jam = j[1];
            }
            break;
        }
    }
    if (has_special(i, sp::defence_a) != 0) {
        v += missile == 0 ? 100 : missile == 1 ? 50 : 0;
    }
    if (has_special(i, sp::defence_b) != 0) {
        v += missile == 0 ? 50 : missile == 1 ? 25 : 0;
    }
    return {s16(v), jam};
}

// Attack bonus of the computer while it works.
int Combat::computer_bonus(int i) const {
    if (s_.ships.i16(i, sf::computer_hp) >= 1) {
        const int c = s_.ships.u8(i, sf::computer);
        return c < 6 ? r_.computer_attack[static_cast<std::size_t>(c)] : 0;
    }
    return 0;
}

// Total beam attack: crew, computer, special, fleet, race.
int Combat::attack_bonus(int i) const {
    const int crew = s_.ships.u8(i, sf::crew_level);
    int v = (crew < 5 ? r_.crew[static_cast<std::size_t>(crew)][1] : 0) + computer_bonus(i);
    if (has_special(i, sp::attack_plus50) != 0) {
        v += 50;
    }
    const int owner = s_.ships.u8(i, sf::owner);
    v += fleet_attack_bonus(owner);
    if (!layout_of(s_.players).special(owner)) {
        v += s_.players.i8(owner, pf::race_attack);
    }
    return s16(v);
}

// Beam (missile 0) or missile defence: speed, crew, devices, fleet, race.
int Combat::defence_bonus(int i, int missile) const {
    const RecordTable& S = s_.ships;
    const int crew_level = S.u8(i, sf::crew_level);
    int crew = crew_level < 5 ? r_.crew[static_cast<std::size_t>(crew_level)][2] : 0;
    int base = 0;
    if (missile == 0) {
        const int speed = S.i16(i, sf::speed);
        base = s16(speed * 5);
        if (speed == 0) {
            base -= 20;
        }
    } else {
        crew = static_cast<int>(s16(crew) / 2);
    }
    const int owner = S.u8(i, sf::owner);
    auto [spec, jam_s] = specials_defence_bonus(i, missile);
    auto [side, jam_f] = fleet_defence_bonus(owner, missile);
    // Of the ship's and the fleet's jammer only the stronger counts.
    if (s16(jam_f) > s16(jam_s)) {
        spec -= jam_s;
    } else {
        side -= jam_f;
    }
    const int race = !is_base(i) && !layout_of(s_.players).special(owner) ? s_.players.i8(owner, pf::race_defence) : 0;
    return s16(base + crew + spec + side + race);
}

// Writes the three combat values of every ship still present.
void Combat::set_attack_defence_all() {
    for (int i = 0; i < s_.count; ++i) {
        if ((i != 0 || s_.colony_slot != -1) && s_.ships.u8(i, sf::removed) == 0) {
            s_.ships.w16(i, sf::beam_attack, attack_bonus(i));
            s_.ships.w16(i, sf::beam_defence, defence_bonus(i, 0));
            s_.ships.w16(i, sf::missile_defence, defence_bonus(i, 1));
        }
        OPENMOO2_LOG_TRACE("sim", "ship {}: beam attack {}, beam defence {}, missile defence {}", i,
                           s_.ships.i16(i, sf::beam_attack), s_.ships.i16(i, sf::beam_defence),
                           s_.ships.i16(i, sf::missile_defence));
    }
}

// Turn order value: speed plus a tenth of the beam attack. 1.31 rounds the tenth, so 50 and 59 count the same; with
// fix.combat.initiative_fraction the value is ten times as large and nothing is rounded.
int Combat::initiative(int i) const {
    if (s16(i) == -1) {
        return r_.fix_initiative_fraction ? -50 : -5;
    }
    if (r_.fix_initiative_fraction) {
        return s_.ships.i16(i, sf::speed) * 10 + s_.ships.i16(i, sf::beam_attack);
    }
    return s16(s_.ships.i16(i, sf::speed) + s_.ships.i16(i, sf::beam_attack) / 10);
}

// ---- turn effects (0x4a790, 0x3b627, 0x4a4e4, 0x4a5ce) -------------------------------------------------------------
// Each round a shield regains 30 % (all with the special), one point per facing in turn.
void Combat::recharge_shields() {
    RecordTable& S = s_.ships;
    for (int i = 1; i < s_.count; ++i) {
        if (S.u8(i, sf::shield_type) != 0 && !in_stasis(i) && S.i16(i, sf::shield_hp) > 0) {
            const int k = has_special(i, sp::shield_full_recharge) != 0 ? 10 : 3;
            int pool = static_cast<int>(tdiv(static_cast<std::int64_t>(S.i16(i, sf::shield_max)) * k, 10));
            bool more = true;
            while (pool > 0 && more) {
                more = false;
                for (int f = 0; f < 4; ++f) {
                    const int off = sf::shield_facing + 2 * f;
                    if (S.i16(i, off) < S.i16(i, sf::shield_max) && pool > 0) {
                        more = true;
                        --pool;
                        S.w16(i, off, S.i16(i, off) + 1);
                    }
                }
            }
            OPENMOO2_LOG_TRACE("sim", "ship {}: shields recharged to {} {} {} {}", i, S.i16(i, sf::shield_facing),
                               S.i16(i, sf::shield_facing + 2), S.i16(i, sf::shield_facing + 4),
                               S.i16(i, sf::shield_facing + 6));
        }
    }
}

// A black hole catches ship t.
void Combat::vortex_hit(int a, int t) {
    s_.ships.w8(t, sf::vortex_turns, 1);
    s_.ships.w8(t, sf::black_hole_by, a);
    OPENMOO2_LOG_DEBUG("sim", "ship {} catches ship {} in a black hole", a, t);
}

// Caught ships count turns and are destroyed at the third.
void Combat::vortex_turn(int side) {
    RecordTable& S = s_.ships;
    for (int i = 1; i < s_.count; ++i) {
        if (S.u8(i, sf::removed) == 0 && S.u8(i, sf::owner) == (side & 0xFFFF) && !in_stasis(i) && in_black_hole(i)) {
            S.w8(i, sf::vortex_turns, S.u8(i, sf::vortex_turns) + 1);
            if (S.u8(i, sf::vortex_turns) == 3) {
                OPENMOO2_LOG_DEBUG("sim", "black hole: ship {} is destroyed", i);
                hooks.destroy_ship(i, 1);
            }
        }
    }
}

void Combat::vortex_turn_all(int side, int next) {
    RecordTable& S = s_.ships;
    const auto held = [&S, this](int i, int owner) {
        return S.u8(i, sf::removed) == 0 && S.u8(i, sf::owner) == (owner & 0xFFFF) && !in_stasis(i) && in_black_hole(i);
    };
    std::vector<int> due;
    for (int i = 1; i < s_.count; ++i) {
        if (held(i, side)) {
            S.w8(i, sf::vortex_turns, S.u8(i, sf::vortex_turns) + 1);
            if (S.u8(i, sf::vortex_turns) == 3) {
                due.push_back(i);
            }
        }
    }
    // Whom they hold, and whom those hold again; everybody else has his own count later in the round.
    for (std::size_t k = 0; k < due.size() && next != side; ++k) {
        for (int i = 1; i < s_.count; ++i) {
            if (held(i, next) && S.u8(i, sf::vortex_turns) == 2 && S.u8(i, sf::black_hole_by) == due[k] &&
                std::ranges::find(due, i) == due.end()) {
                due.push_back(i);
            }
        }
    }
    for (const int i : due) {
        if (S.u8(i, sf::removed) == 0) {  // the blast of another one may have taken it
            OPENMOO2_LOG_DEBUG("sim", "black hole: ship {} is destroyed, {} are due together", i, due.size());
            hooks.destroy_ship(i, 1);
        }
    }
}

// Web damage hits all facings at the owner's turn, then falls by 5.
void Combat::web_turn(int side) {
    RecordTable& S = s_.ships;
    for (int i = 0; i < s_.count; ++i) {
        if (S.u8(i, sf::removed) == 0 && S.i16(i, sf::web_damage) > 0 && S.u8(i, sf::owner) == (side & 0xFFFF) &&
            !in_stasis(i)) {
            ShipDamageResult all;
            for (int f = 0; f < 4; ++f) {
                const ShipDamageResult r = ship_damage(i, S.i16(i, sf::web_damage), f, 0, 0, 0, 0, 0);
                all.damage += r.damage;
                all.absorbed += r.absorbed;
            }
            OPENMOO2_LOG_DEBUG("sim", "web: ship {} takes {} damage, shields took {}", i, all.damage, all.absorbed);
            hooks.show_ship(i, false);
            hooks.web_damage(i, all);
            const int dead = is_dead(i);
            if (dead == 0) {
                S.w16(i, sf::web_damage, std::max(S.i16(i, sf::web_damage) - 5, 0));
            } else {
                hooks.destroy_ship(i, dead);
            }
        }
    }
}

}  // namespace openmoo2::sim

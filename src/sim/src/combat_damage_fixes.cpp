// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Repairs of the original's faults of damage and special weapons (docs/re/original-bugs.md 2.6): the parts that work on
// ship and stack records. Each does something only with its switch of DamageFixes.
#include <algorithm>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/combat.hpp"
#include "openmoo2/sim/damage_fixes.hpp"

namespace openmoo2::sim {
namespace {

constexpr int kSpecials = 0x27;    // bits of a ship's special systems
constexpr int kSpecialMax = 0xEE;  // full points of the special slots, 8 words
constexpr int kCloak = 6, kFullCloak = 0x17;
constexpr int kCloakTurns = sf::cloak_state + 1;  // turns the full cloak still holds
constexpr int kPerBay = 4;                        // fighters

bool bit_of(const RecordTable& S, int i, int field, int b) {
    return ((S.u8(i, field + b / 8) >> (b % 8)) & 1) != 0;
}
}  // namespace

DamageFixes damage_fixes_from(std::span<const std::string> enabled) {
    const auto on = [&](std::string_view id) { return std::ranges::find(enabled, id) != enabled.end(); };
    return {.repaired_parts_work = on("fix.combat.repaired_parts_work"),
            .broken_cloak = on("fix.combat.broken_cloak"),
            .hidden_ship_untouchable = on("fix.combat.hidden_ship_untouchable"),
            .frozen_ship_out = on("fix.combat.frozen_ship_out"),
            .one_shot_each = on("opt.combat.one_shot_each"),
            .missile_field_share = on("fix.combat.missile_field_share"),
            .fighter_beam_maximum = on("fix.combat.fighter_beam_maximum"),
            .fighters_reload = on("fix.combat.fighters_reload"),
            .captured_carrier_fighters = on("fix.combat.captured_carrier_fighters"),
            .fighter_aim_point = on("fix.combat.fighter_aim_point"),
            .defence_range_at_moment = on("fix.combat.defence_range_at_moment"),
            .strong_volleys = on("fix.combat.strong_volleys"),
            .keep_target = on("fix.combat.keep_target")};
}

// ---- repaired parts (fix.combat.repaired_parts_work), broken cloak (fix.combat.broken_cloak) -----------------------
Combat::WeaponPoints Combat::weapon_points(int i) const {
    WeaponPoints out{};
    for (int k = 0; k < 8; ++k) {
        out[static_cast<std::size_t>(k)] = s_.ships.i16(i, sf::weapon_hp + 2 * k);
    }
    return out;
}

// The set-up gives a slot with points to every device that works; 1.31 counts the broken ones as well when it looks a
// device up, and so takes the points of another one. A battle that goes on (a battle file) may have broken devices that
// do have points: then there are points behind the last working device.
void Combat::note_devices() {
    const RecordTable& S = s_.ships;
    broken_before_.assign(static_cast<std::size_t>(std::max(S.count(), 0)), {});
    for (int i = 1; i < std::min(s_.count, S.count()); ++i) {
        int working = 0;
        for (int b = 0; b < kSpecials; ++b) {
            working += bit_of(S, i, sf::specials, b) && !bit_of(S, i, sf::damaged_specials, b) ? 1 : 0;
        }
        bool more = false;
        for (int k = working; k < 8; ++k) {
            more = more || S.i16(i, kSpecialMax + 2 * k) > 0;
        }
        for (int k = 0; k < 5 && !more; ++k) {
            broken_before_[static_cast<std::size_t>(i)][static_cast<std::size_t>(k)] =
                static_cast<std::uint8_t>(S.u8(i, sf::damaged_specials + k));
        }
    }
}

bool Combat::without_points(int i, int special) const {
    if (!r_.fixes.repaired_parts_work || i < 0 || static_cast<std::size_t>(i) >= broken_before_.size()) {
        return false;
    }
    const auto& broken = broken_before_[static_cast<std::size_t>(i)];
    return ((broken[static_cast<std::size_t>(special / 8)] >> (special % 8)) & 1) != 0;
}

// 1.31 gives the points back only: the number of weapons, the mark of a broken device and the shield stay as they were.
void Combat::parts_repaired(int i, const WeaponPoints& before) {
    if (!r_.fixes.repaired_parts_work) {
        return;
    }
    RecordTable& S = s_.ships;
    // Weapons, counted as after damage: a weapon works again with its first point.
    for (int k = 0; k < 8; ++k) {
        const int points = S.i16(i, sf::weapon_hp + 2 * k);
        const int unit = S.i16(i, sf::weapon_unit_hp + 2 * k);
        if (points > before[static_cast<std::size_t>(k)] && unit > 0) {
            S.w8(i, sf::weapon(k, sf::w_count), (points + unit - 1) / unit);
        }
    }
    // Devices with all their points; their slots follow the order of the bits. One that was broken before the battle
    // has none: only the complete repair after a battle brings it back.
    for (int b = 0, slot = 0; b < kSpecials && slot < 8; ++b) {
        if (!bit_of(S, i, sf::specials, b) || without_points(i, b)) {
            continue;
        }
        const int at = slot++;
        if (!bit_of(S, i, sf::damaged_specials, b) ||
            S.i16(i, sf::special_hp + 2 * at) < S.i16(i, kSpecialMax + 2 * at)) {
            continue;
        }
        const int byte = sf::damaged_specials + b / 8;
        S.w8(i, byte, S.u8(i, byte) & ~(1 << (b % 8)));
        OPENMOO2_LOG_DEBUG("sim", "repair: device {} of ship {} works again", b, i);
        // The cloak comes back as after a shot: with a turn without firing.
        if (r_.fixes.broken_cloak && (b == kCloak || b == kFullCloak) && S.u8(i, sf::cloak_state) == 0) {
            S.w8(i, sf::cloak_state, b == kFullCloak && S.u8(i, kCloakTurns) > 0 ? 6 : 2);
        }
    }
    if (S.u8(i, sf::shield_type) != 0 && S.i16(i, sf::shield_hp) > 0 && S.i16(i, sf::shield_max) == 0) {
        S.w16(i, sf::shield_max, shield_strength(i));  // it recharges from here on
    }
}

void Combat::device_broken(int i, int special) {
    if (r_.fixes.broken_cloak && (special == kCloak || special == kFullCloak) && has_special(i, kCloak) == 0 &&
        has_special(i, kFullCloak) == 0 && s_.ships.u8(i, sf::cloak_state) != 0) {
        s_.ships.w8(i, sf::cloak_state, 0);
        OPENMOO2_LOG_DEBUG("sim", "ship {} is seen: its hiding device is broken", i);
    }
}

// ---- frozen ships (fix.combat.frozen_ship_out) ---------------------------------------------------------------------
bool Combat::devices_rest(int i) const {
    return r_.fixes.frozen_ship_out && in_stasis(i);
}

int Combat::holders_left(int i, int slot) const {
    const RecordTable& S = s_.ships;
    if (!r_.fixes.frozen_ship_out) {
        return S.u8(i, sf::weapon(slot, sf::w_count));  // 1.31 forgets the same weapon in other slots
    }
    int units = 0;
    for (int k = 0; k < 8; ++k) {
        if (S.i16(i, sf::weapon(k, sf::w_id)) == S.i16(i, sf::weapon(slot, sf::w_id))) {
            units += S.u8(i, sf::weapon(k, sf::w_count));
        }
    }
    return units;
}

// ---- the field against missiles (fix.combat.missile_field_share) ---------------------------------------------------
// 1.31 counts up to the shrinking number of missiles, so it asks fewer and fewer of them.
void Combat::thin_out_stack(int m) {
    RecordTable& K = s_.stacks;
    if (!r_.fixes.missile_field_share) {
        for (int i = 0; i < K.i16(m, mf::count); ++i) {
            if (rnd(100) < 50) {
                K.w16(m, mf::count, K.i16(m, mf::count) - 1);
            }
        }
        return;
    }
    const int units = K.i16(m, mf::count);
    int left = units;
    for (int i = 0; i < units; ++i) {
        left -= rnd(100) <= 50 ? 1 : 0;
    }
    K.w16(m, mf::count, left);
}

// ---- fighters (fix.combat.fighters_reload, fix.combat.captured_carrier_fighters) -----------------------------------
// The slots of one launcher take back what comes home. 1.31 divides by four, forgets the rest and lets the slot shrink.
void Combat::fighters_home(int m) {
    RecordTable& S = s_.ships;
    const RecordTable& K = s_.stacks;
    const int sh = K.i16(m, mf::ship);
    const bool exact = r_.fixes.fighters_reload;
    if (S.u8(sh, sf::owner) != stack_side(m)) {  // taken while they were on their way: they are lost
        return;
    }
    int units = exact ? K.i16(m, mf::count) : K.i16(m, mf::count) / kPerBay;
    for (int k = 0; units != 0 && k < 8; ++k) {
        const int bays = S.u8(sh, sf::weapon(k, sf::w_count));
        const bool loaded = S.i16(sh, sf::weapon(k, sf::w_ammo)) != 0;
        if (S.i16(sh, sf::weapon(k, sf::w_id)) != K.i16(m, mf::weapon) || (loaded && !exact) || (exact && bays == 0)) {
            continue;
        }
        if (loaded) {  // another stack is back already: this one takes the room that is left (#1990)
            const HangarLoad load = hangar_load(s_, sh, k);
            const int in = std::min(units, load.room - load.aboard);
            if (in > 0) {
                s_.fighters_aboard[{sh, k}] = load.aboard + in;
                units -= in;
            }
            continue;
        }
        S.w16(sh, sf::weapon(k, sf::w_ammo), 1);
        S.w8(sh, sf::weapon(k, sf::w_shots), 0);
        if (exact) {
            const int in = std::min(units, bays * kPerBay);
            s_.fighters_aboard[{sh, k}] = in;
            units -= in;
        } else if (units < bays) {
            S.w8(sh, sf::weapon(k, sf::w_count), units);
            units = 0;
        } else {
            units = s16(units - bays);
        }
    }
    OPENMOO2_LOG_DEBUG("sim", "fighter stack {} ({} fighters) is back at ship {}", m, K.i16(m, mf::count), sh);
}

// 1.31 takes the present owner of the launcher for the attacker: boarding fighters whose carrier was taken do nothing.
void Combat::stack_boards(int m, int t, int x, int y) {
    const RecordTable& K = s_.stacks;
    const int from = K.i16(m, mf::ship);
    const int side = stack_side(m);
    if (side == s_.ships.u8(from, sf::owner)) {
        hooks.capture(from, t, s16(K.i16(m, mf::count)), x, y);
    } else {
        resolve_capture(from, t, s16(K.i16(m, mf::count)), x, y, side);
    }
}

HangarLoad hangar_load(const CombatState& state, int i, int slot) {
    const int room = state.ships.u8(i, sf::weapon(slot, sf::w_count)) * kPerBay;
    const auto at = state.fighters_aboard.find({i, slot});
    return {.aboard = at == state.fighters_aboard.end() ? room : std::min(at->second, room), .room = room};
}

void Combat::bays_full(int i, int slot) {
    s_.fighters_aboard.erase({i, slot});
}

int Combat::stack_side(int m) const {
    const RecordTable& K = s_.stacks;
    return r_.fixes.captured_carrier_fighters ? K.i16(m, mf::owner) & 0xFFFF
                                              : s_.ships.u8(K.i16(m, mf::ship), sf::owner);
}

}  // namespace openmoo2::sim

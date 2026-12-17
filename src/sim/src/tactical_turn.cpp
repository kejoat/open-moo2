// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tactical battle: the round loop, a side's turn and the turn order (docs/re/tactical-ai.md sections 2, 3). The model
// is original/tools/tactical_model.py.
#include <algorithm>

#include "openmoo2/sim/tactical.hpp"

namespace openmoo2::sim {

namespace {
constexpr int kSlot = 11, kFacing = 0x23, kCloakTimer = 0x41, kEndMarker = -10, kSpTime = 0x22;
int slot_off(int k, int field) {
    return sf::weapon_base + kSlot * k + field;
}
}  // namespace

// ---- small table helpers -------------------------------------------------------------------------------------------
int TacticalBattle::range_word(int k) const {
    if (k >= 0 && k < 9) {
        return r_.range_to_hit[static_cast<std::size_t>(k)];
    }
    if (k >= 9 && k < 18) {
        return r_.range_damage[static_cast<std::size_t>(k - 9)];
    }
    if (k >= 18 && k < 22) {
        return t_.range_tail[static_cast<std::size_t>(k - 18)];
    }
    ++faults_;
    return 0;
}

int TacticalBattle::table_word(const std::int32_t* table, std::size_t n, int index) const {
    if (index < 0 || static_cast<std::size_t>(index) >= n) {
        ++faults_;
        return 0;
    }
    return table[index];
}

int TacticalBattle::ordnance(int owner) const {
    return s16(table_word(s_.combat.ordnance.data(), s_.combat.ordnance.size(), owner & 0xFF));
}

int TacticalBattle::turn_entry(int k) const {
    if (k < 0 || k >= kTacticalTurnList) {
        ++faults_;
        return -1;
    }
    return s_.turn_list[static_cast<std::size_t>(k)];
}

void TacticalBattle::set_turn_entry(int k, int v) {
    if (k < 0 || k >= kTacticalTurnList) {
        ++faults_;
        return;
    }
    s_.turn_list[static_cast<std::size_t>(k)] = static_cast<std::int16_t>(s16(v));
}

// ---- the turn order (0x455a4) --------------------------------------------------------------------------------------
int TacticalBattle::next_ship() {
    const RecordTable& S = ships();
    const int old_ptr = s_.turn_ptr;
    const int old_cur = s_.current;
    if (winner() != 0) {
        return 1;
    }
    int planet_ok = 0;
    for (int guard = 0;; ++guard) {
        if (guard > 4 * kTacticalTurnList) {
            unsupported("an endless turn order (no ship can act)");
            return 1;
        }
        int ptr = s16(s_.turn_ptr + 1);
        s_.turn_ptr = ptr;
        if (turn_entry(ptr) == kEndMarker) {
            ptr = ptr == 0 || ptr == 1 ? old_ptr : 0;
            s_.turn_ptr = ptr;
        }
        const int entry = turn_entry(ptr);
        if (entry == 0 && colony_defences() != 0) {
            planet_ok = 1;
        }
        if (old_ptr == ptr) {
            break;
        }
        if (entry == 0 && planet_ok == 0) {
            continue;
        }
        if (entry == -1) {
            continue;
        }
        const int side = S.u8(entry, sf::owner);
        if (side >= kTacticalSides || s_.end_flags[static_cast<std::size_t>(side)] != 0) {
            continue;
        }
        if (c_.functional(entry) != 0) {
            break;
        }
    }
    const int ptr = s_.turn_ptr;
    const int cur = ptr < 0 ? -1 : turn_entry(ptr);
    s_.current = cur;
    int res = 0;
    if (cur < 0) {
        res = 1;
        s_.turn_ptr = old_ptr;
        s_.current = old_cur;
    } else {
        if (s_.initiative != 0 || (completely_on_screen(cur) == 0 && s_.order_snap != 0)) {
            snap_view(S.u8(cur, sf::grid_x), S.u8(cur, sf::grid_y));
        }
        fill_grid(cur);
        const int owner = S.u8(cur, sf::owner);
        s_.side_auto = owner == (s_.combat.attacker_player & 0xFFFF) ? s_.auto_attacker : s_.auto_defender;
        if (s_.network != 0) {
            unsupported("network battles");
        }
        res = 0;
    }
    s_.step_word = 0;
    return res;
}

// ---- a side's turn (0x42f7f) ---------------------------------------------------------------------------------------
void TacticalBattle::side_turn(int side, int phase) {
    RecordTable& S = ships();
    side = s16(side);
    phase = s16(phase);
    const int opt = s_.initiative;
    const int att = s_.combat.attacker_player;
    const int dfd = s_.combat.defender_player;
    const auto set_mode = [this](int s, int mode) {
        if (s >= 0 && s < kTacticalSides) {
            s_.side_mode[static_cast<std::size_t>(s)] = static_cast<std::uint8_t>(mode);
        } else {
            ++faults_;
        }
    };
    set_mode(att, side_mode(att));
    set_mode(dfd, side_mode(dfd));
    if (stopped()) {
        return;
    }
    s_.end_flags.fill(0);
    const auto takes_part = [&](int i) {
        return (phase == 0 || c_.has_special(i, kSpTime) != 0) && (opt != 0 || S.u8(i, sf::owner) == (side & 0xFFFF));
    };
    for (int i = 0; i < count(); ++i) {
        if (S.u8(i, sf::removed) == 0 && S.u8(i, sf::departed) == 0 && !c_.in_stasis(i) && takes_part(i)) {
            turn_start(i);
        }
    }
    int n = 0;
    int dep = 0;
    for (int i = 0; i < count(); ++i) {
        if (S.u8(i, sf::removed) == 0 && !c_.in_stasis(i) && takes_part(i)) {
            if (S.u8(i, sf::departed) == 0) {
                set_turn_entry(n, i);
            } else {
                ++dep;
                set_turn_entry(n, -1);
            }
            ++n;
        }
    }
    if (n == dep || stopped()) {
        return;
    }
    if (opt != 0) {
        unsupported("the ship initiative option");
        return;
    }
    set_turn_entry(n, kEndMarker);
    for (int j = n + 1; j < kTacticalTurnList; ++j) {
        set_turn_entry(j, -1);
    }
    s_.turn_ptr = -1;
    s_.order_snap = 1;
    int res = next_ship();
    if (res == 1) {
        return;
    }
    s_.scan = 0;
    s_.boarding = 0;
    for (int i = 1; i < count(); ++i) {
        if (S.u8(i, sf::drive) == 0 && S.u8(i, sf::removed) == 0 && !c_.in_stasis(i)) {
            rotate(i, (S.u8(i, kFacing) + 2) % 16, (S.u8(i, sf::grid_x) - s_.view_x) * 20,
                   (S.u8(i, sf::grid_y) - s_.view_y) * 20);
        }
    }
    s_.order_snap = 0;
    for (int guard = 0; turn_entry(s_.turn_ptr) >= 0 && res == 0 && !stopped(); ++guard) {
        if (guard > 4 * kTacticalTurnList) {
            unsupported("an endless side turn");
            return;
        }
        const int cur = s_.current;
        s_.refresh = 0;
        const int owner = S.u8(cur, sf::owner);
        const bool human = owner < 8 && s_.combat.players.u8(owner, pf::control) == 0x64;
        const bool computer = (!human || s_.side_auto == 1) && s_.computer_off == 0;
        if (!computer) {
            unsupported("a human ship without AUTO (it waits for orders, issue #184)");
            return;
        }
        if (s_.network != 0) {
            unsupported("network battles");
            return;
        }
        ai_ship_turn();
        if (stopped()) {
            return;
        }
        if (s_.refresh != 0) {
            fill_grid(s_.current);
        }
        set_turn_entry(s_.turn_ptr, -1);
        res = next_ship();
    }
    if (stopped()) {
        return;
    }
    for (int i = 0; i < count(); ++i) {
        if (S.u8(i, sf::removed) == 0 && S.u8(i, sf::departed) == 0 && !c_.in_stasis(i) &&
            (opt != 0 || S.u8(i, sf::owner) == (side & 0xFFFF))) {
            S.w16(i, sf::absorbed_energy, 0);
        }
    }
    if (phase == 0) {
        move_stacks(side);
    }
    for (int i = 0; i < count(); ++i) {
        if (S.u8(i, sf::removed) != 0 || S.u8(i, sf::departed) != 0 || c_.in_stasis(i) ||
            S.u8(i, sf::owner) != (side & 0xFFFF)) {
            continue;
        }
        for (int k = 0; k < 8; ++k) {
            if (S.u8(i, slot_off(k, sf::w_fired)) == 2) {
                S.w8(i, slot_off(k, sf::w_fired), 1);
            }
        }
        if (S.u8(i, sf::cloak_state) == 3) {
            S.w8(i, sf::cloak_state, 1);
        }
        if (S.u8(i, sf::cloak_state) == 4) {
            S.w8(i, kCloakTimer, S.u8(i, kCloakTimer) - 1);
            if (S.u8(i, kCloakTimer) == 0) {
                S.w8(i, sf::cloak_state, 1);
            }
        }
        if (S.u8(i, sf::cloak_state) == 7) {
            S.w8(i, sf::cloak_state, 4);
            for (int k = 0; k < kTacticalStacks; ++k) {
                if (stacks().i16(k, mf::weapon) > 0 && stacks().i16(k, mf::target) == i &&
                    stacks().i16(k, mf::ship) != i) {
                    retarget_missile(k);
                }
            }
        }
        S.w8(i, sf::defence_range, max_defence_range(i));
    }
}

// ---- end of round (0x4a575) and the round loop (0x48afe..0x48d1d) --------------------------------------------------
void TacticalBattle::end_of_round() {
    c_.recharge_shields();
    repair_all();
    if (ships().u8(0, sf::removed) == 0 && s_.round % 10 == 0) {
        for (int k = 0; k < 8; ++k) {
            if (w_kind(ships().i16(0, slot_off(k, sf::w_id))) == 4) {
                ships().w16(0, slot_off(k, sf::w_ammo), 1);
            }
        }
    }
}

int TacticalBattle::play_round() {
    RecordTable& S = ships();
    for (int i = 0; i < count(); ++i) {
        if (i == 0 && s_.combat.colony_slot == -1) {
            continue;
        }
        S.w16(i, sf::speed, c_.current_speed(i));
        S.w16(i, sf::beam_attack, c_.attack_bonus(i));
        S.w16(i, sf::beam_defence, c_.defence_bonus(i, 0));
        S.w16(i, sf::missile_defence, c_.defence_bonus(i, 1));
    }
    for (int k = 0; k < kTacticalStacks; ++k) {
        RecordTable& K = stacks();
        if (K.i16(k, mf::weapon) > 0) {
            if (K.u16(k, mf::flight) == 0) {
                K.w16(k, mf::flight, K.u8(k, mf::speed) * 20);
            }
            K.w8(k, mf::state, 1);
        }
    }
    const int att = s_.combat.attacker_player;
    const int dfd = s_.combat.defender_player;
    const int first = dfd == 8 ? dfd : att;
    const int second = dfd == 8 ? att : dfd;
    s_.fleet_target = -1;
    side_turn(first, 0);
    if (stopped()) {
        return 0;
    }
    c_.web_turn(second);
    if (winner() == 0) {
        s_.fleet_target = -1;
        side_turn(second, 0);
    }
    if (stopped()) {
        return 0;
    }
    c_.web_turn(first);
    if (winner() == 0) {
        s_.fleet_target = -1;
        side_turn(first, 1);
        c_.vortex_turn(first);
    }
    if (stopped()) {
        return 0;
    }
    if (winner() == 0) {
        s_.fleet_target = -1;
        side_turn(second, 1);
        c_.vortex_turn(second);
    }
    if (stopped()) {
        return 0;
    }
    const int result = winner();
    s_.round = s16(s_.round + 1);
    end_of_round();
    return result;
}

TacticalBattle::Outcome TacticalBattle::play(int max_rounds) {
    Outcome out;
    if (s_.initiative != 0) {
        unsupported("the ship initiative option");
        return out;
    }
    s_.auto_attacker = 1;
    s_.auto_defender = 1;
    while (out.result == 0 && out.rounds < max_rounds && !stopped()) {
        out.result = play_round();
        ++out.rounds;
    }
    return out;
}

}  // namespace openmoo2::sim

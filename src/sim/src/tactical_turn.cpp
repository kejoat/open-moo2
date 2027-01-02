// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// Tactical battle: the round loop, a side's turn and the turn order (docs/re/tactical-ai.md sections 2, 3). The model
// is original/tools/tactical_model.py.
#include <algorithm>
#include <utility>
#include <vector>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/tactical.hpp"
#include "openmoo2/sim/watcom_qsort.hpp"

namespace openmoo2::sim {

namespace {
constexpr int kSlot = 11, kFacing = 0x23, kCloakTimer = 0x41, kSpTime = 0x22;
// Byte offset of a field of weapon slot k in a ship record.
int slot_off(int k, int field) {
    return sf::weapon_base + kSlot * k + field;
}
}  // namespace

// ---- small table helpers -------------------------------------------------------------------------------------------
// The range tables of the combat rules and the words behind them as one array (the original reads across them).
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

// A word of a table; an index outside counts as a fault and reads 0.
int TacticalBattle::table_word(const std::int32_t* table, std::size_t n, int index) const {
    if (index < 0 || static_cast<std::size_t>(index) >= n) {
        ++faults_;
        return 0;
    }
    return table[index];
}

// The ordnance percentage of a side.
int TacticalBattle::ordnance(int owner) const {
    const EmpireLayout& lay = layout_of(s_.combat.players);
    return s16(table_word(s_.combat.ordnance.data(), static_cast<std::size_t>(lay.side_slots()),
                          lay.side_place(owner & 0xFF)));
}

// The plan a side had last (`side_mode` of the state); `other` for a number that is no side.
int TacticalBattle::mode_of(int side, int other) const {
    const int at = layout_of(s_.combat.players).side_index(side);
    return at < 0 ? other : s_.side_mode[static_cast<std::size_t>(at)];
}

// The turn order list; -1 = done, -10 = the end.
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
// Picks the next ship of the running side turn that can act; 1 when there is none.
int TacticalBattle::next_ship() {
    const RecordTable& S = ships();
    const int old_ptr = s_.turn_ptr;
    const int old_cur = s_.current;
    if (winner() != 0) {
        return 1;
    }
    const auto end = std::ranges::find(s_.turn_list, kTurnListEnd);
    const bool behind = end != s_.turn_list.end() && old_ptr > end - s_.turn_list.begin();
    if (behind) {
        // The current ship was chosen without a free entry (human_select). The original searches on from there, through
        // whatever lies behind the list, and mostly crashes (original-bugs.md L15); here the ships of the list follow,
        // and without one the current ship stays as long as it is not done.
        for (int k = 0; s_.turn_list[static_cast<std::size_t>(k)] != kTurnListEnd && s_.turn_ptr == old_ptr; ++k) {
            const int entry = turn_entry(k);
            const int side = entry < 0 ? -1 : layout_of(s_.combat.players).side_index(S.u8(entry, sf::owner));
            if (side >= 0 && s_.end_flags[static_cast<std::size_t>(side)] == 0 && c_.functional(entry) != 0 &&
                (entry != 0 || colony_defences() != 0)) {
                s_.turn_ptr = k;
            }
        }
    }
    int planet_ok = 0;
    for (int guard = 0; !behind; ++guard) {
        if (guard > 4 * kTacticalTurnList) {
            unsupported("an endless turn order (no ship can act)");
            return 1;
        }
        int ptr = s16(s_.turn_ptr + 1);
        s_.turn_ptr = ptr;
        if (turn_entry(ptr) == kTurnListEnd) {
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
        const int side = layout_of(s_.combat.players).side_index(S.u8(entry, sf::owner));
        if (side < 0 || s_.end_flags[static_cast<std::size_t>(side)] != 0) {
            continue;
        }
        if (c_.functional(entry) != 0) {
            break;
        }
    }
    const int ptr = s_.turn_ptr;
    const int cur = ptr < 0 ? -1 : turn_entry(ptr);
    s_.current = cur;
    OPENMOO2_LOG_TRACE("sim", "turn order: ship {} at entry {}", cur, ptr);
    int res = 0;
    if (cur < 0) {
        res = 1;
        s_.turn_ptr = old_ptr;
        s_.current = old_cur;
    } else {
        if (s_.initiative != 0 || (completely_on_screen(cur) == 0 && s_.order_snap != 0)) {
            snap_view(S.u8(cur, sf::grid_x), S.u8(cur, sf::grid_y));
            tell_drawn();
        }
        screen_rebuild();
        tell_drawn();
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

// The entries next_ship() would still stop at, those of `side` left out.
bool TacticalBattle::others_to_act(int side) const {
    for (int k = 0; k < kTacticalTurnList && turn_entry(k) != kTurnListEnd; ++k) {
        const int entry = turn_entry(k);
        if (entry < 0 || entry >= count() || ships().u8(entry, sf::owner) == (side & 0xFFFF) ||
            (entry == 0 && colony_defences() == 0) || c_.functional(entry) == 0) {
            continue;
        }
        const int place = layout_of(s_.combat.players).side_index(ships().u8(entry, sf::owner));
        if (place >= 0 && s_.end_flags[static_cast<std::size_t>(place)] == 0) {
            return true;
        }
    }
    return false;
}

// ---- a side's turn (0x42f7f) ---------------------------------------------------------------------------------------
// Starts a side's turn: the plans of both sides, the start of turn of its ships and its turn order list.
bool TacticalBattle::side_begin(int side, int phase) {
    RecordTable& S = ships();
    side = s16(side);
    phase = s16(phase);
    side_ = side;
    phase_ = phase;
    turns_ = 0;
    const int opt = s_.initiative;
    const int att = s_.combat.attacker_player;
    const int dfd = s_.combat.defender_player;
    const auto set_mode = [this](int s, int mode) {
        if (const int at = layout_of(s_.combat.players).side_index(s); at >= 0) {
            s_.side_mode[static_cast<std::size_t>(at)] = static_cast<std::uint8_t>(mode);
        } else {
            ++faults_;
        }
    };
    set_mode(att, side_mode(att));
    set_mode(dfd, side_mode(dfd));
    if (stopped()) {
        return false;
    }
    OPENMOO2_LOG_DEBUG("sim", "battle round {}: turn of side {}, phase {} (modes: attacker {}, defender {})", s_.round,
                       side, phase, mode_of(att, -1), mode_of(dfd, -1));
    s_.end_flags.fill(0);
    // Phase 1 is only for the ships with the time special; with initiative the ships of both sides take part.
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
        return false;
    }
    if (opt != 0) {  // falling initiative; equal ones end as the original's sort leaves them
        std::vector<std::int16_t> list(s_.turn_list.begin(), s_.turn_list.begin() + std::min(n, kTacticalTurnList));
        watcom_qsort(list, [this](std::int16_t a, std::int16_t b) {
            const int ia = c_.initiative(a);
            const int ib = c_.initiative(b);
            return ia == ib ? 0 : ib < ia ? -1 : 1;
        });
        std::copy(list.begin(), list.end(), s_.turn_list.begin());
    }
    set_turn_entry(n, kTurnListEnd);
    for (int j = n + 1; j < kTacticalTurnList; ++j) {
        set_turn_entry(j, -1);
    }
    s_.turn_ptr = -1;
    s_.order_snap = 1;
    no_ship_ = next_ship();
    if (no_ship_ == 1) {
        return false;
    }
    s_.scan = 0;
    s_.boarding = 0;
    // Bases (for the original: all without a drive) turn by two steps at the start of each turn.
    for (int i = 1; i < count(); ++i) {
        if (c_.is_base(i) && S.u8(i, sf::removed) == 0 && !c_.in_stasis(i)) {
            rotate(i, (S.u8(i, kFacing) + 2) % 16, (S.u8(i, sf::grid_x) - s_.view_x) * 20,
                   (S.u8(i, sf::grid_y) - s_.view_y) * 20);
        }
    }
    s_.order_snap = 0;
    return true;
}

// True while the turn order has a ship for the running side turn.
bool TacticalBattle::side_has_ship() const {
    return turn_entry(s_.turn_ptr) >= 0 && no_ship_ == 0;
}

// The current ship is played by the computer: no human side, or AUTO.
bool TacticalBattle::computer_ship() const {
    const int owner = ships().u8(s_.current, sf::owner);
    const bool human = !layout_of(s_.combat.players).special(owner) && s_.combat.players.u8(owner, pf::control) == 0x64;
    return (!human || s_.side_auto == 1) && s_.computer_off == 0;
}

bool TacticalBattle::waiting() const {
    if (stopped() || stage_ != Stage::ships || !side_has_ship() || computer_ship()) {
        return false;
    }
    return !c_.in_stasis(s_.current) && c_.is_dead(s_.current) == 0 && !changed_side();
}

// The current ship was taken while it turned on the spot. Without ship initiative 1.31 asks for no order for a ship of
// the other side and keeps its entry: with two people at one computer it hangs (docs/re/original-bugs.md L14).
bool TacticalBattle::changed_side() const {
    return s_.initiative == 0 && ships().u8(s_.current, sf::owner) != (side_ & 0xFFFF);
}

// One pass of the ship loop: a computer ship plays its turn, a human ship that cannot act loses its entry.
void TacticalBattle::ship_turn() {
    if (++turns_ > 4 * kTacticalTurnList) {
        unsupported("an endless side turn");
        return;
    }
    s_.refresh = 0;
    box_closed_ = false;
    if (!computer_ship()) {
        if (changed_side()) {  // the guard of L14: done, as a ship that is taken during a flight
            OPENMOO2_LOG_DEBUG("sim", "turn order: ship {} belongs to side {} now, its turn is over", s_.current,
                               ships().u8(s_.current, sf::owner));
        } else if (!c_.in_stasis(s_.current)) {  // a destroyed ship is done
            set_flag48(s_.current, 2);
        }
        ship_done();
        return;
    }
    if (s_.network != 0) {
        unsupported("network battles");
        return;
    }
    computer_plays_ = true;
    ai_ship_turn();
    if (!stopped() && box_closed_ && s_.fast_forward == 0) {  // only shown: the next turn fills the grid itself
        tell({.kind = TacticalEvent::Kind::panel, .ship = s_.current});
        tell_drawn();
    }
    computer_plays_ = false;
    if (stopped()) {
        return;
    }
    if (s_.refresh != 0) {
        fill_grid(s_.current);
    }
    ship_done();
}

// The end of a side's turn: its stacks fly, held shots are freed, cloaks run on, point defence ranges are set.
void TacticalBattle::side_finish() {
    RecordTable& S = ships();
    const int side = side_;
    const int phase = phase_;
    const int opt = s_.initiative;
    for (int i = 0; i < count(); ++i) {
        if (S.u8(i, sf::removed) == 0 && S.u8(i, sf::departed) == 0 && !c_.in_stasis(i) &&
            (opt != 0 || S.u8(i, sf::owner) == (side & 0xFFFF))) {
            S.w16(i, sf::absorbed_energy, 0);
        }
    }
    if (phase == 0) {
        move_stacks(side);
    }
    const bool all_sides = opt != 0 && options_.initiative_updates_all_sides;
    for (int i = 0; i < count(); ++i) {
        if (S.u8(i, sf::removed) != 0 || S.u8(i, sf::departed) != 0 || c_.in_stasis(i) ||
            (S.u8(i, sf::owner) != (side & 0xFFFF) && !all_sides)) {
            continue;
        }
        for (int k = 0; k < 8; ++k) {
            if (S.u8(i, slot_off(k, sf::w_fired)) == 2) {
                S.w8(i, slot_off(k, sf::w_fired), 1);
            }
        }
        if (S.u8(i, sf::cloak_state) == 3) {
            tell_cloak(i, 1);
            S.w8(i, sf::cloak_state, 1);
        }
        if (S.u8(i, sf::cloak_state) == 4) {
            S.w8(i, kCloakTimer, S.u8(i, kCloakTimer) - 1);
            if (S.u8(i, kCloakTimer) == 0) {
                tell_cloak(i, 5);
                tell_cloak(i, 1);
                S.w8(i, sf::cloak_state, 1);
            }
        }
        if (S.u8(i, sf::cloak_state) == 7) {
            tell_cloak(i, 4);
            S.w8(i, sf::cloak_state, 4);
            for (int k = 0; k < kTacticalStacks; ++k) {
                if (stack_aims_at(k, i) && stacks().i16(k, mf::ship) != i) {
                    retarget_missile(k);
                }
            }
        }
        S.w8(i, sf::defence_range, max_defence_range(i));
    }
}

// ---- end of round (0x4a575) and the round loop (0x48afe..0x48d1d) --------------------------------------------------
// Shields recharge and ships repair; the planet's fighters come back every tenth round.
void TacticalBattle::end_of_round() {
    c_.recharge_shields();
    repair_all();
    if (ships().u8(0, sf::removed) == 0 && s_.round % 10 == 0) {
        for (int k = 0; k < 8; ++k) {
            if (w_kind(ships().i16(0, slot_off(k, sf::w_id))) == 4) {
                ships().w16(0, slot_off(k, sf::w_ammo), 1);
                c_.bays_full(0, k);
            }
        }
    }
}

// A new round: the battle values of every record and the fuel of the stacks.
void TacticalBattle::round_begin() {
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
                if (r_.has_own_dissipation(K.i16(k, mf::weapon))) {
                    // Count the refill here so a spent budget is counted just once, including between rounds.
                    const int used = K.u8(k, mf::shots);
                    K.w8(k, mf::shots, used == 0xFF ? 1 : used + 1);
                }
                K.w16(k, mf::flight, K.u8(k, mf::speed) * 20);
            }
            K.w8(k, mf::state, 1);
        }
    }
    part_ = 0;
    stage_ = Stage::part_start;
}

// Takes the winner check, then counts the round up.
void TacticalBattle::round_finish() {
    round_result_ = winner();
    s_.round = s16(s_.round + 1);
    end_of_round();
    stage_ = Stage::round_start;
    OPENMOO2_LOG_DEBUG("sim", "battle: round {} ends, winner check {}", s_.round, round_result_);
}

// The black holes close in on the ships of one side, first those of the side that moves first. The rule of #756 is only
// about two ships that hold each other and are due in the same round; everything else is counted as in the original.
void TacticalBattle::black_holes(int phase) {
    const int side = phase == 0 ? first_side() : second_side();
    const auto lose = [this](int i) {
        if (ships().u8(i, sf::removed) == 0) {  // the blast of another one may have taken it
            OPENMOO2_LOG_DEBUG("sim", "black hole: ship {} is destroyed with the rule for two that hold each other", i);
            c_.hooks.destroy_ship(i, 1);
        }
    };
    std::vector<std::pair<int, int>> lost;
    if (phase == 0 && r_.black_hole_tie == BlackHoleTie::defender_lost && side != s_.combat.defender_player) {
        for (const auto& [own, defender] : c_.vortex_pairs(side, second_side())) {
            lose(defender);  // which frees the attacker's
        }
    } else if (r_.black_hole_tie == BlackHoleTie::all_lost) {
        lost = c_.vortex_pairs(side, side);  // one of the two has changed sides
        if (phase == 0) {
            const auto both = c_.vortex_pairs(side, second_side());
            lost.insert(lost.end(), both.begin(), both.end());
        }
    }
    c_.vortex_turn(side);
    for (const auto& [a, b] : lost) {
        lose(a);
        lose(b);
    }
}

// What follows a side's turn: lasting damage of the other side's ships (phase 0), the vortexes of the side (phase 1).
void TacticalBattle::after_part() {
    stage_ = Stage::part_start;
    if (s_.initiative != 0) {
        if (part_ > 0) {
            part_ = 4;
            return;
        }
        for (const int phase : {0, 1}) {
            if (options_.initiative_vortex_counts) {
                black_holes(phase);
            }
            c_.web_turn(phase == 0 ? first_side() : second_side());
        }
        part_ = 1;
        return;
    }
    const int other = part_ % 2 == 0 ? second_side() : first_side();
    if (part_ < 2) {
        c_.web_turn(other);
    } else {
        black_holes(part_ % 2);
    }
    ++part_;
}

// The extra opponent (side 8) acts first as a defender, else the attacker.
int TacticalBattle::first_side() const {
    return layout_of(s_.combat.players).is(SpecialOwner::invaders, s_.combat.defender_player)
               ? s_.combat.defender_player
               : s_.combat.attacker_player;
}

int TacticalBattle::second_side() const {
    return layout_of(s_.combat.players).is(SpecialOwner::invaders, s_.combat.defender_player)
               ? s_.combat.attacker_player
               : s_.combat.defender_player;
}

// Goes on to the next ship turn (or the end of a side's turn, or of the round): first side, second side, then both
// once more for their ships with special 34. With the initiative option (parts 0 and 1) one turn for the ships of both
// sides, which the original runs as player 0's, and one for the ships with special 34, whoever has won meanwhile.
// Nothing happens while a human ship waits for an order.
TacticalBattle::Step TacticalBattle::step() {
    const bool initiative = s_.initiative != 0;
    while (!stopped()) {
        if (stage_ == Stage::round_start) {
            round_begin();
        } else if (stage_ == Stage::ships) {
            if (waiting()) {
                return Step::waiting;
            }
            if (side_has_ship()) {
                ship_turn();
            } else {
                side_finish();
                if (!stopped()) {
                    after_part();
                }
            }
            return Step::acted;
        } else if (part_ == 4) {
            round_finish();
            return Step::round_over;
        } else if (!initiative && part_ > 0 &&
                   winner() != 0) {  // decided: the remaining turns are skipped, the web still hurts
            if (part_ == 1) {
                after_part();
            } else {
                part_ = 4;
            }
        } else {
            if (!initiative || part_ == 0) {
                s_.fleet_aim = -1;
            }
            const int side = part_ % 2 == 0 ? first_side() : second_side();
            if (initiative ? side_begin(0, part_) : side_begin(side, part_ / 2)) {
                stage_ = Stage::ships;
            } else if (!stopped()) {
                after_part();
            }
        }
    }
    return Step::round_over;
}

// Plays steps until the round is over.
int TacticalBattle::play_round() {
    round_result_ = 0;
    while (!stopped()) {
        const Step s = step();
        if (s == Step::waiting) {
            unsupported("a human ship without AUTO (it waits for orders)");
        } else if (s == Step::round_over) {
            break;
        }
    }
    return stopped() ? 0 : round_result_;
}

// The whole battle with AUTO for both sides.
TacticalBattle::Outcome TacticalBattle::play(int max_rounds) {
    Outcome out;
    s_.auto_attacker = 1;
    s_.auto_defender = 1;
    while (out.result == 0 && out.rounds < max_rounds && !stopped()) {
        out.result = play_round();
        ++out.rounds;
    }
    OPENMOO2_LOG_DEBUG("sim", "battle played with AUTO: result {} after {} rounds, stopped by '{}'", out.result,
                       out.rounds, unsupported_);
    return out;
}

}  // namespace openmoo2::sim

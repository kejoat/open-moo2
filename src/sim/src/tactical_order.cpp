// SPDX-License-Identifier: AGPL-3.0-only
// SPDX-FileCopyrightText: 2026 kejo.at
// The orders of a human ship turn (docs/re/tactical-ai.md section 15; the non-computer branch of the original's side
// turn 0x42f7f and the routines it calls): move, turn, fire, weapon slots, wait, done, retreat, boarding, AUTO.
#include <algorithm>
#include <array>
#include <charconv>
#include <cstdlib>
#include <format>
#include <utility>

#include "openmoo2/core/log.hpp"
#include "openmoo2/sim/empire_layout.hpp"
#include "openmoo2/sim/tactical.hpp"

namespace openmoo2::sim {

namespace {
using Kind = TacticalOrder::Kind;

constexpr int kFlagTeleported = 0, kFlagBoarded = 1, kFlagDone = 2;  // bits of the flag bytes +0x48
constexpr int kSpTransporter = 0x23, kTransporterReach = 4;
constexpr int kTractorWeapon = 0x27;
constexpr int kScreenRebuilt = 0x29A;  // the fire word after the screen was rebuilt
constexpr int kStateOff = -1, kStateOn = 1;
constexpr int kMaxViewX = 0x31, kMaxViewY = 0x32, kMaxScroll = 3;

struct KindName {
    Kind kind;
    std::string_view name;
    int args;
};
constexpr std::array<KindName, 20> kNames{{
    {Kind::done, "done", 0},
    {Kind::wait, "wait", 0},
    {Kind::move, "move", 2},
    {Kind::turn, "turn", 2},
    {Kind::fire_ship, "fire", 1},
    {Kind::fire_stack, "fire-stack", 1},
    {Kind::select, "select", 1},
    {Kind::weapon_state, "weapon", 1},
    {Kind::retreat, "retreat", 0},
    {Kind::auto_play, "auto", 0},
    {Kind::end_turn, "end-turn", 0},
    {Kind::scan_mode, "scan-mode", 0},
    {Kind::board_mode, "board-mode", 0},
    {Kind::raid, "raid", 2},
    {Kind::capture, "capture", 2},
    {Kind::release_stasis, "release", 1},
    {Kind::self_destruct, "self-destruct", 0},
    {Kind::ignore_impact, "ignore-impact", 0},
    {Kind::look, "look", 2},
    {Kind::scroll, "scroll", 2},
}};

// The table entry of an order kind (the first one for an unknown kind).
const KindName& name_of(Kind kind) noexcept {
    for (const KindName& k : kNames) {
        if (k.kind == kind) {
            return k;
        }
    }
    return kNames[0];
}

bool in_grid(int x, int y) noexcept {
    return x >= 0 && x < kTacticalGridW && y >= 0 && y < kTacticalGridH;
}
}  // namespace

// The text form of an order, as recordings and tools write it: the name and up to two numbers.
std::string_view tactical_order_name(TacticalOrder::Kind kind) noexcept {
    return name_of(kind).name;
}

std::string format_tactical_order(const TacticalOrder& order) {
    const KindName& k = name_of(order.kind);
    std::string out{k.name};
    if (k.args > 0) {
        out += std::format(" {}", order.a);
    }
    if (k.args > 1) {
        out += std::format(" {}", order.b);
    }
    return out;
}

Expected<TacticalOrder, std::string> parse_tactical_order(std::string_view text) {
    std::array<std::string_view, 4> words{};
    std::size_t n = 0;
    for (std::size_t at = 0; at < text.size();) {
        if (text[at] == ' ' || text[at] == '\t' || text[at] == '\r') {
            ++at;
            continue;
        }
        const std::size_t end = std::min(text.find_first_of(" \t\r", at), text.size());
        if (n == words.size()) {
            return Unexpected<std::string>{std::format("tactical order '{}': too many words", text)};
        }
        words[n++] = text.substr(at, end - at);
        at = end;
    }
    for (const KindName& k : kNames) {
        if (n == 0 || k.name != words[0]) {
            continue;
        }
        if (n != static_cast<std::size_t>(k.args) + 1) {
            return Unexpected<std::string>{
                std::format("tactical order '{}': {} needs {} numbers", text, k.name, k.args)};
        }
        TacticalOrder order{k.kind, 0, 0};
        for (std::size_t i = 1; i < n; ++i) {
            int& v = i == 1 ? order.a : order.b;
            const std::string_view w = words[i];
            const auto r = std::from_chars(w.data(), w.data() + w.size(), v);
            if (r.ec != std::errc{} || r.ptr != w.data() + w.size()) {
                return Unexpected<std::string>{std::format("tactical order '{}': '{}' is not a number", text, w)};
            }
        }
        return order;
    }
    return Unexpected<std::string>{std::format("tactical order '{}': unknown order", text)};
}

// Refusals for which the original shows a message box.
bool tactical_refusal_shown(TacticalRefusal refusal) noexcept {
    switch (refusal) {
        case TacticalRefusal::target_cloaked:
        case TacticalRefusal::retreat_blocked:
        case TacticalRefusal::no_drive:
        case TacticalRefusal::no_speed:
        case TacticalRefusal::board_monster:
        case TacticalRefusal::board_planet:
        case TacticalRefusal::board_own_ship:
        case TacticalRefusal::board_captured:
        case TacticalRefusal::board_range:
        case TacticalRefusal::board_moving:
        case TacticalRefusal::board_no_marines:
        case TacticalRefusal::board_shield:
        case TacticalRefusal::board_hard_shield:
        case TacticalRefusal::board_already:
        case TacticalRefusal::planet_self_destruct:
        case TacticalRefusal::board_hidden:
        case TacticalRefusal::board_frozen:
            return true;
        default:
            return false;
    }
}

// Half of the current ship's marines, rounded up.
int TacticalBattle::boarders_max() const {
    return s_.current >= 0 && s_.current < count() ? (ships().u8(s_.current, sf::marines) + 1) / 2 : 0;
}

// The checks of the boarding click (0x459e7), in the original's order.
TacticalRefusal TacticalBattle::check_board(const TacticalOrder& order) const {
    const RecordTable& S = ships();
    const int cur = s_.current;
    const int t = order.a;
    if (t < 0 || t >= count() || S.u8(t, sf::removed) != 0) {
        return TacticalRefusal::bad_target;
    }
    const int rng = s16(range_to_ship(cur, t));
    const int reach = c_.has_special(cur, kSpTransporter) != 0 ? kTransporterReach : 1;
    if (layout_of(s_.combat.players).from_guardian(S.u8(t, sf::owner))) {
        return TacticalRefusal::board_monster;
    }
    if (t == 0) {
        return TacticalRefusal::board_planet;
    }
    if (S.u8(t, sf::owner) == S.u8(cur, sf::owner)) {
        return S.u8(t, sf::departed) == 0 ? TacticalRefusal::board_own_ship : TacticalRefusal::board_captured;
    }
    if (rng > reach) {
        return TacticalRefusal::board_range;
    }
    if (const TacticalRefusal out = check_board_out_of_battle(t); out != TacticalRefusal::none) {
        return out;
    }
    if (reach != kTransporterReach && c_.speed_now(t) > 0) {
        return TacticalRefusal::board_moving;
    }
    if (S.u8(cur, sf::marines) == 0) {
        return TacticalRefusal::board_no_marines;
    }
    if (reach == kTransporterReach && (rng > 1 || S.i16(t, sf::speed) > 0)) {
        if (S.i16(t, sf::shield_facing + 2 * Combat::facing_shield(bearing(t, cur))) > 0) {
            return TacticalRefusal::board_shield;
        }
        if (c_.has_special(t, sp::shield_hard) != 0) {
            return TacticalRefusal::board_hard_shield;
        }
    }
    return order.b < 0 || order.b > boarders_max() ? TacticalRefusal::board_count : TacticalRefusal::none;
}

// All checks of an order; nothing of the battle changes.
TacticalRefusal TacticalBattle::order_check(const TacticalOrder& order) const {
    if (!waiting()) {
        return TacticalRefusal::not_waiting;
    }
    const RecordTable& S = ships();
    const int cur = s_.current;
    const int a = order.a;
    if (order.kind == Kind::raid || order.kind == Kind::capture) {
        if (s_.boarding == 0) {
            return TacticalRefusal::wrong_mode;
        }
        // 1.31 asks only at the button, and the mode stays lit when WAIT brings the next ship.
        return options_.board_once && flag48(cur, kFlagBoarded) != 0 ? TacticalRefusal::board_already
                                                                     : check_board(order);
    }
    if (s_.boarding + s_.scan > 0 && (order.kind == Kind::move || order.kind == Kind::fire_ship ||
                                      order.kind == Kind::select || order.kind == Kind::release_stasis)) {
        return TacticalRefusal::wrong_mode;
    }
    switch (order.kind) {
        case Kind::move:
            if (!in_grid(a, order.b)) {
                return TacticalRefusal::bad_target;
            }
            return grid(a, order.b) == kGridLegal ? TacticalRefusal::none : TacticalRefusal::cell_not_legal;
        case Kind::turn:
            return in_grid(a, order.b) ? TacticalRefusal::none : TacticalRefusal::bad_target;
        case Kind::fire_ship:
            if (a < 0 || a >= count() || S.u8(a, sf::removed) != 0) {
                return TacticalRefusal::bad_target;
            }
            if (S.u8(a, sf::owner) == S.u8(cur, sf::owner)) {
                return TacticalRefusal::own_ship;
            }
            if (c_.in_stasis(a)) {
                return TacticalRefusal::target_in_stasis;
            }
            return S.u8(a, sf::cloak_state) == 4 ? TacticalRefusal::target_cloaked : TacticalRefusal::none;
        case Kind::fire_stack:
            if (options_.modes_hold_fire && s_.boarding + s_.scan > 0) {
                return TacticalRefusal::wrong_mode;
            }
            if (a < 0 || a >= kTacticalStacks || stacks().i16(a, mf::weapon) <= 0) {
                return TacticalRefusal::bad_target;
            }
            return stacks().i16(a, mf::owner) == S.u8(cur, sf::owner) ? TacticalRefusal::own_ship
                                                                      : TacticalRefusal::none;
        case Kind::select:
            if (s_.initiative != 0) {  // the turn order is fixed
                return TacticalRefusal::fixed_order;
            }
            if (a < 0 || a >= count() || S.u8(a, sf::removed) != 0 || S.u8(a, sf::owner) != S.u8(cur, sf::owner) ||
                (a == 0 && s16(colony_defences()) < 1) ||
                (options_.captured_ship_rests && S.u8(a, sf::departed) != 0)) {
                return TacticalRefusal::bad_target;
            }
            // A ship that is neither in the turn order nor can take a free entry of it: the original then reads the
            // word before the list; the remake refuses. The first free entry can lie behind the end mark (while nobody
            // is done: in the extra turn a ship without special 34, or one that was frozen when the turn began). A ship
            // that is still frozen loses such an entry at once, and the original looks for the next ship outside its
            // memory (original-bugs.md L15): refused as well.
            for (int k = 0, behind = 0; k < count() && k < kTacticalTurnList; ++k) {
                const int entry = s_.turn_list[static_cast<std::size_t>(k)];
                if (entry == a || entry == kTurnListDone) {
                    return behind != 0 && c_.in_stasis(a) ? TacticalRefusal::bad_target : TacticalRefusal::none;
                }
                behind += entry == kTurnListEnd ? 1 : 0;
            }
            return TacticalRefusal::bad_target;
        case Kind::weapon_state:
            return a < 0 || a >= 8 ? TacticalRefusal::bad_target : TacticalRefusal::none;
        case Kind::retreat:
            if (S.u8(cur, sf::retreating) != 0) {
                return TacticalRefusal::already_retreating;
            }
            if (dissipator_present(S.u8(cur, sf::owner)) != 0) {
                return TacticalRefusal::retreat_blocked;
            }
            if (S.u8(cur, sf::drive) == 0 && !c_.drifts(cur)) {
                return TacticalRefusal::no_drive;
            }
            return S.i16(cur, sf::speed) < 1 ? TacticalRefusal::no_speed : TacticalRefusal::none;
        case Kind::board_mode:
            return s_.boarding == 0 && flag48(cur, kFlagBoarded) != 0 ? TacticalRefusal::board_already
                                                                      : TacticalRefusal::none;
        case Kind::release_stasis:
            return a < 0 || a >= count() || S.u8(a, sf::removed) != 0 || !c_.in_stasis(a) ? TacticalRefusal::bad_target
                                                                                          : TacticalRefusal::none;
        case Kind::self_destruct:
            return cur == 0 ? TacticalRefusal::planet_self_destruct : TacticalRefusal::none;
        case Kind::look:
            return in_grid(a, order.b) ? TacticalRefusal::none : TacticalRefusal::bad_target;
        case Kind::scroll:
            return std::abs(a) > kMaxScroll || std::abs(order.b) > kMaxScroll ? TacticalRefusal::bad_target
                                                                              : TacticalRefusal::none;
        case Kind::raid:
        case Kind::capture:  // checked above
        case Kind::done:
        case Kind::wait:
        case Kind::auto_play:
        case Kind::end_turn:
        case Kind::scan_mode:
        case Kind::ignore_impact:
            return TacticalRefusal::none;
    }
    return TacticalRefusal::bad_target;
}

// The ship's entry leaves the turn order and the next ship follows.
void TacticalBattle::ship_done() {
    set_turn_entry(s_.turn_ptr, -1);
    no_ship_ = next_ship();
}

// Makes the move grid and the panel anew.
void TacticalBattle::screen_rebuild() {  // 0x2c601 as far as the battle's words go
    fill_grid(s_.current);
    if (s_.fast_forward == 0) {
        s_.fire_word = kScreenRebuilt;
        tell({.kind = TacticalEvent::Kind::panel, .ship = s_.current});
    }
}

// The end of a pass of the order loop: a ship whose move points changed (or a redraw request) gets its grid again.
void TacticalBattle::refresh_after_order(int points_before) {
    if (no_ship_ == 0 && (s_.refresh != 0 || points_before != ships().i16(s_.current, sf::moves_left))) {
        screen_rebuild();
    }
}

// Carries out a raid or a capture: the marines leave the ship; a transporter against strong armour loses most.
void TacticalBattle::human_board(const TacticalOrder& order) {
    RecordTable& S = ships();
    const int cur = s_.current;
    const int t = order.a;
    const int rng = s16(range_to_ship(cur, t));
    screen_rebuild();  // the dialog redraws the screen while the boarding mode is still on
    int n = order.b;
    bool go = true;
    S.w8(cur, sf::marines, (S.u8(cur, sf::marines) - n) & 0xFF);
    if (c_.has_special(cur, kSpTransporter) != 0 && (rng != 1 || S.i16(t, sf::speed) > 0)) {
        if (c_.has_special(t, sp::damage_quarter) != 0) {
            n /= 3;
        }
        go = n > 0;  // nobody arrives: the marines are lost, but the ship may still board this turn
    }
    if (go) {
        if (const int cloak = S.u8(cur, sf::cloak_state); effects_on() && (cloak == 1 || cloak == 4)) {
            tell_cloak(cur, cloak == 1 ? 2 : 5);
        }
        if (S.u8(cur, sf::cloak_state) == 1) {
            S.w8(cur, sf::cloak_state, 2);
        } else if (S.u8(cur, sf::cloak_state) == 4) {
            S.w8(cur, sf::cloak_state, 6);
        }
        set_flag48(cur, kFlagBoarded);
        OPENMOO2_LOG_DEBUG("sim", "board: ship {} {} ship {} with {} marines", cur,
                           order.kind == Kind::raid ? "raids" : "captures", t, n);
        if (order.kind == Kind::raid) {
            n = c_.resolve_raid(cur, t, n);
            S.w8(cur, sf::marines, (S.u8(cur, sf::marines) + n) & 0xFF);
        } else {
            c_.resolve_capture(cur, t, n, S.u8(t, sf::grid_x) * 20, S.u8(t, sf::grid_y) * 20);
        }
    }
    s_.boarding = 0;
}

// Moves the current ship; it is done when nothing is left to do or it has changed sides.
void TacticalBattle::human_move(int x, int y) {
    RecordTable& S = ships();
    const int cur = s_.current;
    const int owner = S.u8(cur, sf::owner);
    if (S.i16(cur, sf::moves_left) < 0) {
        S.w16(cur, sf::moves_left, 0);
    }
    const int teleported = flag48(cur, kFlagTeleported);
    const int used = s16(move_ship(cur, x, y));
    if (teleported == flag48(cur, kFlagTeleported)) {
        S.w16(cur, sf::moves_left, S.i16(cur, sf::moves_left) - used);
    }
    if (stopped()) {
        return;
    }
    screen_rebuild();
    bool spent = S.i16(cur, sf::moves_left) < 1;  // no move points and no loaded slot: the ship is done by itself
    for (int k = 0; k < 8; ++k) {
        spent = spent && S.u8(cur, sf::weapon(k, sf::w_shots)) == 0;
    }
    if ((spent && !still_of_use(cur)) || S.u8(cur, sf::owner) != owner) {
        ship_done();
    }
}

// Makes another own ship the current one. Without a free entry in the turn order it stands behind the end mark, as in
// the original: next_ship() goes on at the front from there.
void TacticalBattle::human_select(int ship) {
    int at = -1;
    for (int k = 0; k < count() && turn_entry(k) != kTurnListEnd; ++k) {
        if (turn_entry(k) == ship) {
            at = k;
        }
    }
    for (int k = 0; k < count() && at == -1; ++k) {
        if (turn_entry(k) == -1) {  // a ship that was done takes a free entry and acts again
            set_turn_entry(k, ship);
            at = k;
        }
    }
    s_.turn_ptr = at;
    s_.current = ship;
    screen_rebuild();
}

// Carries out an order of the human player for the waiting ship.
TacticalRefusal TacticalBattle::order(const TacticalOrder& order) {
    if (!waiting()) {
        return TacticalRefusal::not_waiting;
    }
    RecordTable& S = ships();
    s_.refresh = 0;
    OPENMOO2_LOG_DEBUG("sim", "order: ship {} of side {}, round {}: {}", s_.current, S.u8(s_.current, sf::owner),
                       s_.round, format_tactical_order(order));
    const TacticalRefusal refusal = order_check(order);
    // The speed check of the boarding click also takes back the retreat of a target that cannot move.
    const bool boards = order.kind == Kind::raid || order.kind == Kind::capture;
    if (boards && c_.has_special(s_.current, kSpTransporter) == 0 &&
        (refusal == TacticalRefusal::none || refusal == TacticalRefusal::board_no_marines ||
         refusal == TacticalRefusal::board_count)) {
        c_.current_speed(order.a);
    }
    if (refusal != TacticalRefusal::none) {
        OPENMOO2_LOG_DEBUG("sim", "order refused: ship {}, reason {}", s_.current, static_cast<int>(refusal));
        const bool button = refusal == TacticalRefusal::board_already;
        if (button) {  // the button is down while the message shows and comes up after the redraw
            s_.scan = 0;
            s_.boarding = 1;
        }
        if (tactical_refusal_shown(refusal)) {  // the message box is followed by a full redraw
            screen_rebuild();
        }
        if (button) {
            s_.boarding = 0;
        }
        return refusal;
    }
    const int cur = s_.current;
    const int points = S.i16(cur, sf::moves_left);
    const int px = S.u8(cur, sf::grid_x) * 20;
    const int py = S.u8(cur, sf::grid_y) * 20;
    switch (order.kind) {
        case Kind::done:
            set_flag48(cur, kFlagDone);
            ship_done();
            break;
        case Kind::wait:
            no_ship_ = next_ship();
            break;
        case Kind::move:
            human_move(order.a, order.b);
            break;
        case Kind::turn:
            human_turn(cur, order.a, order.b);
            break;
        case Kind::fire_ship:
        case Kind::fire_stack: {
            const int t = order.a;
            if (order.kind == Kind::fire_ship) {
                fire_ship(cur, px, py, t, S.u8(t, sf::grid_x) * 20, S.u8(t, sf::grid_y) * 20, 0);
            } else {
                fire_ship(cur, px, py, t, stacks().i16(t, mf::x), stacks().i16(t, mf::y), 1);
            }
            fill_grid(s_.current);
            for (int k = 0; k < 8; ++k) {  // a slot held for one volley is on again
                if (S.u8(cur, sf::weapon(k, sf::w_state)) == 0) {
                    S.w8(cur, sf::weapon(k, sf::w_state), kStateOn);
                }
            }
            break;
        }
        case Kind::select:
            human_select(order.a);
            break;
        case Kind::weapon_state: {
            const int at = sf::weapon(order.a, sf::w_state);
            const int now = S.i8(cur, at);
            int next = now - 1 < kStateOff ? kStateOn : now - 1;
            if (options_.defence_off) {  // the last step is off in every way
                next = now == kStateOn ? 0 : now == 0 ? kWeaponShut : kStateOn;
            }
            S.w8(cur, at, next & 0xFF);
            if (S.i8(cur, at) != kStateOn && S.i16(cur, sf::weapon(order.a, sf::w_id)) == kTractorWeapon) {
                S.w8(cur, sf::tractor_target, 0xFF);
            }
            s_.fire_word = -1;
            break;
        }
        case Kind::retreat:
            S.w8(cur, sf::retreating, 1);
            ship_done();
            break;
        case Kind::auto_play: {
            const bool attacker = S.u8(cur, sf::owner) == (s_.combat.attacker_player & 0xFFFF);
            int& on = attacker ? s_.auto_attacker : s_.auto_defender;
            on = 1 - on;
            s_.side_auto = on;
            if (on == 0) {
                s_.fast_forward = 0;
            }
            break;
        }
        case Kind::end_turn:
            if (s_.initiative != 0) {  // the ships of the other side still act
                if (const int side = layout_of(s_.combat.players).side_index(S.u8(cur, sf::owner)); side >= 0) {
                    s_.end_flags[static_cast<std::size_t>(side)] = 1;
                }
                // 1.31 looks round the list, comes back to this ship and takes it without asking whether its side is
                // done.
                no_ship_ = options_.last_ship_ends_turn && !others_to_act(S.u8(cur, sf::owner)) ? 1 : next_ship();
            } else {
                no_ship_ = 1;
            }
            break;
        case Kind::scan_mode:
            s_.scan = 1 - s_.scan;
            s_.boarding = 0;
            fill_grid(cur);
            break;
        case Kind::board_mode:
            s_.boarding = 1 - s_.boarding;
            s_.scan = 0;
            fill_grid(cur);
            break;
        case Kind::raid:
        case Kind::capture:
            human_board(order);
            break;
        case Kind::release_stasis:
            c_.release_stasis(order.a);
            screen_rebuild();
            break;
        case Kind::self_destruct: {
            const int drive = S.u8(cur, sf::drive);
            S.w16(cur, sf::drive_hp, 0);
            S.w8(cur, sf::drive, 1);
            destroy_ship(cur, px, py, s16(c_.is_dead(cur)));
            S.w8(cur, sf::drive, drive);
            ship_done();
            screen_rebuild();
            break;
        }
        case Kind::ignore_impact:
            s_.step_word = (s_.step_word + 1) % 3;
            fill_grid(cur);
            break;
        case Kind::look:
            snap_view(order.a, order.b);
            fill_grid(cur);
            break;
        case Kind::scroll:
            scroll_view(order.a, order.b);
            fill_grid(cur);
            break;
    }
    if (!stopped()) {
        refresh_after_order(points);
    }
    return TacticalRefusal::none;
}

// One pass of the scroll loop (0x49a41): the layers move by a fixed step, however many cells the view moves.
void TacticalBattle::scroll_view(int dx, int dy) {
    const int x = std::clamp(s_.view_x + dx, 0, kMaxViewX);
    const int y = std::clamp(s_.view_y + dy, 0, kMaxViewY);
    const std::array<int, 2> sign{(x > s_.view_x ? 1 : 0) - (x < s_.view_x ? 1 : 0),
                                  (y > s_.view_y ? 1 : 0) - (y < s_.view_y ? 1 : 0)};
    constexpr std::array<int, 3> kStep{80, 40, 10};  // small stars, stars, space
    constexpr std::array<int, 2> kSize{640, 480};
    for (std::size_t k = 0; k < s_.layer.size(); ++k) {
        const int size = kSize[k % 2];
        int v = s16(s_.layer[k] - sign[k % 2] * kStep[k / 2]);
        if (v < 0) {
            v += size;
        }
        s_.layer[k] = v % size;
    }
    s_.view_x = x;
    s_.view_y = y;
}

bool TacticalBattle::by_hand(int i) const {
    const int owner = ships().u8(i, sf::owner);
    const bool attacker = owner == (s_.combat.attacker_player & 0xFFFF);
    return c_.human_slot(owner) && (attacker ? s_.auto_attacker : s_.auto_defender) != 1;
}

// Whether slot k of the current ship would fire at the target (for the weapon list of the screen).
bool TacticalBattle::slot_bears(int k, int target, bool is_stack) const {
    const int cur = s_.current;
    return k >= 0 && k < 8 && cur >= 0 && cur < count() && ships().i8(cur, sf::weapon(k, sf::w_state)) == kStateOn &&
           slot_reaches(cur, k, target, is_stack);
}

// The side plays by hand again.
void TacticalBattle::stop_auto(int side) {
    (side == s_.combat.attacker_player ? s_.auto_attacker : s_.auto_defender) = 0;
    if (s_.current >= 0 && s_.current < count() && ships().u8(s_.current, sf::owner) == (side & 0xFFFF)) {
        s_.side_auto = 0;
    }
    OPENMOO2_LOG_DEBUG("sim", "battle: AUTO off for side {}", side);
    s_.fast_forward = 0;
}

}  // namespace openmoo2::sim
